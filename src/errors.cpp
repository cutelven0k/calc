#include <calc/errors.h>

namespace calc {

CalcError::CalcError(std::string code, std::string message)
    : std::runtime_error(std::move(message))
    , code_(std::move(code))
{
}

const std::string& CalcError::code() const noexcept
{
    return code_;
}

InputError::InputError(std::string code, std::string message)
    : CalcError(std::move(code), std::move(message))
{
}

MathError::MathError(std::string code, std::string message)
    : CalcError(std::move(code), std::move(message))
{
}

} // namespace calc
