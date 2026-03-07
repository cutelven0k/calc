#include <calc/calculator.h>

#include <calc/errors.h>

#include <mathlib.h>

namespace calc {

CalcValue Calculator::compute(const Request& request) const
{
    switch (request.op) {
    case Operation::fact: {
        return compute_fact(static_cast<std::uint64_t>(request.a));
    }
    case Operation::add:
    case Operation::sub:
    case Operation::mul:
    case Operation::div:
    case Operation::pow: {
        return compute_binary(request.op, request.a, request.b.value());
    }
    default: {
        throw MathError(MathErrorCode::op, "Unknown operation");
    }
    }
}

std::int64_t Calculator::compute_binary(Operation op, std::int64_t a, std::int64_t b) const
{
    mathlib::ml_result result {};
    switch (op) {
    case Operation::add: {
        result = mathlib::ml_add(a, b);
        break;
    }
    case Operation::sub: {
        result = mathlib::ml_sub(a, b);
        break;
    }
    case Operation::mul: {
        result = mathlib::ml_mul(a, b);
        break;
    }
    case Operation::div: {
        result = mathlib::ml_div(a, b);
        break;
    }
    case Operation::pow: {
        result = mathlib::ml_pow(a, static_cast<std::uint64_t>(b));
        break;
    }
    default: {
        throw MathError(MathErrorCode::op, "Unknown operation");
    }
    }

    if (result.error == mathlib::ml_error::div0) {
        throw MathError(MathErrorCode::div0, "Division by zero");
    }
    if (result.error == mathlib::ml_error::overflow) {
        throw MathError(MathErrorCode::overflow, "Overflow during operation");
    }
    if (result.error != mathlib::ml_error::ok) {
        throw MathError(MathErrorCode::math, "Unknown math error");
    }
    return result.value.i64;
}

std::uint64_t Calculator::compute_fact(std::uint64_t a) const
{
    const mathlib::ml_result result = mathlib::ml_fact(a);
    if (result.error == mathlib::ml_error::overflow) {
        throw MathError(MathErrorCode::overflow, "Overflow during factorial");
    }
    if (result.error != mathlib::ml_error::ok) {
        throw MathError(MathErrorCode::math, "Unknown math error");
    }
    return result.value.u64;
}

} // namespace calc
