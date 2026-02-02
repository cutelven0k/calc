#include <gtest/gtest.h>

#include <calc/calculator.h>
#include <calc/command_line.h>
#include <calc/errors.h>
#include <calc/json_parser.h>
#include <calc/request.h>

#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

struct Argv {
    std::vector<std::string> storage;
    std::vector<char*> argv;

    explicit Argv(std::initializer_list<std::string> args)
        : storage(args)
    {
        argv.reserve(storage.size());
        for (auto& item : storage) {
            argv.push_back(const_cast<char*>(item.c_str()));
        }
    }

    int argc() const
    {
        return static_cast<int>(argv.size());
    }

    char** data()
    {
        return argv.data();
    }
};

void expect_input_error(const std::function<void()>& action, const std::string& code)
{
    try {
        action();
        FAIL() << "Expected InputError";
    } catch (const calc::InputError& error) {
        EXPECT_EQ(error.code(), code);
    }
}

void expect_math_error(const std::function<void()>& action, const std::string& code)
{
    try {
        action();
        FAIL() << "Expected MathError";
    } catch (const calc::MathError& error) {
        EXPECT_EQ(error.code(), code);
    }
}

calc::Request make_request(calc::Operation op, std::int64_t a, std::optional<std::int64_t> b = std::nullopt)
{
    calc::Request req {};
    req.op = op;
    req.a = a;
    req.b = b;
    return req;
}

} // namespace

TEST(CommandLineParserTests, ParsesJsonOption)
{
    calc::CommandLineParser parser;
    const std::string json = R"({"op":"add","a":2,"b":3})";
    Argv argv({ "calc", "--json", json });

    const auto options = parser.parse(argv.argc(), argv.data());
    EXPECT_EQ(options.json_text, json);
}

TEST(CommandLineParserTests, ParsesJsonEqualsOption)
{
    calc::CommandLineParser parser;
    const std::string json = R"({"op":"fact","a":5})";
    Argv argv({ "calc", std::string("--json=") + json });

    const auto options = parser.parse(argv.argc(), argv.data());
    EXPECT_EQ(options.json_text, json);
}

TEST(CommandLineParserTests, ParsesPositionalJson)
{
    calc::CommandLineParser parser;
    const std::string json = R"({"op":"sub","a":9,"b":4})";
    Argv argv({ "calc", json });

    const auto options = parser.parse(argv.argc(), argv.data());
    EXPECT_EQ(options.json_text, json);
}

TEST(CommandLineParserTests, MissingJsonValue)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--json" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, UnknownArgument)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--unknown" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, DuplicateJsonOption)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--json", "{}", "--json", "{}" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, EmptyJsonOption)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--json=" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, ExtraArgument)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--json", "{}", "extra" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, NoArguments)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(JsonRequestParserTests, ParsesBinaryOperation)
{
    calc::JsonRequestParser parser;
    const auto request = parser.parse_json(R"({"op":"add","a":2,"b":3})");
    EXPECT_EQ(request.op, calc::Operation::add);
    EXPECT_EQ(request.a, 2);
    ASSERT_TRUE(request.b.has_value());
    EXPECT_EQ(request.b.value(), 3);
}

TEST(JsonRequestParserTests, ParsesUnaryOperation)
{
    calc::JsonRequestParser parser;
    const auto request = parser.parse_json(R"({"op":"fact","a":5})");
    EXPECT_EQ(request.op, calc::Operation::fact);
    EXPECT_EQ(request.a, 5);
    EXPECT_FALSE(request.b.has_value());
}

TEST(JsonRequestParserTests, MissingBinaryOperand)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"add","a":2})"); }, "json");
}

TEST(JsonRequestParserTests, UnexpectedUnaryOperand)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"fact","a":5,"b":2})"); }, "json");
}

TEST(JsonRequestParserTests, UnknownOperation)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"noop","a":1})"); }, "json");
}

TEST(JsonRequestParserTests, InvalidJson)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"add","a":2)"); }, "json");
}

TEST(JsonRequestParserTests, MissingOpField)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"a":2,"b":3})"); }, "json");
}

TEST(JsonRequestParserTests, NonStringOp)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":1,"a":2,"b":3})"); }, "json");
}

