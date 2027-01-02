// What happened when the game stopped (Jan 2 2027, the user: "the game doesnt work on windlws it crashes"): a Windows
// program has no console, so a crash said nothing at all. Now the messages of this run go into log.txt in the save folder,
// and a crash adds crash.txt there (what, where in the program, the calls that led to it, the graphics card, the last
// messages) and says where it lies.
#pragma once
#include <string>

namespace sl::crash_log {
/// folder: the save folder (UTF-8, with its slash). quiet: no message box (test runs)
void install(const std::string& folder, bool quiet);
/// every line of the log (core/log.cpp)
void line(const char* text);
/// the graphics card, for the report
void graphics(const std::string& s);
/// the game cannot start: say why (a message box on Windows; the log everywhere)
void cannotStart(const std::string& why);
/// (debug) SKI_LEGACY_TESTCRASH=read|stack|throw: crash on purpose, to see that the report is written
void test();
} // namespace sl::crash_log
