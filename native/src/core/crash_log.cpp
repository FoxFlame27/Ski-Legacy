#include "core/crash_log.h"
#include "core/log.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <share.h>
#include <wchar.h>
#endif

namespace sl::crash_log {
namespace {
constexpr int KEEP = 40;
char kept[KEEP][240];      // the last messages (plain memory: nothing is allocated once it crashes)
int keptN = 0;
char card[200] = "not started yet";
char thrown[300] = "";
std::FILE* out = nullptr;
bool hush = true;

#if defined(_WIN32)
wchar_t crashFile[1200];
HANDLE wake = nullptr, done = nullptr;
EXCEPTION_POINTERS* what = nullptr;
DWORD whose = 0;
volatile LONG once = 0;

std::wstring wide(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}
void put(HANDLE f, const char* s) { DWORD n = 0; WriteFile(f, s, DWORD(std::strlen(s)), &n, nullptr); }
void spot(HANDLE f, DWORD64 pc) {
  char b[400], name[MAX_PATH] = "?";
  HMODULE m = nullptr;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, LPCSTR(pc), &m);
  if (m) GetModuleFileNameA(m, name, sizeof name);
  const char* s = std::strrchr(name, '\\');
  std::snprintf(b, sizeof b, "  %s + 0x%llx\r\n", s ? s + 1 : name, (unsigned long long)(pc - DWORD64(m)));
  put(f, b);
}
// (on a thread of its own, waiting since the start: after a stack overflow the crashed one has no room left to work in)
DWORD WINAPI report(void*) {
  WaitForSingleObject(wake, INFINITE);
  HANDLE f = CreateFileW(crashFile, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f != INVALID_HANDLE_VALUE && what) {
    const EXCEPTION_RECORD& r = *what->ExceptionRecord;
    char b[500];
    SYSTEMTIME t;
    GetSystemTime(&t);
    std::snprintf(b, sizeof b, "Ski Legacy crashed (%s %s), %04d-%02d-%02d %02d:%02d UTC\r\nwhat: 0x%08lx %s%s\r\n", __DATE__, __TIME__, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, r.ExceptionCode,
                  r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? "(memory it may not touch)" : r.ExceptionCode == EXCEPTION_STACK_OVERFLOW ? "(stack overflow)" : thrown[0] ? "(an error nobody caught) " : "", thrown);
    put(f, b);
    if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters > 1) {
      std::snprintf(b, sizeof b, "%s address 0x%llx\r\n", r.ExceptionInformation[0] ? "writing" : "reading", (unsigned long long)r.ExceptionInformation[1]);
      put(f, b);
    }
    std::snprintf(b, sizeof b, "graphics: %s\r\nthread: %lu\r\nwhere (the newest first):\r\n", card, whose);
    put(f, b);
    CONTEXT c = *what->ContextRecord;
#if defined(_M_X64) || defined(__x86_64__)
    for (int i = 0; i < 40 && c.Rip; i++) {
      spot(f, c.Rip);
      DWORD64 base = 0;
      const PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
      if (!fn) { if (i || IsBadReadPtr(reinterpret_cast<void*>(c.Rsp), 8)) break; c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp); c.Rsp += 8; continue; }
      void* data = nullptr;
      DWORD64 frame = 0;
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, fn, &c, &data, &frame, nullptr);
    }
#else
    spot(f, DWORD64(r.ExceptionAddress));
#endif
    put(f, "the last messages:\r\n");
    for (int i = keptN > KEEP ? keptN - KEEP : 0; i < keptN; i++) { put(f, "  "); put(f, kept[i % KEEP]); put(f, "\r\n"); }
  }
  if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
  if (!hush) {
    static wchar_t say[1600];
    _snwprintf_s(say, _TRUNCATE, L"Ski Legacy has crashed, sorry.\n\nWhat happened is written down here:\n%ls\n\nPlease send this file along when you tell us about it.", crashFile);
    MessageBoxW(nullptr, say, L"Ski Legacy", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
  }
  SetEvent(done);
  return 0;
}
LONG WINAPI crashed(EXCEPTION_POINTERS* e) {
  if (InterlockedExchange(&once, 1)) { Sleep(INFINITE); }   // (a second thread while the first is being written down)
  what = e;
  whose = GetCurrentThreadId();
  SetEvent(wake);
  WaitForSingleObject(done, INFINITE);
  return EXCEPTION_EXECUTE_HANDLER;
}
#endif

[[noreturn]] void nobodyCaught() {
  if (const std::exception_ptr p = std::current_exception()) {
    try { std::rethrow_exception(p); }
    catch (const std::exception& e) { std::snprintf(thrown, sizeof thrown, "%s", e.what()); }
    catch (...) { std::snprintf(thrown, sizeof thrown, "unknown"); }
  }
  std::fprintf(stderr, "error: nobody caught: %s\n", thrown);
  if (out) { std::fprintf(out, "error: nobody caught: %s\n", thrown); std::fflush(out); }
#if defined(_WIN32)
  RaiseException(0xE0534C31, EXCEPTION_NONCONTINUABLE, 0, nullptr);   // (into the report above)
#endif
  std::abort();
}
} // namespace

void install(const std::string& folder, bool quiet) {
  hush = quiet;
  std::set_terminate(nobodyCaught);
#if defined(_WIN32)
  const std::wstring w = wide(folder);
  _snwprintf_s(crashFile, _TRUNCATE, L"%lscrash.txt", w.c_str());
  if (!quiet) out = _wfsopen((w + L"log.txt").c_str(), L"w", _SH_DENYWR);
  wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  CloseHandle(CreateThread(nullptr, 256 * 1024, report, nullptr, 0, nullptr));
  SetUnhandledExceptionFilter(crashed);
  ULONG room = 64 * 1024;
  SetThreadStackGuarantee(&room);
#else
  (void)folder;
#endif
}

// (under core/log.cpp's lock)
void line(const char* text) {
  std::snprintf(kept[keptN % KEEP], sizeof kept[0], "%s", text);
  keptN++;
  if (out) { std::fputs(text, out); std::fputc('\n', out); std::fflush(out); }
}

void graphics(const std::string& s) { std::snprintf(card, sizeof card, "%s", s.c_str()); }

void cannotStart(const std::string& why) {
  SL_ERROR("cannot start: %s", why.c_str());
#if defined(_WIN32)
  if (!hush) MessageBoxW(nullptr, wide(why).c_str(), L"Ski Legacy", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
#endif
}

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4717)
#endif
static int deeper(int n) { volatile char big[4096]; big[n % 4096] = char(n); return n < 0 ? 0 : deeper(n + 1) + big[(n * 7) % 4096]; }
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
void test() {
  const char* e = std::getenv("SKI_LEGACY_TESTCRASH");
  if (!e) return;
  SL_INFO("crashing on purpose: %s", e);
  if (!std::strcmp(e, "read")) { volatile int* p = reinterpret_cast<int*>(size_t(std::strlen(e)) * 16); SL_INFO("%d", *p); }
  if (!std::strcmp(e, "stack")) SL_INFO("%d", deeper(1));
  if (!std::strcmp(e, "throw")) throw std::runtime_error("thrown on purpose");
}
} // namespace sl::crash_log
