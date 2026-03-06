#include <calc/errors.h>

namespace calc {

AppError::AppError(std::string message)
    : std::runtime_error(std::move(message))
{
}

InputError::InputError(InputErrorCode code, std::string message)
    : AppError(std::move(message))
    , code_(code)
{
}

InputErrorCode InputError::code() const noexcept
{
    return code_;
}

std::string_view InputError::code_text() const noexcept
{
    switch (code_) {
    case InputErrorCode::usage:
        return "usage";
    case InputErrorCode::json:
        return "json";
    case InputErrorCode::domain:
        return "domain";
    }
    return "usage";
}

int InputError::exit_status() const noexcept
{
    return 1;
}

MathError::MathError(MathErrorCode code, std::string message)
    : AppError(std::move(message))
    , code_(code)
{
}

MathErrorCode MathError::code() const noexcept
{
    return code_;
}

std::string_view MathError::code_text() const noexcept
{
    switch (code_) {
    case MathErrorCode::op:
        return "op";
    case MathErrorCode::div0:
        return "div0";
    case MathErrorCode::overflow:
        return "overflow";
    case MathErrorCode::math:
        return "math";
    }
    return "math";
}

int MathError::exit_status() const noexcept
{
    return 2;
}

DbError::DbError(DbErrorCode code, std::string message)
    : AppError(std::move(message))
    , code_(code)
{
}

DbErrorCode DbError::code() const noexcept
{
    return code_;
}

std::string_view DbError::code_text() const noexcept
{
    switch (code_) {
    case DbErrorCode::generic:
        return "db";
    case DbErrorCode::disabled:
        return "db_disabled";
    case DbErrorCode::connection:
        return "db_connection";
    case DbErrorCode::query:
        return "db_query";
    case DbErrorCode::schema:
        return "db_schema";
    case DbErrorCode::result:
        return "db_result";
    case DbErrorCode::decode:
        return "db_decode";
    }
    return "db";
}

int DbError::exit_status() const noexcept
{
    return 4;
}

InternalError::InternalError(InternalErrorCode code, std::string message)
    : AppError(std::move(message))
    , code_(code)
{
}

InternalErrorCode InternalError::code() const noexcept
{
    return code_;
}

std::string_view InternalError::code_text() const noexcept
{
    switch (code_) {
    case InternalErrorCode::internal:
        return "internal";
    }
    return "internal";
}

int InternalError::exit_status() const noexcept
{
    return 3;
}

} // namespace calc
