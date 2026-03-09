#include <helpers.h>

#include <cstdint>
#include <limits>
#include <string>

namespace {

void check_binary_op(const std::string& op, const BinaryCase& c)
{
    expect_ok_i64(run_with_json(make_json(op, c.a, c.b)), c.expected);
}

void check_unary_op(const std::string& op, const UnaryCase& c)
{
    expect_ok_u64(run_with_json(make_json(op, c.a)), c.expected);
}

} // namespace

class AddCases : public ::testing::TestWithParam<BinaryCase> { };

TEST_P(AddCases, ReturnsExpectedResult)
{
    check_binary_op("add", GetParam());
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
    check_binary_op("sub", GetParam());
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
    check_binary_op("mul", GetParam());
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
    check_binary_op("div", GetParam());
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
    check_binary_op("pow", GetParam());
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
    check_unary_op("fact", GetParam());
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
