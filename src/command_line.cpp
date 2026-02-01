#include <calc/command_line.h>

#include <calc/errors.h>

#include <string>

namespace calc {

CommandLineOptions CommandLineParser::parse(int argc, char** argv) const
{
    CommandLineOptions options {};
    if (argc <= 1) {
        throw InputError("usage", "Usage: calc --file <path>");
    }

    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--file") {
            if (i + 1 >= argc) {
                throw InputError("usage", "Missing value for --file. Usage: calc --file <path>");
            }
            if (!options.file_path.empty()) {
                throw InputError("usage", "Duplicate --file option. Usage: calc --file <path>");
            }
            options.file_path = argv[++i];
            continue;
        }
        if (arg.rfind("--file=", 0) == 0) {
            if (!options.file_path.empty()) {
                throw InputError("usage", "Duplicate --file option. Usage: calc --file <path>");
            }
            options.file_path = arg.substr(std::string("--file=").size());
            if (options.file_path.empty()) {
                throw InputError("usage", "Empty value for --file. Usage: calc --file <path>");
            }
            continue;
        }
        throw InputError("usage", "Unknown argument: " + arg + ". Usage: calc --file <path>");
    }

    if (options.file_path.empty()) {
        throw InputError("usage", "Missing --file option. Usage: calc --file <path>");
    }

    return options;
}

} // namespace calc
