/**
 * @file app_sysmon.c
 * @brief System monitor app: CPU temp, load, memory, disk usage.
 *
 * Shows system stats on separate lines with per-line foreground colors
 * on a dark background. Renamed from app_temp because it shows more than
 * just CPU temperature.
 *
 * Layout for 240x240 display: Montserrat 24 fits 5 lines comfortably
 * (~140 px including spacing). Each stat on its own line with a different
 * foreground color; background is the same dark color for all lines.
 *
 * Values shown as examples:
 *   CPU T 23.345   temperature, 3 digits after point (millicelsius)
 *   CPU % 23       CPU load, whole percent
 *   MEM % 20       memory, whole percent
 *   DISK GB 0.5 / 3.2   disk used / total in GB, one digit after point
 */

#include "sysdisp/app/app.h"
#include "sysdisp/display.h"
#include "sysdisp/log.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/statvfs.h>
#include <time.h>

/** @brief Path to the Linux thermal zone temperature on Raspberry Pi. */
#define CPU_TEMP_PATH "/sys/class/thermal/thermal_zone0/temp"

/** @brief Disk mount point to check for usage. */
#define DISK_PATH "/mnt/mmcblk0p2"

/** @brief Stats refresh period in milliseconds (10 s per page). */
#define STATS_UPDATE_PERIOD_MS 10000u

/** @brief Number of pages in the display cycle:
 *         1 = CPU temp, 2 = CPU load, 3 = MEM, 4 = DISK, 5 = calendar date. */
#define STATS_PARAMETERS_CNT 5u

/** @brief Default backlight brightness in percent (0 = off, 100 = full). */
#define DEFAULT_BACKLIGHT_BRIGHTNESS 30u

/** @brief Foreground color light green */
#define COLOR_FG 0x7DD87Du

/** @brief Color (black). */
#define COLOR_BLACK 0x000000u

/** @brief Color (yellow). */
#define COLOR_YELLOW 0xFFFF00u

/** @brief Background color (same dark for all lines). */
#define COLOR_BG 0x102030u

/** @brief Label objects for each stat line. */
static lv_obj_t *g_icon_label;
static lv_obj_t *g_desc_label;
static lv_obj_t *g_value_label;
static lv_obj_t *g_calendar_day_label;
static lv_obj_t *g_calendar_month_label;
static lv_obj_t *g_calendar_weekday_label;

/** @brief Stats refresh timer. */
static lv_timer_t *g_stats_timer;

/** @brief Previous /proc/stat totals for CPU load calculation. */
static unsigned long g_cpu_prev_total = 0u;
static unsigned long g_cpu_prev_idle = 0u;
static int g_cpu_initialized = 0;

/** @brief Parameter to show */
static unsigned int g_sysmon_cycle = 1;

/**
 * @brief Read the CPU temperature in millidegrees Celsius.
 *
 * Reads the Linux thermal-zone sysfs file used on Raspberry Pi.
 *
 * @param out_millic Output temperature in millidegrees Celsius.
 * @return 0 on success, -1 on failure.
 */
static int read_cpu_temp_millic(int *out_millic)
{
  FILE *file;
  char buf[32];
  char *end;
  long value;

  file = fopen(CPU_TEMP_PATH, "r");
  if (file == NULL) {
    return -1;
  }
  if (fgets(buf, sizeof(buf), file) == NULL) {
    fclose(file);
    return -1;
  }
  fclose(file);

  value = strtol(buf, &end, 10);
  if (end == buf) {
    return -1;
  }

  *out_millic = (int) value;
  return 0;
}

/**
 * @brief Read the CPU load percent from /proc/stat.
 *
 * Compares two consecutive samples to compute the load since the previous
 * read. The first call returns -1 (no previous sample yet).
 *
 * @return CPU load percent (0-100), or -1 on failure / first call.
 */
static int read_cpu_load_percent(void)
{
  FILE *file;
  char buf[256];
  unsigned long values[10];
  int n;
  unsigned long total;
  unsigned long idle;
  int percent;

  file = fopen("/proc/stat", "r");
  if (file == NULL) {
    return -1;
  }
  if (fgets(buf, sizeof(buf), file) == NULL) {
    fclose(file);
    return -1;
  }
  fclose(file);

  n = sscanf(buf, "cpu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu",
             &values[0], &values[1], &values[2], &values[3], &values[4],
             &values[5], &values[6], &values[7], &values[8], &values[9]);
  if (n < 5) {
    return -1;
  }

  total = 0u;
  for (int i = 0; i < n; i++) {
    total += values[i];
  }
  /* idle + iowait = idle time */
  idle = values[3] + values[4];

  percent = -1;
  if (g_cpu_initialized) {
    unsigned long total_delta = total - g_cpu_prev_total;
    unsigned long idle_delta = idle - g_cpu_prev_idle;
    if (total_delta > 0) {
      percent = (int)(100u * (total_delta - idle_delta) / total_delta);
    }
  }

  g_cpu_prev_total = total;
  g_cpu_prev_idle = idle;
  g_cpu_initialized = 1;
  return percent;
}

