#include <calc/response.h>

namespace calc {

Response::Response(bool ok) noexcept
    : ok_(ok)
{
}

Response Response::success(const CalcValue& value)
{
    Response response(true);
    response.value_ = value;
    return response;
}

Response Response::error(std::string code, std::string message)
{
    Response response(false);
    response.code_ = std::move(code);
    response.message_ = std::move(message);
    return response;
}

bool Response::ok() const noexcept
{
    return ok_;
}

const std::optional<CalcValue>& Response::value() const noexcept
{
    return value_;
}

const std::string& Response::code() const noexcept
{
    return code_;
}

const std::string& Response::message() const noexcept
{
    return message_;
}

} // namespace calc
