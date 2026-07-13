#pragma once

#include <ctime>
#include <ostream>
#include <string>

// Selects where a formatted message is written.
enum class OutputMode {
    CONSOLE_FILE = 0,
    CONSOLE = 1,
    FILE = 2,
};

// printf-style formatting helper returning a std::string.
std::string format_string(const char* fmt, ...);
// Format the timestamp printed at the start of experiment runs.
std::string start_time_string(std::time_t time_value);
// Lazily returns the output file stream used by experiment logging.
std::ostream* get_file_out();
// Write a message according to mode. If file_out is null, the shared file stream
// is used for file output.
void output(std::string output_string, OutputMode mode, std::ostream* file_out = nullptr);
// Format elapsed milliseconds with the supplied label.
std::string duration_string(long long total_milliseconds, const std::string& label);
