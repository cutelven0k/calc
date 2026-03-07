#include <calc/command_line.h>

#include <calc/errors.h>

#include <getopt.h>

#include <string>

namespace calc {

CommandLineOptions CommandLineParser::parse(int argc, char** argv) const
{
    CommandLineOptions options {};
    const std::string usage = "Usage: calc --json <json>";

    if (argc <= 1) {
        throw InputError(InputErrorCode::usage, "Missing JSON input. " + usage);
    }

    optind = 0;
    opterr = 0;

    const option long_options[] = {
        { "json", required_argument, nullptr, 'j' },
        { 0, 0, 0, 0 },
    };

    while (true) {
        const int c = getopt_long(argc, argv, "j:", long_options, nullptr);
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
        if (options.json_text.empty() && remaining == 1) {
            options.json_text = argv[optind];
        } else {
            throw InputError(InputErrorCode::usage, "Unexpected positional arguments. " + usage);
        }
    }

    if (options.json_text.empty()) {
        throw InputError(InputErrorCode::usage, "Missing JSON input. " + usage);
    }

    return options;
}

} // namespace calc
