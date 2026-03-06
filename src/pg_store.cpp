#include <calc/pg_store.h>

#include <charconv>
#include <string>
#include <utility>
#include <vector>

namespace calc {

PgStore::PgStore(std::string conninfo)
    : connection_(conninfo)
{
    ensure_schema();
}

void PgStore::warm_up(Cache& cache)
{
    const std::string query = "SELECT op, a, b, has_b, result "
                              "FROM calc_results";

    PgResult result = connection_.exec(query);
    if (result.column_count() != 5) {
        throw PgError(DbErrorCode::result, "unexpected column count in database result");
    }

    const int rows = result.row_count();
    for (int row = 0; row < rows; ++row) {
        const std::string op_text = require_field(result, row, 0, "op");
        const std::string a_text = require_field(result, row, 1, "a");
        const std::string b_text = require_field(result, row, 2, "b");
        const std::string has_b_text = require_field(result, row, 3, "has_b");
        const std::string result_text = require_field(result, row, 4, "result");

        const Operation op = parse_op(op_text);
        const std::int64_t a_value = parse_i64(a_text);
        const std::int64_t b_value = parse_i64(b_text);
        const bool has_b = parse_bool(has_b_text);

        if (op == Operation::fact && has_b) {
            throw PgError(DbErrorCode::decode, "unexpected operand in factorial result");
        }
        if (op != Operation::fact && !has_b) {
            throw PgError(DbErrorCode::decode, "missing operand for binary operation");
        }

        Request request;
        request.op = op;
        request.a = a_value;
        if (has_b) {
            request.b = b_value;
        }

        const CalcValue value = parse_value(op, result_text);
        cache.insert(request, value);
    }
}

void PgStore::store(const Request& request, const CalcValue& value)
{
    const CacheKey key = make_key(request);
    std::vector<std::optional<std::string>> params;
    params.reserve(5);

    params.emplace_back(request.op_name());
    params.emplace_back(std::to_string(key.a));
    params.emplace_back(std::to_string(key.b));
    params.emplace_back(key.has_b ? std::string("true") : std::string("false"));
    params.emplace_back(value_to_string(value));

    const std::string query = "INSERT INTO calc_results (op, a, b, has_b, result) "
                              "VALUES ($1, $2, $3, $4, $5) "
                              "ON CONFLICT (op, a, b, has_b) DO UPDATE "
                              "SET result = EXCLUDED.result";

    connection_.exec_params(query, params);
}

void PgStore::ensure_schema()
{
    const std::string query = "CREATE TABLE IF NOT EXISTS calc_results ("
                              "op TEXT NOT NULL, "
                              "a BIGINT NOT NULL, "
                              "b BIGINT NOT NULL, "
                              "has_b BOOLEAN NOT NULL, "
                              "result NUMERIC NOT NULL, "
                              "PRIMARY KEY (op, a, b, has_b)"
                              ")";
    try {
        connection_.exec(query);
    } catch (const PgError& error) {
        if (error.code() == DbErrorCode::query) {
            throw PgError(DbErrorCode::schema, std::string(error.what()));
        }
        throw;
    }
}

CacheKey PgStore::make_key(const Request& request) const
{
    return CacheKey::from_request(request);
}

std::string PgStore::value_to_string(const CalcValue& value) const
{
    return std::visit([](const auto& v) { return std::to_string(v); }, value);
}

CalcValue PgStore::parse_value(Operation op, const std::string& text) const
{
    if (op == Operation::fact) {
        return parse_u64(text);
    }
    return parse_i64(text);
}

Operation PgStore::parse_op(const std::string& text) const
{
    const auto it = op_map_.find(text);
    if (it != op_map_.end()) {
        return it->second;
    }
    throw PgError(DbErrorCode::decode, "unknown operation in database");
}

template <typename T>
T PgStore::parse_integer(const std::string& text,
    std::string_view invalid_message,
    std::string_view range_message) const
{
    if (text.empty()) {
        throw PgError(DbErrorCode::decode, std::string(invalid_message));
    }

    T value {};
    const std::from_chars_result parsed = std::from_chars(text.data(), text.data() + text.size(), value, 10);

    if (parsed.ec == std::errc::result_out_of_range) {
        throw PgError(DbErrorCode::decode, std::string(range_message));
    }
    if (parsed.ec != std::errc {} || parsed.ptr != text.data() + text.size()) {
        throw PgError(DbErrorCode::decode, std::string(invalid_message));
    }

    return value;
}

std::int64_t PgStore::parse_i64(const std::string& text) const
{
    return parse_integer<std::int64_t>(
        text,
        "invalid integer in database",
        "integer out of range in database");
}

std::uint64_t PgStore::parse_u64(const std::string& text) const
{
    return parse_integer<std::uint64_t>(
        text,
        "invalid unsigned integer in database",
        "unsigned integer out of range in database");
}

bool PgStore::parse_bool(const std::string& text) const
{
    const auto it = bool_map_.find(text);
    if (it != bool_map_.end()) {
        return it->second;
    }
    throw PgError(DbErrorCode::decode, "invalid boolean in database");
}

std::string PgStore::require_field(const PgResult& result, int row, int col, std::string_view name) const
{
    if (result.is_null(row, col)) {
        throw PgError(DbErrorCode::result, std::string("null value in database column ") + std::string(name));
    }

    return result.value(row, col);
}

} // namespace calc