/**
 * @brief Read the memory usage percent from /proc/meminfo.
 *
 * Uses MemTotal and MemAvailable: used = MemTotal - MemAvailable.
 *
 * @return Memory usage percent (0-100), or -1 on failure.
 */
static int read_mem_percent(void)
{
  FILE *file;
  char buf[256];
  unsigned long mem_total = 0u;
  unsigned long mem_available = 0u;

  file = fopen("/proc/meminfo", "r");
  if (file == NULL) {
    return -1;
  }
  while (fgets(buf, sizeof(buf), file) != NULL) {
    if (sscanf(buf, "MemTotal: %lu kB", &mem_total) == 1) {
      continue;
    }
    if (sscanf(buf, "MemAvailable: %lu kB", &mem_available) == 1) {
      continue;
    }
  }
  fclose(file);

  if (mem_total == 0u) {
    return -1;
  }
  return (int)(100u * (mem_total - mem_available) / mem_total);
}

/**
 * @brief Read disk usage for DISK_PATH in GB (tenths of GB).
 *
 * Uses statvfs to compute used and total space. Results are returned in
 * tenths of a gigabyte so the caller can format one digit after the point.
 *
 * @param used_tenths  Output: used space in tenths of GB.
 * @param total_tenths Output: total space in tenths of GB.
 * @return 0 on success, -1 on failure.
 */
static int read_disk_gb(uint64_t *used_tenths, uint64_t *total_tenths)
{
  struct statvfs vfs;
  uint64_t total;
  uint64_t free;
  uint64_t used;
  uint64_t gb_divisor;

  if (statvfs(DISK_PATH, &vfs) != 0) {
    return -1;
  }

  total = (uint64_t) vfs.f_blocks * (uint64_t) vfs.f_frsize;
  free = (uint64_t) vfs.f_bfree * (uint64_t) vfs.f_frsize;
  used = total - free;

  gb_divisor = 1024u * 1024u * 1024u;
  *used_tenths = (used * 10u) / gb_divisor;
  *total_tenths = (total * 10u) / gb_divisor;
  return 0;
}

/**
 * @brief Create one stat label on the screen.
 *
 * @param parent   Parent screen object.
 * @param out      Receives the created label object.
 * @param text     Initial label text.
 * @param color    Foreground color (RGB565 hex).
 * @param y        Vertical offset from the top, in pixels.
 */
/* Font is not a parameter here because each stat line uses a different size
 * (32 for descriptors/month, 48 for icons/day). The caller sets the font
 * after create_label() returns. */
static void create_label(lv_obj_t *parent, lv_obj_t **out, const char *text,
                         uint32_t color, uint16_t y)
{
  lv_obj_t *label = lv_label_create(parent);
  lv_label_set_text(label, text);
  lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
  lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
  *out = label;
}

/**
 * @brief Update all stat labels with current values.
 *
 * Reads CPU temperature, CPU load, memory usage, and disk usage, then
 * formats each line and sets the corresponding label text.
 *
 * @param timer LVGL timer (unused).
 */
