#pragma once
#ifndef CALC_PG_STORE_H
#define CALC_PG_STORE_H

#include <calc/cache.h>
#include <calc/pg.h>
#include <calc/request.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace calc {

class PgStore final {
public:
    explicit PgStore(std::string conninfo);

    void warm_up(Cache& cache);
    void store(const Request& request, const CalcValue& value);

private:
    void ensure_schema();
    CacheKey make_key(const Request& request) const;

    std::string value_to_string(const CalcValue& value) const;
    CalcValue parse_value(Operation op, const std::string& text) const;
    Operation parse_op(const std::string& text) const;
    template <typename T>
    T parse_integer(const std::string& text,
        std::string_view invalid_message,
        std::string_view range_message) const;
    std::int64_t parse_i64(const std::string& text) const;
    std::uint64_t parse_u64(const std::string& text) const;
    bool parse_bool(const std::string& text) const;
    std::string require_field(const PgResult& result, int row, int col, std::string_view name) const;

    const std::unordered_map<std::string, Operation> op_map_ {
        { "add", Operation::add },
        { "sub", Operation::sub },
        { "mul", Operation::mul },
        { "div", Operation::div },
        { "pow", Operation::pow },
        { "fact", Operation::fact },
    };
    const std::unordered_map<std::string, bool> bool_map_ {
        { "t", true },
        { "true", true },
        { "1", true },
        { "f", false },
        { "false", false },
        { "0", false },
    };

    PgConnection connection_;
};

} // namespace calc

#endif // CALC_PG_STORE_H
