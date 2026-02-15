#include <gtest/gtest.h>

#include <calc/app.h>

#include <nlohmann/json.hpp>

#include <cstdint>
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

RunResult run_with_json(const std::string& json_text)
{
    ArgvBuilder argv({ "calc", "--json", json_text });
    OstreamCapture capture(std::cout);
    static calc::Cache cache;
    calc::App app(cache);

    const int exit_code = app.run(argv.argc(), argv.data());
    return RunResult { exit_code, capture.str() };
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
