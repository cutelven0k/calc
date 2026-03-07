#include <calc/app.h>

#include <calc/errors.h>
#include <calc/logger.h>

#include <cstdlib>
#include <iostream>

namespace calc {

App::App()
{
    const char* conninfo_env = std::getenv("CALC_PG_CONNINFO");
    if (conninfo_env == nullptr || conninfo_env[0] == '\0') {
        return;
    }

#if defined(CALC_HAS_POSTGRES)
    try {
        store_.emplace(conninfo_env);
        store_->warm_up(cache_);
    } catch (const DbError&) {
        throw;
    } catch (const std::exception& error) {
        throw DbError(DbErrorCode::generic, std::string(error.what()));
    } catch (...) {
        throw DbError(DbErrorCode::generic, "unknown database error");
    }
#else
    throw DbError(DbErrorCode::disabled, "PostgreSQL support is not enabled in this build");
#endif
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
#if defined(CALC_HAS_POSTGRES)
        if (store_.has_value()) {
            store_->store(request, result);
        }
#endif
        cache_.insert(request, result);

        write_json(make_json(Response::success(result)));
        return 0;
    } catch (const AppError& error) {
        Logger::instance().error(error.what());
        write_json(make_json(Response::error(std::string(error.code_text()), error.what())));
        return error.exit_status();
    } catch (const std::exception& error) {
        const InternalError internal(InternalErrorCode::internal, std::string(error.what()));
        Logger::instance().error(error.what());
        write_json(make_json(Response::error(std::string(internal.code_text()), error.what())));
        return internal.exit_status();
    } catch (...) {
        constexpr const char* unknown_message = "unknown exception";
        const InternalError internal(InternalErrorCode::internal, unknown_message);
        Logger::instance().error(unknown_message);
        write_json(make_json(Response::error(std::string(internal.code_text()), unknown_message)));
        return internal.exit_status();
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
