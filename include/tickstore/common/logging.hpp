#pragma once
// Minimal thread-safe levelled logger writing to stderr.
#include <sstream>
#include <string>

namespace ts {

enum class LogLevel { kDebug = 0, kInfo, kWarn, kError };

void set_log_level(LogLevel level);
LogLevel log_level();
void log_line(LogLevel level, const std::string& message);

class LogStream {
public:
    explicit LogStream(LogLevel level) : level_(level) {}
    ~LogStream() { log_line(level_, stream_.str()); }
    template <typename T>
    LogStream& operator<<(const T& value) {
        stream_ << value;
        return *this;
    }

private:
    LogLevel level_;
    std::ostringstream stream_;
};

}  // namespace ts

#define TS_LOG(level) ::ts::LogStream(::ts::LogLevel::k##level)