static void update_stats(lv_timer_t *timer)
{
  char text[64];
  (void) timer;

  if (g_sysmon_cycle == 1) {
    lv_obj_set_hidden(g_desc_label, false);
    lv_obj_set_hidden(g_icon_label, false);
    lv_obj_set_hidden(g_value_label, false);
    lv_obj_set_hidden(g_calendar_day_label, true);
    lv_obj_set_hidden(g_calendar_weekday_label, true);
    lv_obj_set_hidden(g_calendar_month_label, true);
  }

  switch (g_sysmon_cycle) {
    /* --- CPU temperature: "CPU T 23" --- */
    case 1: {
      int millic;
      if (read_cpu_temp_millic(&millic) == 0) {
        int negative = (millic < 0);
        unsigned int value = (unsigned int) (negative ? -millic : millic);
        snprintf(text, sizeof(text), "%s%u.%03u C",
          negative ? "-" : "", value / 1000u, value % 1000u);
      } else {
        snprintf(text, sizeof(text), "-----");
      }
      lv_label_set_text(g_desc_label, "CPU");
      lv_label_set_text(g_icon_label, LV_SYMBOL_SETTINGS);
      lv_label_set_text(g_value_label, text);
      break;
    }
    /* --- CPU load: "CPU % 23" (whole percent) --- */
    case 2: {
      int cpu_pct = read_cpu_load_percent();
      if (cpu_pct >= 0) {
        snprintf(text, sizeof(text), "%d %%", cpu_pct);
      } else {
        snprintf(text, sizeof(text), "-----");
      }
      lv_label_set_text(g_desc_label, "CPU");
      lv_label_set_text(g_icon_label, LV_SYMBOL_SETTINGS);
      lv_label_set_text(g_value_label, text);
      break;
    }
    /* --- Memory: "MEM % 20" (whole percent) --- */
    case 3: {
      int mem_pct = read_mem_percent();
      if (mem_pct >= 0) {
        snprintf(text, sizeof(text), "%d %%", mem_pct);
      } else {
        snprintf(text, sizeof(text), "-----");
      }
      lv_label_set_text(g_desc_label, "RAM");
      lv_label_set_text(g_icon_label, LV_SYMBOL_BARS);
      lv_label_set_text(g_value_label, text);
      break;
    }
    /* --- Disk: "DISK GB 0.5 / 3.2" (one digit after point) --- */
    case 4: {
      uint64_t used_tenths = 0u;
      uint64_t total_tenths = 0u;
      if (read_disk_gb(&used_tenths, &total_tenths) == 0) {
        snprintf(text, sizeof(text),
               "%lu.%lu / %lu.%lu",
               (unsigned long) (used_tenths / 10u),
               (unsigned long) (used_tenths % 10u),
               (unsigned long) (total_tenths / 10u),
               (unsigned long) (total_tenths % 10u));
      } else {
        snprintf(text, sizeof(text), "-----");
      }
      lv_label_set_text(g_desc_label, "SD CARD");
      lv_label_set_text(g_icon_label, LV_SYMBOL_SD_CARD);
      lv_label_set_text(g_value_label, text);
      break;
    }
    /* --- Calendar Date --- */
    case 5: {
      lv_obj_set_hidden(g_calendar_day_label, false);
      lv_obj_set_hidden(g_calendar_weekday_label, false);
      lv_obj_set_hidden(g_calendar_month_label, false);
      lv_obj_set_hidden(g_desc_label, true);
      lv_obj_set_hidden(g_icon_label, true);
      lv_obj_set_hidden(g_value_label, true);

      /* Set the calendar to the current local date. */
      time_t now;
      struct tm *tm;
      time(&now);
      tm = localtime(&now);
      if (tm != NULL) {
        snprintf(text, sizeof(text), "%02u", (uint32_t) tm->tm_mday);
        lv_label_set_text(g_calendar_day_label, text);

        uint32_t month = (uint32_t) tm->tm_mon + 1;
        switch (month) {
          case 1:
            lv_label_set_text(g_calendar_month_label, "JANUARY");
            break;
          case 2:
            lv_label_set_text(g_calendar_month_label, "FEBRUARY");
            break;
          case 3:
            lv_label_set_text(g_calendar_month_label, "MARCH");
            break;
          case 4:
            lv_label_set_text(g_calendar_month_label, "APRIL");
            break;
          case 5:
            lv_label_set_text(g_calendar_month_label, "MAY");
            break;
          case 6:
            lv_label_set_text(g_calendar_month_label, "JUNE");
            break;
          case 7:
            lv_label_set_text(g_calendar_month_label, "JULY");
            break;
          case 8:
            lv_label_set_text(g_calendar_month_label, "AUGUST");
            break;
          case 9:
            lv_label_set_text(g_calendar_month_label, "SEPTEMBER");
            break;
          case 10:
            lv_label_set_text(g_calendar_month_label, "OCTOBER");
            break;
          case 11:
            lv_label_set_text(g_calendar_month_label, "NOVEMBER");
            break;
          case 12:
            lv_label_set_text(g_calendar_month_label, "DECEMBER");
            break;
          default:
            lv_label_set_text(g_calendar_month_label, "-----");
            break;
        }

        uint32_t wday = (uint32_t) tm->tm_wday;
        if (wday == 0 || wday == 6) {
          lv_obj_set_style_text_color(g_calendar_day_label, lv_color_hex(0xFF5A5Au), LV_PART_MAIN);
        } else {
          lv_obj_set_style_text_color(g_calendar_day_label, lv_color_hex(0xC8D4E0u), LV_PART_MAIN);
        }
        switch (wday) {
          case 0:
            lv_label_set_text(g_calendar_weekday_label, "SUNDAY");
            break;
          case 1:
            lv_label_set_text(g_calendar_weekday_label, "MONDAY");
            break;
          case 2:
            lv_label_set_text(g_calendar_weekday_label, "TUESDAY");
            break;
          case 3:
            lv_label_set_text(g_calendar_weekday_label, "WEDNESDAY");
            break;
          case 4:
            lv_label_set_text(g_calendar_weekday_label, "THURSDAY");
            break;
          case 5:
            lv_label_set_text(g_calendar_weekday_label, "FRIDAY");
            break;
          case 6:
            lv_label_set_text(g_calendar_weekday_label, "SATURDAY");
            break;
          default:
            lv_label_set_text(g_calendar_weekday_label, "-----");
            break;
        }
      }
      break;
    }
  }

  g_sysmon_cycle++;
  if (g_sysmon_cycle > STATS_PARAMETERS_CNT ) {
    g_sysmon_cycle = 1u;
  }
}

