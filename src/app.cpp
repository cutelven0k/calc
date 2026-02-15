#include <calc/app.h>

#include <calc/command_line.h>
#include <calc/errors.h>
#include <calc/json_parser.h>
#include <calc/logger.h>
#include <iostream>

namespace calc {

App::App(Cache& cache)
    : cache_(cache)
{
}

int App::run(int argc, char** argv)
{
    try {
        const CommandLineOptions options = parser_.parse(argc, argv);
        const Request request = json_parser_.parse_json(options.json_text);
        if (const auto cached = cache_.find(request); cached.has_value()) {
            write_json(make_json(Response::success(cached.value())));
            return 0;
        }
        const CalcValue result = calculator_.compute(request);
        cache_.insert(request, result);

        write_json(make_json(Response::success(result)));
        return 0;
    } catch (const InputError& error) {
        Logger::instance().error(error.what());
        write_json(make_json(Response::error(error.code(), error.what())));
        return 1;
    } catch (const MathError& error) {
        Logger::instance().error(error.what());
        write_json(make_json(Response::error(error.code(), error.what())));
        return 2;
    } catch (const CalcError& error) {
        Logger::instance().error(error.what());
        write_json(make_json(Response::error(error.code(), error.what())));
        return 3;
    } catch (const std::exception& error) {
        Logger::instance().error(error.what());
        write_json(make_json(Response::error("internal", error.what())));
        return 3;
    }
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
