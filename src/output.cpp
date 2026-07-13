#include "output.h"

#include "upper_bound_improvement.h"

// Standard library support for printf-style formatting and stream output.
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <iostream>

namespace {
// Fixed-size buffer used for short progress and status messages.
constexpr size_t kFormatBufferSize = 512;
}  // namespace

// Format short strings using printf-style arguments.
std::string format_string(const char* fmt, ...) {
    char buf[kFormatBufferSize];
    va_list args;
    va_start(args, fmt);
    int written = std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (written <= 0) {
        return std::string();
    }
    size_t len = static_cast<size_t>(written);
    // vsnprintf returns the length that would have been written, so clamp the
    // result when the message was truncated to the fixed-size buffer.
    if (len >= sizeof(buf)) {
        len = sizeof(buf) - 1;
    }
    return std::string(buf, len);
}

// Convert a start time into the timestamp format used in experiment logs.
std::string start_time_string(std::time_t time_value) {
    std::tm local_tm = *std::localtime(&time_value);
    char time_buf[32];
    std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", &local_tm);
    return format_string("Start time: %s\n", time_buf);
}

/*
mode =
OutputMode::CONSOLE_FILE - console and file (if provided)
OutputMode::CONSOLE - console
OutputMode::FILE - file (if provided)
*/
void output(std::string output_string, OutputMode mode, std::ostream* file_out) {
    // OUTPUT disables all experiment logging at compile time.
    if (!OUTPUT) return;
    switch (mode) {
        case OutputMode::CONSOLE_FILE:
            // Console output is controlled separately so batch runs can keep
            // detailed logs in files without flooding stdout.
            if(CONSOLE_OUTPUT) std::cout << output_string;
            if (file_out != nullptr && file_out != &std::cout) {
                *file_out << output_string;
            }
            break;
        case OutputMode::CONSOLE:
            if(CONSOLE_OUTPUT) std::cout << output_string;
            break;
        case OutputMode::FILE:
            // File-only output is skipped silently when no file stream exists.
            if (file_out != nullptr) {
                *file_out << output_string;
            }
            break;
        default:
            break;
    }
}

// Convert elapsed milliseconds into a compact day/hour/minute/second string.
std::string duration_string(long long total_milliseconds, const std::string& label) {
    long long days = total_milliseconds / (24 * 60 * 60 * 1000);
    total_milliseconds %= (24 * 60 * 60 * 1000);

    long long hours = total_milliseconds / (60 * 60 * 1000);
    total_milliseconds %= (60 * 60 * 1000);

    long long minutes = total_milliseconds / (60 * 1000);
    total_milliseconds %= (60 * 1000);

    long long seconds = total_milliseconds / 1000;
    long long milliseconds = total_milliseconds % 1000;

    std::string result = format_string("%s: ", label.c_str());
    if (days > 0) result += format_string("%lldd ", days);
    if (hours > 0) result += format_string("%lldh ", hours);
    if (minutes > 0) result += format_string("%lldm ", minutes);
    if (seconds > 0) result += format_string("%llds ", seconds);
    if (milliseconds > 0) result += format_string("%lldms", milliseconds);
    result += "\n";
    return result;
}
