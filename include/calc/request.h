#pragma once
#ifndef CALC_REQUEST_H
#define CALC_REQUEST_H

#include <cstdint>
#include <optional>
#include <string>

namespace calc {

enum class Operation : std::uint8_t {
    add = 0,
    sub,
    mul,
    div,
    pow,
    fact
};

class Request {
public:
    Operation op = Operation::add;
    std::int64_t a = 0;
    std::optional<std::int64_t> b;

    bool needs_b() const noexcept
    {
        return op == Operation::add || op == Operation::sub || op == Operation::mul || op == Operation::div || op == Operation::pow;
    }

    std::string op_name() const
    {
        switch (op) {
        case Operation::add: {
            return "add";
        }
        case Operation::sub: {
            return "sub";
        }
        case Operation::mul: {
            return "mul";
        }
        case Operation::div: {
            return "div";
        }
        case Operation::pow: {
            return "pow";
        }
        case Operation::fact: {
            return "fact";
        }
        default: {
            return "unknown";
        }
        }
    }
};

} // namespace calc

#endif // CALC_REQUEST_H
