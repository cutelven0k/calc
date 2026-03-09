#include <calc/app.h>

#include <calc/errors.h>
#include <calc/logger.h>
#include <calc/service_socket_server.h>
#include <calc/signal_watcher.h>

#include <atomic>
#include <cassert>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <pthread.h>
#include <thread>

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
        switch (options.mode) {
        case RunMode::cli:
            return run_cli(options);
        case RunMode::service:
            return run_service(options);
        default:
            throw InternalError(InternalErrorCode::internal, "unsupported run mode");
        }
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

int App::run_cli(const CommandLineOptions& cli_options)
{
    const Request request = json_parser_.parse_json(cli_options.json_text);
    write_json(make_json(Response::success(compute(request))));
    return 0;
}

int App::run_service(const CommandLineOptions& cli_options)
{
    assert(cli_options.mode == RunMode::service);
    assert(!cli_options.socket.empty());

    SignalWatcher signal_watcher;
    const ServiceSocketServer socket_server(cli_options.socket);
    socket_server.serve(signal_watcher.stop_requested(), [this](std::string_view request_json) {
        return make_json(process_json_request(std::string(request_json))).dump();
    });
    return 0;
}

CalcValue App::compute(const Request& request)
{
    {
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        if (const auto cached = cache_.find(request); cached.has_value()) {
            return cached.value();
        }
    }

    const CalcValue result = calculator_.compute(request);
#if defined(CALC_HAS_POSTGRES)
    if (store_.has_value()) {
        std::lock_guard<std::mutex> store_lock(store_mutex_);
        store_->store(request, result);
    }
#endif

    {
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        if (const auto cached = cache_.find(request); cached.has_value()) {
            return cached.value();
        }
        cache_.insert(request, result);
    }

    return result;
}

Response App::process_json_request(const std::string& request_json)
{
    try {
        const Request request = json_parser_.parse_json(request_json);
        return Response::success(compute(request));
    } catch (const AppError& error) {
        Logger::instance().error(error.what());
        return Response::error(std::string(error.code_text()), error.what());
    } catch (const std::exception& error) {
        Logger::instance().error(error.what());
        const InternalError internal(InternalErrorCode::internal, std::string(error.what()));
        return Response::error(std::string(internal.code_text()), internal.what());
    } catch (...) {
        constexpr const char* unknown_message = "unknown exception";
        Logger::instance().error(unknown_message);
        const InternalError internal(InternalErrorCode::internal, unknown_message);
        return Response::error(std::string(internal.code_text()), internal.what());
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
