#include <gtest/gtest.h>

#include <calc/app.h>
#include <calc/errors.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

struct RunResult {
    int exit_code {};
    std::string stdout_text;
};

class ArgvBuilder {
public:
    explicit ArgvBuilder(std::vector<std::string> args)
        : storage_(std::move(args))
    {
        argv_.reserve(storage_.size());
        for (auto& item : storage_) {
            argv_.push_back(item.data());
        }
    }

    int argc() const
    {
        return static_cast<int>(argv_.size());
    }

    char** data()
    {
        return argv_.data();
    }

private:
    std::vector<std::string> storage_;
    std::vector<char*> argv_;
};

class OstreamCapture {
public:
    explicit OstreamCapture(std::ostream& stream)
        : stream_(stream)
        , original_(stream.rdbuf(buffer_.rdbuf()))
    {
    }

    ~OstreamCapture()
    {
        stream_.rdbuf(original_);
    }

    std::string str() const
    {
        return buffer_.str();
    }

private:
    std::ostream& stream_;
    std::ostringstream buffer_;
    std::streambuf* original_;
};

class ScopedEnvVar {
public:
    ScopedEnvVar(std::string name, std::optional<std::string> value)
        : name_(std::move(name))
    {
        if (const char* current = std::getenv(name_.c_str()); current != nullptr) {
            previous_ = std::string(current);
        }

        if (value.has_value()) {
            ::setenv(name_.c_str(), value->c_str(), 1);
        } else {
            ::unsetenv(name_.c_str());
        }
    }

    ~ScopedEnvVar()
    {
        if (previous_.has_value()) {
            ::setenv(name_.c_str(), previous_->c_str(), 1);
        } else {
            ::unsetenv(name_.c_str());
        }
    }

private:
    std::string name_;
    std::optional<std::string> previous_;
};

std::string make_json(const std::string& op, std::int64_t a, std::optional<std::int64_t> b = std::nullopt)
{
    nlohmann::json data;
    data["op"] = op;
    data["a"] = a;
    if (b.has_value()) {
        data["b"] = b.value();
    }
    return data.dump();
}

RunResult run_with_args(calc::App& app, std::vector<std::string> args)
{
    ArgvBuilder argv(std::move(args));
    OstreamCapture capture(std::cout);

    const int exit_code = app.run(argv.argc(), argv.data());
    return RunResult { exit_code, capture.str() };
}

RunResult run_with_json_on_app(calc::App& app, const std::string& json_text)
{
    return run_with_args(app, { "calc", "--json", json_text });
}

RunResult run_with_json(const std::string& json_text)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;
    return run_with_json_on_app(app, json_text);
}

nlohmann::json parse_output(const RunResult& result)
{
    EXPECT_FALSE(result.stdout_text.empty()) << "stdout is empty";
    nlohmann::json parsed = nlohmann::json::object();
    try {
        parsed = nlohmann::json::parse(result.stdout_text);
    } catch (const std::exception& error) {
        ADD_FAILURE() << "stdout is not valid JSON: " << error.what();
    }
    return parsed;
}

void expect_ok_i64(const RunResult& result, std::int64_t expected)
{
    EXPECT_EQ(result.exit_code, 0);
    const nlohmann::json output = parse_output(result);
    EXPECT_TRUE(output.at("ok").get<bool>());
    ASSERT_TRUE(output.contains("result"));
    const auto& value = output.at("result");
    ASSERT_TRUE(value.is_number_integer() || value.is_number_unsigned());
    if (value.is_number_unsigned()) {
        EXPECT_EQ(value.get<std::uint64_t>(), static_cast<std::uint64_t>(expected));
    } else {
        EXPECT_EQ(value.get<std::int64_t>(), expected);
    }
}

void expect_ok_u64(const RunResult& result, std::uint64_t expected)
{
    EXPECT_EQ(result.exit_code, 0);
    const nlohmann::json output = parse_output(result);
    EXPECT_TRUE(output.at("ok").get<bool>());
    ASSERT_TRUE(output.contains("result"));
    const auto& value = output.at("result");
    ASSERT_TRUE(value.is_number_integer() || value.is_number_unsigned());
    if (value.is_number_unsigned()) {
        EXPECT_EQ(value.get<std::uint64_t>(), expected);
    } else {
        EXPECT_EQ(static_cast<std::uint64_t>(value.get<std::int64_t>()), expected);
    }
}

