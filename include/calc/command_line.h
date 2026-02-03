#pragma once
#ifndef CALC_COMMAND_LINE_H
#define CALC_COMMAND_LINE_H

#include <string>

namespace calc {

struct CommandLineOptions {
    std::string json_text;
};

class CommandLineParser {
public:
    CommandLineOptions parse(int argc, char** argv) const;
};

} // namespace calc

#endif // CALC_COMMAND_LINE_H
