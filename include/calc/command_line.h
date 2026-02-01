#pragma once

#include <string>

namespace calc {

struct CommandLineOptions {
    std::string file_path;
};

class CommandLineParser {
public:
    CommandLineOptions parse(int argc, char** argv) const;
};

} // namespace calc
