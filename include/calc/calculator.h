#pragma once
#ifndef CALC_CALCULATOR_H
#define CALC_CALCULATOR_H

#include <calc/request.h>

#include <cstdint>
#include <variant>

namespace calc {

using CalcValue = std::variant<std::int64_t, std::uint64_t>;

class Calculator {
public:
    CalcValue compute(const Request& request) const;

private:
    std::int64_t compute_binary(Operation op, std::int64_t a, std::int64_t b) const;
    std::uint64_t compute_fact(std::uint64_t a) const;
};

} // namespace calc

#endif // CALC_CALCULATOR_H
