#pragma once
#ifndef CALC_PG_H
#define CALC_PG_H

#include <calc/errors.h>

#include <libpq-fe.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace calc {

class PgError : public CalcError {
public:
    explicit PgError(std::string message);
    PgError(std::string code, std::string message);
};

class PgResult {
public:
    PgResult() noexcept = default;
    ~PgResult() = default;

    PgResult(PgResult&& other) noexcept = default;
    PgResult& operator=(PgResult&& other) noexcept = default;

    PgResult(const PgResult&) = delete;
    PgResult& operator=(const PgResult&) = delete;

    ExecStatusType status() const noexcept;
    std::string error_message() const;
    int row_count() const noexcept;
    int column_count() const noexcept;
    bool is_null(int row, int col) const;
    std::string value(int row, int col) const;

private:
    friend class PgConnection;

    struct Deleter {
        void operator()(PGresult* result) const noexcept;
    };

    explicit PgResult(PGresult* result) noexcept;

    std::unique_ptr<PGresult, Deleter> result_ {};
};

class PgConnection {
public:
    explicit PgConnection(const std::string& conninfo);
    ~PgConnection() = default;

    PgConnection(PgConnection&& other) noexcept = default;
    PgConnection& operator=(PgConnection&& other) noexcept = default;

    PgConnection(const PgConnection&) = delete;
    PgConnection& operator=(const PgConnection&) = delete;

    PgResult exec(const std::string& query) const;
    PgResult exec_params(const std::string& query,
        const std::vector<std::optional<std::string>>& params) const;
    void reset() const;

private:
    struct Deleter {
        void operator()(PGconn* conn) const noexcept;
    };

    void ensure_connected() const;
    void throw_on_bad_result(const PgResult& result) const;
    PgResult wrap_result(PGresult* result) const;
    std::string connection_error_message() const;
    static bool is_success_status(ExecStatusType status) noexcept;

    std::unique_ptr<PGconn, Deleter> conn_ {};
};

} // namespace calc

#endif // CALC_PG_H
