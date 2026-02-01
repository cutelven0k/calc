#include <gtest/gtest.h>

#include <calc/calculator.h>
#include <calc/command_line.h>
#include <calc/errors.h>
#include <calc/json_parser.h>
#include <calc/request.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <system_error>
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

std::filesystem::path write_temp_json(const std::string& content)
{
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    const auto seed = static_cast<unsigned long>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    std::mt19937 rng(seed);
    std::uniform_int_distribution<unsigned long long> dist(0, 0xFFFFFFFFFFFFULL);

    std::filesystem::path file;
    for (int attempt = 0; attempt < 10; ++attempt) {
        std::ostringstream name;
        name << "calc_test_input-" << std::hex << dist(rng) << ".json";
        file = dir / name.str();
        if (!std::filesystem::exists(file)) {
            break;
        }
    }
    if (file.empty() || std::filesystem::exists(file)) {
        file = dir / "calc_test_input.json";
    }

    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << content;
    return file;
}

std::filesystem::path make_missing_path()
{
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    const auto seed = static_cast<unsigned long>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    std::mt19937 rng(seed);
    std::uniform_int_distribution<unsigned long long> dist(0, 0xFFFFFFFFFFFFULL);

    for (int attempt = 0; attempt < 20; ++attempt) {
        std::ostringstream name;
        name << "calc_missing-" << std::hex << dist(rng) << ".json";
        const std::filesystem::path candidate = dir / name.str();
        if (!std::filesystem::exists(candidate)) {
            return candidate;
        }
    }

    std::filesystem::path fallback = dir / "calc_missing.json";
    std::error_code ec;
    std::filesystem::remove(fallback, ec);
    return fallback;
}

class TempJsonFile {
public:
    explicit TempJsonFile(const std::string& content)
        : path_(write_temp_json(content))
    {
    }

    ~TempJsonFile()
    {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    const std::filesystem::path& path() const
    {
        return path_;
    }

private:
    std::filesystem::path path_;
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

TEST(CommandLineParserTests, ParsesFileOption)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--file", "input.json" });

    const auto options = parser.parse(argv.argc(), argv.data());
    EXPECT_EQ(options.file_path, "input.json");
}

TEST(CommandLineParserTests, ParsesFileEqualsOption)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--file=input.json" });

    const auto options = parser.parse(argv.argc(), argv.data());
    EXPECT_EQ(options.file_path, "input.json");
}

TEST(CommandLineParserTests, MissingFileValue)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--file" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, UnknownArgument)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--unknown" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, DuplicateFileOption)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--file", "a.json", "--file", "b.json" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, MissingFileOption)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--file=" });

    expect_input_error([&]() { parser.parse(argv.argc(), argv.data()); }, "usage");
}

TEST(CommandLineParserTests, ExtraArgument)
{
    calc::CommandLineParser parser;
    Argv argv({ "calc", "--file", "a.json", "extra" });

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
    TempJsonFile file(R"({"op":"add","a":2,"b":3})");

    const auto request = parser.parse_file(file.path());
    EXPECT_EQ(request.op, calc::Operation::add);
    EXPECT_EQ(request.a, 2);
    ASSERT_TRUE(request.b.has_value());
    EXPECT_EQ(request.b.value(), 3);
}

TEST(JsonRequestParserTests, ParsesUnaryOperation)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"fact","a":5})");

    const auto request = parser.parse_file(file.path());
    EXPECT_EQ(request.op, calc::Operation::fact);
    EXPECT_EQ(request.a, 5);
    EXPECT_FALSE(request.b.has_value());
}

TEST(JsonRequestParserTests, MissingBinaryOperand)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"add","a":2})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, UnexpectedUnaryOperand)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"fact","a":5,"b":2})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, UnknownOperation)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"noop","a":1})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, InvalidJson)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"add","a":2)");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, MissingOpField)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"a":2,"b":3})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, NonStringOp)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":1,"a":2,"b":3})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, NonIntegerA)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"add","a":2.5,"b":3})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, NonIntegerB)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"add","a":2,"b":3.5})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, NonObjectRoot)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"([1,2,3])");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "json");
}

TEST(JsonRequestParserTests, DomainErrorPow)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"pow","a":2,"b":-1})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "domain");
}

TEST(JsonRequestParserTests, DomainErrorFact)
{
    calc::JsonRequestParser parser;
    TempJsonFile file(R"({"op":"fact","a":-1})");

    expect_input_error([&]() { parser.parse_file(file.path()); }, "domain");
}

TEST(JsonRequestParserTests, MissingFile)
{
    calc::JsonRequestParser parser;
    const auto missing = make_missing_path();

    expect_input_error([&]() { parser.parse_file(missing); }, "file");
}

TEST(JsonRequestParserTests, DirectoryPath)
{
    calc::JsonRequestParser parser;
    const auto dir = std::filesystem::temp_directory_path();

    expect_input_error([&]() { parser.parse_file(dir); }, "file");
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
