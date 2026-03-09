#include <calc/command_line.h>

#include <calc/errors.h>

#include <getopt.h>

#include <string>

namespace calc {

CommandLineOptions CommandLineParser::parse(int argc, char** argv) const
{
    CommandLineOptions options {};
    const std::string usage = "Usage: calc --json <json>\n"
                              "   or: calc <json>\n"
                              "   or: calc --service --socket <path>";

    if (argc <= 1) {
        throw InputError(InputErrorCode::usage, "Missing JSON input. " + usage);
    }

    optind = 0;
    opterr = 0;

    const option long_options[] = {
        { "json", required_argument, nullptr, 'j' },
        { "service", no_argument, nullptr, 's' },
        { "socket", required_argument, nullptr, 'S' },
        { 0, 0, 0, 0 },
    };

    while (true) {
        const int c = getopt_long(argc, argv, "j:sS:", long_options, nullptr);
        if (c == -1) {
            break;
        }

        switch (c) {
        case 'j': {
            if (!options.json_text.empty()) {
                throw InputError(InputErrorCode::usage, "Duplicate --json option. " + usage);
            }
            const std::string value = (optarg != nullptr) ? std::string(optarg) : std::string();
            if (value.empty()) {
                throw InputError(InputErrorCode::usage, "Empty value for --json. " + usage);
            }
            options.json_text = value;
            break;
        }
        case 'S': {
            if (!options.socket.empty()) {
                throw InputError(InputErrorCode::usage, "Duplicate --socket option. " + usage);
            }
            const std::string value = (optarg != nullptr) ? std::string(optarg) : std::string();
            if (value.empty()) {
                throw InputError(InputErrorCode::usage, "Empty value for --socket. " + usage);
            }
            options.socket = value;
            break;
        }
        case 's': {
            if (options.mode == RunMode::service) {
                throw InputError(InputErrorCode::usage, "Duplicate --service option. " + usage);
            }
            options.mode = RunMode::service;
            break;
        }
        case '?': {
            throw InputError(InputErrorCode::usage, "Invalid arguments. " + usage);
        }
        default: {
            throw InputError(InputErrorCode::usage, "Invalid arguments. " + usage);
        }
        }
    }

    const int remaining = argc - optind;
    if (remaining > 0) {
        if (options.mode == RunMode::cli && options.json_text.empty() && remaining == 1) {
            options.json_text = argv[optind];
        } else {
            throw InputError(InputErrorCode::usage, "Unexpected positional arguments. " + usage);
        }
    }

    if (options.mode == RunMode::cli && options.json_text.empty()) {
        throw InputError(InputErrorCode::usage, "Missing JSON input. " + usage);
    }
    if (options.mode == RunMode::service && options.socket.empty()) {
        throw InputError(InputErrorCode::usage, "Missing socket input. " + usage);
    }
    if (options.mode == RunMode::service && !options.json_text.empty()) {
        throw InputError(InputErrorCode::usage, "The --json option is not supported in --service mode. " + usage);
    }

    return options;
}

} // namespace calc
