#pragma once
#ifndef CALC_APP_H
#define CALC_APP_H

#include <calc/cache.h>
#include <calc/calculator.h>
#include <calc/command_line.h>
#include <calc/json_parser.h>
#include <calc/response.h>

#include <nlohmann/json.hpp>

#include <functional>
#include <optional>

namespace calc {

class PgStore;

class App {
public:
    explicit App(Cache& cache);
    App(Cache& cache, PgStore& store);
    int run(int argc, char** argv);

private:
    nlohmann::json make_json(const Response& response) const;
    void write_json(const nlohmann::json& value) const;

    CommandLineParser parser_ {};
    JsonRequestParser json_parser_ {};
    Calculator calculator_ {};
    Cache& cache_;
    std::optional<std::reference_wrapper<PgStore>> store_;
};

} // namespace calc

#endif // CALC_APP_H
