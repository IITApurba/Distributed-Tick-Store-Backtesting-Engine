#include "tickstore/common/logging.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>

namespace ts {
namespace {
std::atomic<LogLevel> g_level{LogLevel::kInfo};
std::mutex g_mutex;
}  // namespace

void set_log_level(LogLevel level) { g_level.store(level); }
LogLevel log_level() { return g_level.load(); }

void log_line(LogLevel level, const std::string& message) {
    if (level < g_level.load()) return;
    static constexpr const char* kNames[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    std::lock_guard lock(g_mutex);
    std::fprintf(stderr, "%lld.%03lld %-5s %s\n", static_cast<long long>(now / 1000),
                 static_cast<long long>(now % 1000), kNames[static_cast<int>(level)],
                 message.c_str());
}

}  // namespace ts
