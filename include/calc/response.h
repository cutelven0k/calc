#pragma once
#ifndef CALC_RESPONSE_H
#define CALC_RESPONSE_H

#include <calc/calculator.h>

#include <optional>
#include <string>

namespace calc {

class Response {
public:
    static Response success(const CalcValue& value);
    static Response error(std::string code, std::string message);

    bool ok() const;
    const std::optional<CalcValue>& value() const;
    const std::string& code() const;
    const std::string& message() const;

private:
    explicit Response(bool ok);

    bool ok_ = false;
    std::optional<CalcValue> value_;
    std::string code_;
    std::string message_;
};

} // namespace calc

#endif // CALC_RESPONSE_H
