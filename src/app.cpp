#include <calc/app.h>

#include <calc/command_line.h>
#include <calc/errors.h>
#include <calc/json_parser.h>
#include <calc/logger.h>

#include <filesystem>
#include <iostream>

namespace calc {

int App::run(int argc, char** argv)
{
    auto logger = Logger::instance().get();
    try {
        return run_impl(argc, argv);
    } catch (const InputError& error) {
        logger->error("{}", error.what());
        write_json(make_json(Response::error(error.code(), error.what())));
        return 1;
    } catch (const MathError& error) {
        logger->error("{}", error.what());
        write_json(make_json(Response::error(error.code(), error.what())));
        return 2;
    } catch (const CalcError& error) {
        logger->error("{}", error.what());
        write_json(make_json(Response::error(error.code(), error.what())));
        return 3;
    } catch (const std::exception& error) {
        logger->error("{}", error.what());
        write_json(make_json(Response::error("internal", error.what())));
        return 3;
    }
}

int App::run_impl(int argc, char** argv)
{
    CommandLineParser parser;
    const CommandLineOptions options = parser.parse(argc, argv);

    JsonRequestParser json_parser;
    const Request request = json_parser.parse_file(std::filesystem::path(options.file_path));

    Calculator calculator;
    const CalcValue result = calculator.compute(request);

    write_json(make_json(Response::success(result)));
    return 0;
}

nlohmann::json App::make_json(const Response& response) const
{
    nlohmann::json value;
    value["ok"] = response.ok();

    if (response.ok()) {
        std::visit([&value](const auto& v) { value["result"] = v; }, response.value().value());
        return value;
    }

    value["error"] = response.code();
    value["message"] = response.message();
    return value;
}

void App::write_json(const nlohmann::json& value) const
{
    std::cout << value.dump() << '\n';
}

} // namespace calc
