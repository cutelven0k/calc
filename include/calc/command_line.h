#pragma once
#ifndef CALC_COMMAND_LINE_H
#define CALC_COMMAND_LINE_H

#include <filesystem>
#include <cstdint>
#include <string>

namespace calc {

enum class RunMode : uint8_t {
    cli = 0,
    service
};

struct CommandLineOptions {
    std::string json_text;
    std::filesystem::path socket;
    RunMode mode = RunMode::cli;
};

class CommandLineParser {
public:
    CommandLineOptions parse(int argc, char** argv) const;
};

} // namespace calc

#endif // CALC_COMMAND_LINE_H
