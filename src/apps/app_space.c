/**
 * @file app_space.c
 * @brief Space slideshow app: cycles through planet images on a dark background.
 *
 * Shows a full-screen image in the center of the display, switching to the
 * next image every 5 seconds. Images are loaded from src/icons/ (all
 * planet/space icons) using their prepared `lv_image_dsc_t` descriptors.
 */

#include "sysdisp/app/app.h"
#include "sysdisp/log.h"

#include <lvgl.h>

/** @brief Image descriptors defined in src/icons/ (all planet/space icons). */
LV_IMAGE_DECLARE(mercury);
LV_IMAGE_DECLARE(sun);
LV_IMAGE_DECLARE(mars);
LV_IMAGE_DECLARE(earth);
LV_IMAGE_DECLARE(asteroid);
LV_IMAGE_DECLARE(jupiter);
LV_IMAGE_DECLARE(venus);
LV_IMAGE_DECLARE(supernova);
LV_IMAGE_DECLARE(neptune);
LV_IMAGE_DECLARE(blackhole);
LV_IMAGE_DECLARE(thanatos);
LV_IMAGE_DECLARE(pluto);
LV_IMAGE_DECLARE(saturn);
LV_IMAGE_DECLARE(uranus);
LV_IMAGE_DECLARE(moon);

/** @brief Background color (dark, same as other apps). */
#define COLOR_BG 0x102030u

/** @brief Slideshow interval in milliseconds (5 s). */
#define SLIDESHOW_PERIOD_MS 5000u

/** @brief Number of images in the slideshow. */
#define IMAGE_CNT 15u

/** @brief Foreground color white soft */
#define COLOR_FG 0xE6EDF3u

/** @brief Image descriptors in display order. */
static const lv_image_dsc_t *g_space_images[IMAGE_CNT] = {
  &mercury,
  &sun,
  &mars,
  &earth,
  &asteroid,
  &jupiter,
  &venus,
  &neptune,
  &blackhole,
  &pluto,
  &saturn,
  &uranus,
  &moon,
  &supernova,
  &thanatos,
};

/** @brief Image descriptors in display order. */
static const char *g_space_names[IMAGE_CNT] = {
  "Mercury",
  "Sun",
  "Mars",
  "Earth",
  "Asteroid",
  "Jupiter",
  "Venus",
  "Neptune",
  "Blackhole",
  "Pluto",
  "Saturn",
  "Uranus",
  "Moon",
  "Supernova",
  "Thanatos",
};

/** @brief Current image index. */
static uint8_t g_space_image_idx = 0u;

/** @brief Image description. */
static lv_obj_t *g_space_desc;

/** @brief Image widget object. */
static lv_obj_t *g_space_img;

/** @brief Slideshow timer. */
static lv_timer_t *g_space_slideshow_timer;

/**
 * @brief Switch to the next image in the slideshow.
 *
 * Advances the image index, wraps around, and updates the image widget's
 * source. Runs on the LVGL thread via timer callback.
 *
 * @param timer LVGL timer (unused).
 */
static void next_space(lv_timer_t *timer)
{
  (void) timer;

  g_space_image_idx++;
  if (g_space_image_idx >= IMAGE_CNT) {
    g_space_image_idx = 0u;
  }

  lv_label_set_text(g_space_desc, g_space_names[g_space_image_idx]);
  lv_img_set_src(g_space_img, g_space_images[g_space_image_idx]);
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
 * @brief Create the space slideshow screen.
 *
 * Builds a dark screen with an LVGL image widget centered on the screen,
 * showing the first image, and starts a 5-second timer to cycle to the next
 * image.
 *
 * @param parent Active screen to add objects to.
 */
static void create_space_screen(lv_obj_t *parent)
{
  lv_obj_set_style_bg_color(parent, lv_color_hex(COLOR_BG), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, LV_PART_MAIN);

  create_label(parent, &g_space_desc, "-----", COLOR_FG, 15);
  lv_obj_set_style_text_font(g_space_desc, &lv_font_montserrat_30, LV_PART_MAIN);

  g_space_img = lv_img_create(parent);
  lv_img_set_src(g_space_img, g_space_images[g_space_image_idx]);
  lv_obj_align(g_space_img, LV_ALIGN_TOP_MID, 0, 70);

  /* Show the first image immediately, then cycle every 5 seconds. The timer
   * is deleted in destroy_space() when the app is switched away. */
  g_space_slideshow_timer = lv_timer_create(next_space, SLIDESHOW_PERIOD_MS, NULL);
}

/**
 * @brief Release the space app's resources.
 *
 * Deletes the slideshow timer and clears object references so no dangling
 * callbacks remain after the app is switched away.
 */
static void destroy_space(void)
{
  if (g_space_slideshow_timer != NULL) {
    lv_timer_del(g_space_slideshow_timer);
    g_space_slideshow_timer = NULL;
  }
  g_space_img = NULL;
  g_space_image_idx = 0u;
}

/**
 * @brief Handle a DATA payload (not used in Phase 1).
 *
 * @param payload Payload bytes (unused).
 * @param len Payload length in bytes (unused).
 */
static void on_space_data(const uint8_t *payload, size_t len)
{
  (void) payload;
  (void) len;
  /* No DATA handling in Phase 1; reserved for Phase 3. */
}

const sd_app_t app_space = {
  .id = "space",
  .name = "Space Slideshow",
  .create = create_space_screen,
  .destroy = destroy_space,
  .on_data = on_space_data,
};
