#pragma once
#ifndef CALC_APP_H
#define CALC_APP_H

#include <calc/response.h>

#include <nlohmann/json.hpp>

namespace calc {

class App {
public:
    int run(int argc, char** argv);

private:
    int run_impl(int argc, char** argv);
    nlohmann::json make_json(const Response& response) const;
    void write_json(const nlohmann::json& value) const;
};

} // namespace calc

#endif // CALC_APP_H
