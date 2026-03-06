#include <calc/pg.h>

#include <limits>
#include <utility>

namespace calc {

PgError::PgError(DbErrorCode code, std::string message)
    : DbError(code, std::move(message))
{
}

void PgResult::Deleter::operator()(PGresult* result) const noexcept
{
    if (result != nullptr) {
        PQclear(result);
    }
}

PgResult::PgResult(PGresult* result) noexcept
    : result_(result)
{
}

ExecStatusType PgResult::status() const noexcept
{
    if (result_ == nullptr) {
        return PGRES_FATAL_ERROR;
    }
    return PQresultStatus(result_.get());
}

std::string PgResult::error_message() const
{
    if (result_ == nullptr) {
        return "database result is not initialized";
    }

    const char* message = PQresultErrorMessage(result_.get());
    if (message == nullptr || message[0] == '\0') {
        return "database error";
    }
    return std::string(message);
}

int PgResult::row_count() const noexcept
{
    if (result_ == nullptr) {
        return 0;
    }
    return PQntuples(result_.get());
}

int PgResult::column_count() const noexcept
{
    if (result_ == nullptr) {
        return 0;
    }
    return PQnfields(result_.get());
}

bool PgResult::is_null(int row, int col) const
{
    if (result_ == nullptr) {
        throw PgError(DbErrorCode::result, "database result is not initialized");
    }
    if (row < 0 || col < 0 || row >= row_count() || col >= column_count()) {
        throw PgError(DbErrorCode::result, "database result index out of range");
    }

    return PQgetisnull(result_.get(), row, col) != 0;
}

std::string PgResult::value(int row, int col) const
{
    if (result_ == nullptr) {
        throw PgError(DbErrorCode::result, "database result is not initialized");
    }
    if (row < 0 || col < 0 || row >= row_count() || col >= column_count()) {
        throw PgError(DbErrorCode::result, "database result index out of range");
    }

    const char* value = PQgetvalue(result_.get(), row, col);
    if (value == nullptr) {
        throw PgError(DbErrorCode::result, "database value is not initialized");
    }

    return std::string(value);
}

void PgConnection::Deleter::operator()(PGconn* conn) const noexcept
{
    if (conn != nullptr) {
        PQfinish(conn);
    }
}

PgConnection::PgConnection(const std::string& conninfo)
{
    PGconn* raw = PQconnectdb(conninfo.c_str());
    if (raw == nullptr) {
        throw PgError(DbErrorCode::connection, "failed to allocate PostgreSQL connection");
    }

    conn_.reset(raw);

    if (PQstatus(conn_.get()) != CONNECTION_OK) {
        const std::string message = connection_error_message();
        conn_.reset();
        throw PgError(DbErrorCode::connection, message);
    }
}

PgResult PgConnection::exec(const std::string& query) const
{
    ensure_connected();

    PgResult result = wrap_result(PQexec(conn_.get(), query.c_str()));
    throw_on_bad_result(result);
    return result;
}

PgResult PgConnection::exec_params(const std::string& query, const std::vector<std::optional<std::string>>& params) const
{
    ensure_connected();

    if (params.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw PgError(DbErrorCode::query, "too many PostgreSQL query parameters");
    }

    std::vector<const char*> values;
    values.reserve(params.size());
    for (const auto& param : params) {
        if (param.has_value()) {
            values.push_back(param->c_str());
        } else {
            values.push_back(nullptr);
        }
    }

    const int n_params = static_cast<int>(params.size());
    const char* const* values_ptr = values.empty() ? nullptr : values.data();
    PgResult result = wrap_result(
        PQexecParams(conn_.get(), query.c_str(), n_params, nullptr, values_ptr, nullptr, nullptr, 0));
    throw_on_bad_result(result);
    return result;
}

void PgConnection::reset() const
{
    if (conn_ == nullptr) {
        throw PgError(DbErrorCode::connection, "PostgreSQL connection is not initialized");
    }

    PQreset(conn_.get());
    ensure_connected();
}

void PgConnection::ensure_connected() const
{
    if (conn_ == nullptr) {
        throw PgError(DbErrorCode::connection, "PostgreSQL connection is not initialized");
    }

    if (PQstatus(conn_.get()) != CONNECTION_OK) {
        throw PgError(DbErrorCode::connection, connection_error_message());
    }
}

void PgConnection::throw_on_bad_result(const PgResult& result) const
{
    if (!is_success_status(result.status())) {
        throw PgError(DbErrorCode::query, result.error_message());
    }
}

PgResult PgConnection::wrap_result(PGresult* result) const
{
    if (result == nullptr) {
        throw PgError(DbErrorCode::connection, connection_error_message());
    }
    return PgResult(result);
}

std::string PgConnection::connection_error_message() const
{
    if (conn_ == nullptr) {
        return "database connection is not initialized";
    }

    const char* message = PQerrorMessage(conn_.get());
    if (message == nullptr || message[0] == '\0') {
        return "database error";
    }
    return std::string(message);
}

bool PgConnection::is_success_status(ExecStatusType status) noexcept
{
    switch (status) {
    case PGRES_COMMAND_OK: {
        return true;
    }
    case PGRES_TUPLES_OK: {
        return true;
    }
    default: {
        return false;
    }
    }
}

} // namespace calc