TEST(JsonRequestParserTests, NonIntegerA)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"add","a":2.5,"b":3})"); }, "json");
}

TEST(JsonRequestParserTests, NonIntegerB)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"add","a":2,"b":3.5})"); }, "json");
}

TEST(JsonRequestParserTests, NonObjectRoot)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"([1,2,3])"); }, "json");
}

TEST(JsonRequestParserTests, DomainErrorPow)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"pow","a":2,"b":-1})"); }, "domain");
}

TEST(JsonRequestParserTests, DomainErrorFact)
{
    calc::JsonRequestParser parser;
    expect_input_error([&]() { parser.parse_json(R"({"op":"fact","a":-1})"); }, "domain");
}

TEST(CalculatorTests, AddsNumbers)
{
    calc::Calculator calculator;
    const auto value = calculator.compute(make_request(calc::Operation::add, 2, 3));

    EXPECT_TRUE(std::holds_alternative<std::int64_t>(value));
    EXPECT_EQ(std::get<std::int64_t>(value), 5);
}

TEST(CalculatorTests, SubtractsNumbers)
{
    calc::Calculator calculator;
    const auto value = calculator.compute(make_request(calc::Operation::sub, 10, 4));

    EXPECT_TRUE(std::holds_alternative<std::int64_t>(value));
    EXPECT_EQ(std::get<std::int64_t>(value), 6);
}

TEST(CalculatorTests, MultipliesNumbers)
{
    calc::Calculator calculator;
    const auto value = calculator.compute(make_request(calc::Operation::mul, 6, -7));

    EXPECT_TRUE(std::holds_alternative<std::int64_t>(value));
    EXPECT_EQ(std::get<std::int64_t>(value), -42);
}

TEST(CalculatorTests, DividesNumbers)
{
    calc::Calculator calculator;
    const auto value = calculator.compute(make_request(calc::Operation::div, 20, 4));

    EXPECT_TRUE(std::holds_alternative<std::int64_t>(value));
    EXPECT_EQ(std::get<std::int64_t>(value), 5);
}

TEST(CalculatorTests, PowerWorks)
{
    calc::Calculator calculator;
    const auto value = calculator.compute(make_request(calc::Operation::pow, 2, 5));

    EXPECT_TRUE(std::holds_alternative<std::int64_t>(value));
    EXPECT_EQ(std::get<std::int64_t>(value), 32);
}

TEST(CalculatorTests, FactorialIsUnsigned)
{
    calc::Calculator calculator;
    const auto value = calculator.compute(make_request(calc::Operation::fact, 5));

    EXPECT_TRUE(std::holds_alternative<std::uint64_t>(value));
    EXPECT_EQ(std::get<std::uint64_t>(value), 120ULL);
}

TEST(CalculatorTests, FactorialZero)
{
    calc::Calculator calculator;
    const auto value = calculator.compute(make_request(calc::Operation::fact, 0));

    EXPECT_TRUE(std::holds_alternative<std::uint64_t>(value));
    EXPECT_EQ(std::get<std::uint64_t>(value), 1ULL);
}

TEST(CalculatorTests, DivisionByZero)
{
    calc::Calculator calculator;
    expect_math_error([&]() { calculator.compute(make_request(calc::Operation::div, 7, 0)); }, "div0");
}

TEST(CalculatorTests, AdditionOverflow)
{
    calc::Calculator calculator;
    const auto max_value = std::numeric_limits<std::int64_t>::max();
    expect_math_error([&]() { calculator.compute(make_request(calc::Operation::add, max_value, 1)); }, "overflow");
}

TEST(CalculatorTests, DivisionOverflow)
{
    calc::Calculator calculator;
    const auto min_value = std::numeric_limits<std::int64_t>::min();
    expect_math_error([&]() { calculator.compute(make_request(calc::Operation::div, min_value, -1)); }, "overflow");
}

TEST(CalculatorTests, PowerOverflow)
{
    calc::Calculator calculator;
    expect_math_error([&]() { calculator.compute(make_request(calc::Operation::pow, 2, 63)); }, "overflow");
}

TEST(CalculatorTests, FactorialOverflow)
{
    calc::Calculator calculator;
    expect_math_error([&]() { calculator.compute(make_request(calc::Operation::fact, 21)); }, "overflow");
}
