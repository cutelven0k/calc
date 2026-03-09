#pragma once
#ifndef CALC_APP_H
#define CALC_APP_H

#include <calc/cache.h>
#include <calc/calculator.h>
#include <calc/command_line.h>
#include <calc/errors.h>
#include <calc/json_parser.h>
#if defined(CALC_HAS_POSTGRES)
#include <calc/pg_store.h>
#endif
#include <calc/response.h>

#include <nlohmann/json.hpp>

#include <mutex>
#include <optional>
#include <string>

namespace calc {

class App {
public:
    App();
    int run(int argc, char** argv);

private:
    int run_cli(const CommandLineOptions& cli_options);
    int run_service(const CommandLineOptions& cli_options);
    CalcValue compute(const Request& request);
    Response process_json_request(const std::string& request_json);
    nlohmann::json make_json(const Response& response) const;
    void write_json(const nlohmann::json& value) const;

    CommandLineParser parser_ {};
    JsonRequestParser json_parser_ {};
    Calculator calculator_ {};
    Cache cache_ {};
    std::mutex cache_mutex_ {};
    std::mutex store_mutex_ {};
#if defined(CALC_HAS_POSTGRES)
    std::optional<PgStore> store_;
#endif
};

} // namespace calc

#endif // CALC_APP_H