/**
 * @brief Create the system monitor screen.
 *
 * Builds a dark screen with a title and four stat lines, each on its own
 * line with a different foreground color. Sets the backlight to the default
 * brightness and starts the stats refresh timer.
 *
 * @param parent Active screen to add objects to.
 */
static void create_sysmon_screen(lv_obj_t *parent)
{
  lv_obj_set_style_bg_color(parent, lv_color_hex(COLOR_BG), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

  create_label(parent, &g_desc_label, "-----", COLOR_FG, 33);
  lv_obj_set_style_text_font(g_desc_label, &lv_font_montserrat_32, LV_PART_MAIN);
  create_label(parent, &g_icon_label, LV_SYMBOL_SETTINGS, COLOR_FG, 96);
  lv_obj_set_style_text_font(g_icon_label, &lv_font_montserrat_48, LV_PART_MAIN);
  create_label(parent, &g_value_label, "-----", COLOR_FG, 175);
  lv_obj_set_style_text_font(g_value_label, &lv_font_montserrat_32, LV_PART_MAIN);

  create_label(parent, &g_calendar_weekday_label, "-----", COLOR_FG, 33);
  lv_obj_set_style_text_font(g_calendar_weekday_label, &lv_font_montserrat_32, LV_PART_MAIN);
  lv_obj_set_hidden(g_calendar_weekday_label, true);
  create_label(parent, &g_calendar_day_label, "--", COLOR_FG, 96);
  lv_obj_set_style_text_font(g_calendar_day_label, &lv_font_montserrat_48, LV_PART_MAIN);
  lv_obj_set_hidden(g_calendar_day_label, true);
  create_label(parent, &g_calendar_month_label, "-----", COLOR_FG, 175);
  lv_obj_set_style_text_font(g_calendar_month_label, &lv_font_montserrat_32, LV_PART_MAIN);
  lv_obj_set_hidden(g_calendar_month_label, true);

  /* Fixed backlight brightness (net control will override this later). */
  if (display_backlight_set_brightness(DEFAULT_BACKLIGHT_BRIGHTNESS) != 0) {
    SD_LOGW("cannot set default backlight brightness to %u%%",
            DEFAULT_BACKLIGHT_BRIGHTNESS);
  }

  /* Show the first page immediately (so the screen is not blank until the
   * first timer fires), then refresh periodically. The timer is deleted in
   * destroy_sysmon() when the app is switched away. */
  update_stats(NULL);
  g_stats_timer = lv_timer_create(update_stats, STATS_UPDATE_PERIOD_MS, NULL);
}

/**
 * @brief Release the system monitor app's resources.
 *
 * Deletes the stats timer and clears object references so no dangling
 * callbacks remain after the app is switched away.
 */
static void destroy_sysmon(void)
{
  if (g_stats_timer != NULL) {
    lv_timer_del(g_stats_timer);
    g_stats_timer = NULL;
  }
  g_icon_label = NULL;
  g_value_label = NULL;
  g_calendar_day_label = NULL;
  g_calendar_month_label = NULL;
  g_calendar_weekday_label = NULL;
  g_cpu_initialized = 0;
  g_cpu_prev_total = 0u;
  g_cpu_prev_idle = 0u;
}

/**
 * @brief Handle a DATA payload (not used in Phase 1).
 *
 * @param payload Payload bytes (unused).
 * @param len Payload length in bytes (unused).
 */
static void on_sysmon_data(const uint8_t *payload, size_t len)
{
  (void) payload;
  (void) len;
  /* No DATA handling in Phase 1; reserved for Phase 3. */
}

const sd_app_t app_sysmon = {
  .id = "sysmon",
  .name = "System Monitor",
  .create = create_sysmon_screen,
  .destroy = destroy_sysmon,
  .on_data = on_sysmon_data,
};
