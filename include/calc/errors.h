#pragma once

#include <stdexcept>
#include <string>

namespace calc {

class CalcError : public std::runtime_error {
public:
    CalcError(std::string code, std::string message);
    const std::string& code() const noexcept;

private:
    std::string code_;
};

class InputError : public CalcError {
public:
    InputError(std::string code, std::string message);
};

class MathError : public CalcError {
public:
    MathError(std::string code, std::string message);
};

} // namespace calc