void expect_error(const RunResult& result, int expected_exit_code, const std::string& expected_error)
{
    EXPECT_EQ(result.exit_code, expected_exit_code);
    const nlohmann::json output = parse_output(result);
    EXPECT_FALSE(output.at("ok").get<bool>());
    EXPECT_EQ(output.at("error").get<std::string>(), expected_error);
    ASSERT_TRUE(output.contains("message"));
    EXPECT_TRUE(output.at("message").is_string());
    EXPECT_FALSE(output.at("message").get<std::string>().empty());
}

struct BinaryCase {
    std::string name;
    std::int64_t a {};
    std::int64_t b {};
    std::int64_t expected {};
};

struct UnaryCase {
    std::string name;
    std::int64_t a {};
    std::uint64_t expected {};
};

std::string case_name(const ::testing::TestParamInfo<BinaryCase>& info)
{
    return info.param.name;
}

std::string unary_case_name(const ::testing::TestParamInfo<UnaryCase>& info)
{
    return info.param.name;
}

} // namespace

class AddCases : public ::testing::TestWithParam<BinaryCase> { };

TEST_P(AddCases, ReturnsExpectedResult)
{
    const auto& c = GetParam();
    expect_ok_i64(run_with_json(make_json("add", c.a, c.b)), c.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Add,
    AddCases,
    ::testing::Values(
        BinaryCase { "pos_pos", 2, 3, 5 },
        BinaryCase { "neg_pos", -2, 3, 1 },
        BinaryCase { "pos_neg", 7, -4, 3 },
        BinaryCase { "neg_neg", -5, -6, -11 },
        BinaryCase { "zero", 0, 0, 0 }),
    case_name);

class SubCases : public ::testing::TestWithParam<BinaryCase> { };

TEST_P(SubCases, ReturnsExpectedResult)
{
    const auto& c = GetParam();
    expect_ok_i64(run_with_json(make_json("sub", c.a, c.b)), c.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Sub,
    SubCases,
    ::testing::Values(
        BinaryCase { "pos_pos", 5, 3, 2 },
        BinaryCase { "pos_neg", 5, -3, 8 },
        BinaryCase { "neg_pos", -5, 3, -8 },
        BinaryCase { "neg_neg", -5, -3, -2 },
        BinaryCase { "zero", 0, 0, 0 }),
    case_name);

class MulCases : public ::testing::TestWithParam<BinaryCase> { };

TEST_P(MulCases, ReturnsExpectedResult)
{
    const auto& c = GetParam();
    expect_ok_i64(run_with_json(make_json("mul", c.a, c.b)), c.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Mul,
    MulCases,
    ::testing::Values(
        BinaryCase { "pos_pos", 2, 3, 6 },
        BinaryCase { "pos_neg", 2, -3, -6 },
        BinaryCase { "neg_neg", -2, -3, 6 },
        BinaryCase { "zero", 0, 7, 0 },
        BinaryCase { "one", 1, 123, 123 }),
    case_name);

class DivCases : public ::testing::TestWithParam<BinaryCase> { };

TEST_P(DivCases, ReturnsExpectedResult)
{
    const auto& c = GetParam();
    expect_ok_i64(run_with_json(make_json("div", c.a, c.b)), c.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Div,
    DivCases,
    ::testing::Values(
        BinaryCase { "pos_pos", 8, 2, 4 },
        BinaryCase { "pos_neg", 9, -3, -3 },
        BinaryCase { "neg_pos", -9, 3, -3 },
        BinaryCase { "neg_neg", -9, -3, 3 },
        BinaryCase { "zero", 0, 5, 0 }),
    case_name);

class PowCases : public ::testing::TestWithParam<BinaryCase> { };

TEST_P(PowCases, ReturnsExpectedResult)
{
    const auto& c = GetParam();
    expect_ok_i64(run_with_json(make_json("pow", c.a, c.b)), c.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Pow,
    PowCases,
    ::testing::Values(
        BinaryCase { "exp_zero", 5, 0, 1 },
        BinaryCase { "exp_one", 5, 1, 5 },
        BinaryCase { "pos_pow", 2, 5, 32 },
        BinaryCase { "neg_base_odd", -2, 3, -8 },
        BinaryCase { "neg_base_even", -2, 4, 16 }),
    case_name);

class FactCases : public ::testing::TestWithParam<UnaryCase> { };

TEST_P(FactCases, ReturnsExpectedResult)
{
    const auto& c = GetParam();
    expect_ok_u64(run_with_json(make_json("fact", c.a)), c.expected);
}

INSTANTIATE_TEST_SUITE_P(
    Fact,
    FactCases,
    ::testing::Values(
        UnaryCase { "fact_0", 0, 1 },
        UnaryCase { "fact_1", 1, 1 },
        UnaryCase { "fact_5", 5, 120 },
        UnaryCase { "fact_10", 10, 3628800 },
        UnaryCase { "fact_20", 20, 2432902008176640000ULL }),
    unary_case_name);

TEST(AppErrorTests, PowNegativeExponent)
{
    expect_error(run_with_json(R"({"op":"pow","a":2,"b":-1})"), 1, "domain");
}

TEST(AppErrorTests, FactNegativeA)
{
    expect_error(run_with_json(R"({"op":"fact","a":-1})"), 1, "domain");
}

TEST(AppErrorTests, DivisionByZero)
{
    expect_error(run_with_json(R"({"op":"div","a":7,"b":0})"), 2, "div0");
}

TEST(AppErrorTests, AdditionOverflow)
{
    const auto max_value = std::numeric_limits<std::int64_t>::max();
    expect_error(run_with_json(make_json("add", max_value, 1)), 2, "overflow");
}

TEST(AppErrorTests, PowerOverflow)
{
    expect_error(run_with_json(make_json("pow", 2, 63)), 2, "overflow");
}

TEST(AppErrorTests, FactorialOverflow)
{
    expect_error(run_with_json(make_json("fact", 21)), 2, "overflow");
}

TEST(AppLifecycleTests, RunIsRepeatSafeForSameInstance)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;

    const RunResult first = run_with_json_on_app(app, make_json("add", 2, 3));
    const RunResult second = run_with_json_on_app(app, make_json("add", 2, 3));

    expect_ok_i64(first, 5);
    expect_ok_i64(second, 5);
}

TEST(AppDbStartupTests, ConninfoWithoutPostgresBuildReturnsDbError)
{
#if defined(CALC_HAS_POSTGRES)
    GTEST_SKIP() << "Test is only meaningful when PostgreSQL support is disabled at build time.";
#else
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::string("postgresql://localhost/does_not_matter"));
    try {
        calc::App app;
        (void)app;
        FAIL() << "Expected DbError during App startup when PostgreSQL support is disabled.";
    } catch (const calc::DbError& error) {
        EXPECT_EQ(error.code(), calc::DbErrorCode::disabled);
        EXPECT_EQ(error.code_text(), "db_disabled");
        EXPECT_EQ(error.exit_status(), 4);
        EXPECT_FALSE(std::string(error.what()).empty());
    } catch (const std::exception& error) {
        FAIL() << "Expected DbError, got std::exception: " << error.what();
    } catch (...) {
        FAIL() << "Expected DbError, got unknown exception.";
    }
#endif
}

TEST(DbErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::generic, "x").code_text(), "db");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::disabled, "x").code_text(), "db_disabled");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::connection, "x").code_text(), "db_connection");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::query, "x").code_text(), "db_query");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::schema, "x").code_text(), "db_schema");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::result, "x").code_text(), "db_result");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::decode, "x").code_text(), "db_decode");
}

TEST(DbErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::generic, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::disabled, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::connection, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::query, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::schema, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::result, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::decode, "x").exit_status(), 4);
}

TEST(InputErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::usage, "x").code_text(), "usage");
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::json, "x").code_text(), "json");
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::domain, "x").code_text(), "domain");
}

TEST(InputErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::usage, "x").exit_status(), 1);
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::json, "x").exit_status(), 1);
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::domain, "x").exit_status(), 1);
}

TEST(MathErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::op, "x").code_text(), "op");
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::div0, "x").code_text(), "div0");
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::overflow, "x").code_text(), "overflow");
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::math, "x").code_text(), "math");
}

TEST(MathErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::op, "x").exit_status(), 2);
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::div0, "x").exit_status(), 2);
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::overflow, "x").exit_status(), 2);
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::math, "x").exit_status(), 2);
}

TEST(InternalErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::InternalError(calc::InternalErrorCode::internal, "x").code_text(), "internal");
}

TEST(InternalErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::InternalError(calc::InternalErrorCode::internal, "x").exit_status(), 3);
}
