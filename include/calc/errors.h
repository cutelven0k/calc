#pragma once
#ifndef CALC_ERRORS_H
#define CALC_ERRORS_H

#include <stdexcept>
#include <string>
#include <string_view>

namespace calc {

enum class InputErrorCode {
    usage,
    json,
    domain,
};

enum class MathErrorCode {
    op,
    div0,
    overflow,
    math,
};

enum class DbErrorCode {
    generic,
    disabled,
    connection,
    query,
    schema,
    result,
    decode,
};

enum class InternalErrorCode {
    internal,
};

class AppError : public std::runtime_error {
public:
    explicit AppError(std::string message);
    ~AppError() override = default;
    virtual std::string_view code_text() const noexcept = 0;
    virtual int exit_status() const noexcept = 0;
};

class InputError : public AppError {
public:
    InputError(InputErrorCode code, std::string message);
    InputErrorCode code() const noexcept;
    std::string_view code_text() const noexcept override;
    int exit_status() const noexcept override;

private:
    InputErrorCode code_ = InputErrorCode::usage;
};

class MathError : public AppError {
public:
    MathError(MathErrorCode code, std::string message);
    MathErrorCode code() const noexcept;
    std::string_view code_text() const noexcept override;
    int exit_status() const noexcept override;

private:
    MathErrorCode code_ = MathErrorCode::math;
};

class DbError : public AppError {
public:
    DbError(DbErrorCode code, std::string message);
    DbErrorCode code() const noexcept;
    std::string_view code_text() const noexcept override;
    int exit_status() const noexcept override;

private:
    DbErrorCode code_ = DbErrorCode::generic;
};

class InternalError : public AppError {
public:
    InternalError(InternalErrorCode code, std::string message);
    InternalErrorCode code() const noexcept;
    std::string_view code_text() const noexcept override;
    int exit_status() const noexcept override;

private:
    InternalErrorCode code_ = InternalErrorCode::internal;
};

} // namespace calc

#endif // CALC_ERRORS_H
