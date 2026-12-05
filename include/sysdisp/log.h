/**
 * @file log.h
 * @brief Small logging helpers used by all modules.
 *
 * Logging is enabled by default. Define SD_LOG_ENABLED=0 at build time to
 * compile out all log output. Define SD_DEBUG to enable SD_LOGD() messages.
 */

#ifndef SYSDISP_LOG_H
#define SYSDISP_LOG_H

#include <stdarg.h>
#include <stdio.h>

#ifndef SD_LOG_ENABLED
#define SD_LOG_ENABLED 1
#endif

#if defined(__GNUC__) || defined(__clang__)
#define SD_PRINTF_FORMAT(format_index, first_argument)                                           \
    __attribute__((format(printf, format_index, first_argument)))
#else
#define SD_PRINTF_FORMAT(format_index, first_argument)
#endif

#if SD_LOG_ENABLED
/**
 * @brief Write one tagged log line to a stream.
 *
 * The line is flushed immediately so output is visible when the program is
 * connected to a terminal or redirected to a file.
 */
static inline void sd_log(FILE *stream, const char *tag,
                          const char *format, ...) SD_PRINTF_FORMAT(3, 4);

static inline void sd_log(FILE *stream, const char *tag,
                          const char *format, ...)
{
  va_list arguments;

  fprintf(stream, "[%s] ", tag);
  va_start(arguments, format);
  vfprintf(stream, format, arguments);
  va_end(arguments);
  fputc('\n', stream);
  fflush(stream);
}
#else
static inline void sd_log(FILE *stream, const char *tag,
                          const char *format, ...)
{
  (void) stream;
  (void) tag;
  (void) format;
}
#endif

/** @brief Log an informational message to stdout. */
#define SD_LOGI(...) sd_log(stdout, "INFO", __VA_ARGS__)

/** @brief Log a warning to stderr. */
#define SD_LOGW(...) sd_log(stderr, "WARN", __VA_ARGS__)

/** @brief Log an error to stderr. */
#define SD_LOGE(...) sd_log(stderr, "ERROR", __VA_ARGS__)

#ifdef SD_DEBUG
/** @brief Log a debug message to stdout when SD_DEBUG is defined. */
#define SD_LOGD(...) sd_log(stdout, "DEBUG", __VA_ARGS__)
#else
#define SD_LOGD(...) ((void)0)
#endif

#endif
