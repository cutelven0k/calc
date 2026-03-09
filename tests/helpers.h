#pragma once

#include <gtest/gtest.h>

#include <calc/app.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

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

inline std::string case_name(const ::testing::TestParamInfo<BinaryCase>& info)
{
    return info.param.name;
}

inline std::string unary_case_name(const ::testing::TestParamInfo<UnaryCase>& info)
{
    return info.param.name;
}

inline std::string make_json(const std::string& op, std::int64_t a, std::optional<std::int64_t> b = std::nullopt)
{
    nlohmann::json data;
    data["op"] = op;
    data["a"] = a;
    if (b.has_value()) {
        data["b"] = b.value();
    }
    return data.dump();
}

inline std::string make_ndjson_batch(const std::string& request_json, std::size_t count)
{
    std::string payload;
    payload.reserve((request_json.size() + 1) * count);
    for (std::size_t index = 0; index < count; ++index) {
        payload.append(request_json);
        payload.push_back('\n');
    }
    return payload;
}

inline RunResult run_with_args(calc::App& app, std::vector<std::string> args)
{
    ArgvBuilder argv(std::move(args));
    OstreamCapture capture(std::cout);
    const int exit_code = app.run(argv.argc(), argv.data());
    return RunResult { exit_code, capture.str() };
}

inline RunResult run_with_json_on_app(calc::App& app, const std::string& json_text)
{
    return run_with_args(app, { "calc", "--json", json_text });
}

inline RunResult run_with_json(const std::string& json_text)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;
    return run_with_json_on_app(app, json_text);
}

inline nlohmann::json parse_output(const RunResult& result)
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

inline void expect_ok_i64(const RunResult& result, std::int64_t expected)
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

inline void expect_ok_u64(const RunResult& result, std::uint64_t expected)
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

inline void expect_error(const RunResult& result, int expected_exit_code, const std::string& expected_error)
{
    EXPECT_EQ(result.exit_code, expected_exit_code);
    const nlohmann::json output = parse_output(result);
    EXPECT_FALSE(output.at("ok").get<bool>());
    EXPECT_EQ(output.at("error").get<std::string>(), expected_error);
    ASSERT_TRUE(output.contains("message"));
    EXPECT_TRUE(output.at("message").is_string());
    EXPECT_FALSE(output.at("message").get<std::string>().empty());
}
