#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#include <sys/wait.h>

namespace {

struct RunResult {
    int exit_code = -1;
    std::string output;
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
    out.close();
    return file;
}

RunResult run_calc_file(const std::filesystem::path& file)
{
    std::ostringstream cmd;
    cmd << "\"" << CALC_BIN_PATH << "\" --file \"" << file.string() << "\"";

    FILE* pipe = popen(cmd.str().c_str(), "r");
    if (!pipe) {
        return { 127, "" };
    }

    std::string output;
    char buffer[4096];
    while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }

    const int status = pclose(pipe);
    int exit_code = -1;
    if (WIFEXITED(status)) {
        exit_code = WEXITSTATUS(status);
    }

    return { exit_code, output };
}

nlohmann::json run_calc_json(const std::string& content, int* exit_code)
{
    const std::filesystem::path file = write_temp_json(content);
    const RunResult result = run_calc_file(file);
    std::filesystem::remove(file);
    if (exit_code) {
        *exit_code = result.exit_code;
    }
    return nlohmann::json::parse(result.output);
}

} // namespace

TEST(CalcCliTests, AddsNumbers)
{
    int exit_code = -1;
    const auto response = run_calc_json(R"({"op":"add","a":2,"b":3})", &exit_code);

    EXPECT_EQ(exit_code, 0);
    EXPECT_TRUE(response.at("ok").get<bool>());
    EXPECT_EQ(response.at("result").get<int>(), 5);
}

TEST(CalcCliTests, FactorialIsUnsigned)
{
    int exit_code = -1;
    const auto response = run_calc_json(R"({"op":"fact","a":5})", &exit_code);

    EXPECT_EQ(exit_code, 0);
    EXPECT_TRUE(response.at("ok").get<bool>());
    EXPECT_EQ(response.at("result").get<unsigned long long>(), 120ULL);
}

TEST(CalcCliTests, MissingBinaryOperand)
{
    int exit_code = -1;
    const auto response = run_calc_json(R"({"op":"add","a":2})", &exit_code);

    EXPECT_EQ(exit_code, 1);
    EXPECT_FALSE(response.at("ok").get<bool>());
    EXPECT_EQ(response.at("error").get<std::string>(), "json");
}

TEST(CalcCliTests, DivisionByZero)
{
    int exit_code = -1;
    const auto response = run_calc_json(R"({"op":"div","a":7,"b":0})", &exit_code);

    EXPECT_EQ(exit_code, 2);
    EXPECT_FALSE(response.at("ok").get<bool>());
    EXPECT_EQ(response.at("error").get<std::string>(), "div0");
}

TEST(CalcCliTests, InvalidJson)
{
    int exit_code = -1;
    const auto response = run_calc_json(R"({"op":"add","a":2)", &exit_code);

    EXPECT_EQ(exit_code, 1);
    EXPECT_FALSE(response.at("ok").get<bool>());
    EXPECT_EQ(response.at("error").get<std::string>(), "json");
}
