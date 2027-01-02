#include "core/log.h"
#include "core/crash_log.h"
#include <cstdarg>
#include <mutex>

namespace sl {
void logPrint(int level, const char* fmt, ...) {
  static std::mutex m;
  std::lock_guard<std::mutex> lock(m);
  FILE* out = level >= 2 ? stderr : stdout;
  static const char* tags[] = {"", "warning: ", "error: "};
  const char* tag = tags[level < 0 ? 0 : (level > 2 ? 2 : level)];
  std::fputs(tag, out);
  va_list ap, ap2;
  va_start(ap, fmt);
  va_copy(ap2, ap);
  std::vfprintf(out, fmt, ap);
  va_end(ap);
  static char text[1200];
  const int n = std::snprintf(text, sizeof text, "%s", tag);
  std::vsnprintf(text + n, sizeof text - size_t(n), fmt, ap2);
  va_end(ap2);
  crash_log::line(text);
  std::fputc('\n', out);
  std::fflush(out);
}
} // namespace sl
