#include <gtest/gtest.h>

#include <calc/app.h>
#include <calc/errors.h>
#include <calc/scoped_fd.h>
#include <calc/service_limits.h>

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <csignal>
#include <cstring>
#include <cerrno>
#include <filesystem>
#include <cstdlib>
#include <future>
#include <limits>
#include <iostream>
#include <optional>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

using calc::ScopedFd;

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

void expect_service_result_i64(const nlohmann::json& response, std::int64_t expected)
{
    ASSERT_TRUE(response.at("ok").get<bool>());
    ASSERT_TRUE(response.contains("result"));
    const auto& value = response.at("result");
    ASSERT_TRUE(value.is_number_integer() || value.is_number_unsigned());
    if (value.is_number_unsigned()) {
        EXPECT_EQ(value.get<std::uint64_t>(), static_cast<std::uint64_t>(expected));
    } else {
        EXPECT_EQ(value.get<std::int64_t>(), expected);
    }
}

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

std::string make_ndjson_batch(const std::string& request_json, std::size_t count)
{
    std::string payload;
    payload.reserve((request_json.size() + 1) * count);
    for (std::size_t index = 0; index < count; ++index) {
        payload.append(request_json);
        payload.push_back('\n');
    }
    return payload;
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

bool service_runner_unsupported_under_tsan()
{
#if defined(CALC_TSAN_BUILD)
    return true;
#else
    return false;
#endif
}

std::string make_socket_errno_message(const std::string& context, int error)
{
    return context + ": " + std::strerror(error);
}

std::filesystem::path make_service_socket_path();
std::filesystem::path current_executable_path();

void spin_pause()
{
    (void)::poll(nullptr, 0, 1);
}

bool can_bind_unix_service_socket()
{
    ScopedFd probe_fd(::socket(AF_UNIX, SOCK_STREAM, 0));
    if (!probe_fd.valid()) {
        return false;
    }

    const std::filesystem::path socket_path = make_service_socket_path();
    const std::string socket_text = socket_path.string();

    sockaddr_un address {};
    if (socket_text.size() >= sizeof(address.sun_path)) {
        return false;
    }
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, socket_text.data(), socket_text.size());

    if (::bind(probe_fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        return false;
    }

    std::error_code remove_error;
    (void)std::filesystem::remove(socket_path, remove_error);
    return true;
}

std::filesystem::path make_service_socket_path()
{
    const auto seed = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / ("calc_service_" + std::to_string(::getpid()) + "_" + std::to_string(seed) + ".sock");
}

std::filesystem::path current_executable_path()
{
    std::array<char, 4096> executable_path_buffer {};
    const ssize_t path_length = ::readlink("/proc/self/exe", executable_path_buffer.data(), executable_path_buffer.size() - 1);
    if (path_length <= 0) {
        throw std::runtime_error(make_socket_errno_message("failed to resolve test binary path", errno));
    }
    executable_path_buffer[static_cast<std::size_t>(path_length)] = '\0';
    return std::filesystem::path(executable_path_buffer.data());
}

bool wait_for_child_exit(pid_t child_pid, std::chrono::milliseconds timeout, int& status)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        const pid_t wait_result = ::waitpid(child_pid, &status, WNOHANG);
        if (wait_result == child_pid) {
            return true;
        }
        if (wait_result == 0) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            spin_pause();
            continue;
        }
        if (wait_result < 0 && errno == EINTR) {
            continue;
        }
        if (wait_result < 0 && errno == ECHILD) {
            status = 0;
            return true;
        }
        return false;
    }
}

int decode_child_exit_status(int status)
{
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
}

bool wait_for_socket(const std::filesystem::path& socket_path, std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        std::error_code status_error;
        const std::filesystem::file_status status = std::filesystem::symlink_status(socket_path, status_error);
        if (!status_error && std::filesystem::is_socket(status)) {
            return true;
        }
        spin_pause();
    }
    return false;
}

ScopedFd connect_to_service_socket(const std::filesystem::path& socket_path)
{
    ScopedFd client_fd(::socket(AF_UNIX, SOCK_STREAM, 0));
    if (!client_fd.valid()) {
        throw std::runtime_error(make_socket_errno_message("failed to create client socket", errno));
    }

    const std::string socket_text = socket_path.string();
    sockaddr_un address {};
    if (socket_text.size() >= sizeof(address.sun_path)) {
        throw std::runtime_error("socket path is too long for test client");
    }
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, socket_text.data(), socket_text.size());

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (::connect(client_fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0) {
            return client_fd;
        }
        if (errno != ENOENT && errno != ECONNREFUSED) {
            throw std::runtime_error(make_socket_errno_message("failed to connect to service socket", errno));
        }
        spin_pause();
    }

    throw std::runtime_error("timed out while connecting to service socket");
}

void send_socket_payload(int fd, const std::string& payload)
{
    std::size_t written = 0;
    while (written < payload.size()) {
        const ssize_t write_result = ::send(fd, payload.data() + written, payload.size() - written, MSG_NOSIGNAL);
        if (write_result > 0) {
            written += static_cast<std::size_t>(write_result);
            continue;
        }
        if (write_result < 0 && errno == EINTR) {
            continue;
        }
        throw std::runtime_error(make_socket_errno_message("failed to write client payload", errno));
    }
}

bool try_pop_socket_line(std::string& pending, std::string& line)
{
    const std::size_t newline = pending.find('\n');
    if (newline == std::string::npos) {
        return false;
    }

    line = pending.substr(0, newline);
    pending.erase(0, newline + 1);
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return true;
}

std::string read_socket_line(int fd, std::string& pending, std::chrono::milliseconds timeout)
{
    std::array<char, 512> buffer {};
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (true) {
        std::string parsed_line;
        if (try_pop_socket_line(pending, parsed_line)) {
            return parsed_line;
        }

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            throw std::runtime_error("timed out while waiting for service response");
        }

        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        pollfd client_poll { fd, POLLIN, 0 };
        const int poll_result = ::poll(&client_poll, 1, static_cast<int>(remaining.count()));
        if (poll_result < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error(make_socket_errno_message("failed to poll client socket", errno));
        }
        if (poll_result == 0) {
            continue;
        }
        if ((client_poll.revents & (POLLERR | POLLNVAL)) != 0) {
            throw std::runtime_error("client socket reported poll error");
        }

        const ssize_t read_result = ::recv(fd, buffer.data(), buffer.size(), 0);
        if (read_result < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error(make_socket_errno_message("failed to read client response", errno));
        }
        if (read_result == 0) {
            throw std::runtime_error("service closed connection before response");
        }

        pending.append(buffer.data(), static_cast<std::size_t>(read_result));
    }
}

nlohmann::json parse_socket_json_line(const std::string& response_line)
{
    try {
        return nlohmann::json::parse(response_line);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("service returned invalid json: ") + error.what());
    }
}

class ServiceRunner {
public:
    ServiceRunner()
        : socket_path_(make_service_socket_path())
    {
        const std::filesystem::path calc_binary = current_executable_path().parent_path() / "calc";
        if (!std::filesystem::exists(calc_binary)) {
            throw std::runtime_error("calc executable is missing next to calc_tests binary");
        }

        const pid_t child_pid = ::fork();
        if (child_pid < 0) {
            throw std::runtime_error(make_socket_errno_message("failed to fork service process", errno));
        }

        if (child_pid == 0) {
            (void)::unsetenv("CALC_PG_CONNINFO");
            const std::string calc_binary_text = calc_binary.string();
            const std::string socket_path_text = socket_path_.string();
            ::execl(
                calc_binary_text.c_str(),
                calc_binary_text.c_str(),
                "--service",
                "--socket",
                socket_path_text.c_str(),
                static_cast<char*>(nullptr));
            _exit(127);
        }

        child_pid_ = child_pid;

        if (!wait_for_socket(socket_path_, std::chrono::seconds(2))) {
            stop();
            throw std::runtime_error("service socket did not appear in time");
        }
    }

    ~ServiceRunner()
    {
        (void)stop();
    }

    ServiceRunner(const ServiceRunner&) = delete;
    ServiceRunner& operator=(const ServiceRunner&) = delete;

    const std::filesystem::path& socket_path() const noexcept
    {
        return socket_path_;
    }

    int stop()
    {
        if (child_pid_ <= 0) {
            return exit_code_;
        }

        if (::kill(child_pid_, SIGTERM) != 0 && errno != ESRCH) {
            ADD_FAILURE() << make_socket_errno_message("failed to stop service with SIGTERM", errno);
        }

        int status = 0;
        if (!wait_for_child_exit(child_pid_, std::chrono::seconds(2), status)) {
            if (::kill(child_pid_, SIGKILL) != 0 && errno != ESRCH) {
                ADD_FAILURE() << make_socket_errno_message("failed to stop service with SIGKILL", errno);
            }
            if (!wait_for_child_exit(child_pid_, std::chrono::seconds(2), status)) {
                ADD_FAILURE() << "service process did not exit after SIGTERM/SIGKILL";
                child_pid_ = -1;
                exit_code_ = -1;
                return exit_code_;
            }
            ADD_FAILURE() << "service stop required SIGKILL escalation";
        }

        exit_code_ = decode_child_exit_status(status);

        child_pid_ = -1;
        return exit_code_;
    }

private:
    std::filesystem::path socket_path_;
    pid_t child_pid_ = -1;
    int exit_code_ = -1;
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

TEST(ServiceModeCliValidationTests, ServiceModeRejectsJsonArgument)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;
    const std::filesystem::path socket_path = make_service_socket_path();
    const RunResult result =
        run_with_args(app, { "calc", "--service", "--socket", socket_path.string(), "--json", R"({"op":"add","a":1,"b":2})" });

    expect_error(result, 1, "usage");
}

TEST(ServiceModeCliValidationTests, ServiceModeRejectsTooLongSocketPath)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;

    const std::string too_long_socket_path(256, 'x');
    const RunResult result = run_with_args(app, { "calc", "--service", "--socket", too_long_socket_path });

    expect_error(result, 3, "internal");
}

TEST(ServiceModeTests, HandlesNdjsonRequestsAndKeepsConnectionAliveAfterErrors)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;
    ScopedFd client = connect_to_service_socket(service.socket_path());
    std::string client_read_buffer;

    send_socket_payload(client.get(), R"({"op":"add","a":2,"b":3})" "\n");
    const nlohmann::json first = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(first.at("ok").get<bool>());
    ASSERT_TRUE(first.contains("result"));
    EXPECT_EQ(first.at("result").get<std::int64_t>(), 5);

    send_socket_payload(client.get(), R"({"op":"add","a":2)" "\n");
    const nlohmann::json second = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
    ASSERT_FALSE(second.at("ok").get<bool>());
    EXPECT_EQ(second.at("error").get<std::string>(), "json");
    ASSERT_TRUE(second.contains("message"));
    EXPECT_FALSE(second.at("message").get<std::string>().empty());

    send_socket_payload(client.get(), R"({"op":"fact","a":5})" "\n");
    const nlohmann::json third = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(third.at("ok").get<bool>());
    ASSERT_TRUE(third.contains("result"));
    if (third.at("result").is_number_unsigned()) {
        EXPECT_EQ(third.at("result").get<std::uint64_t>(), 120ULL);
    } else {
        EXPECT_EQ(third.at("result").get<std::int64_t>(), 120);
    }

    EXPECT_EQ(service.stop(), 0);
}

TEST(ServiceModeTests, AcceptsSequentialClientConnections)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;

    {
        ScopedFd first_client = connect_to_service_socket(service.socket_path());
        std::string first_client_read_buffer;
        send_socket_payload(first_client.get(), R"({"op":"sub","a":9,"b":4})" "\n");
        const nlohmann::json response =
            parse_socket_json_line(read_socket_line(first_client.get(), first_client_read_buffer, std::chrono::seconds(2)));
        ASSERT_TRUE(response.at("ok").get<bool>());
        EXPECT_EQ(response.at("result").get<std::int64_t>(), 5);
    }

    {
        ScopedFd second_client = connect_to_service_socket(service.socket_path());
        std::string second_client_read_buffer;
        send_socket_payload(second_client.get(), R"({"op":"mul","a":7,"b":6})" "\n");
        const nlohmann::json response =
            parse_socket_json_line(read_socket_line(second_client.get(), second_client_read_buffer, std::chrono::seconds(2)));
        ASSERT_TRUE(response.at("ok").get<bool>());
        EXPECT_EQ(response.at("result").get<std::int64_t>(), 42);
    }

    EXPECT_EQ(service.stop(), 0);
    std::error_code exists_error;
    EXPECT_FALSE(std::filesystem::exists(service.socket_path(), exists_error));
    EXPECT_FALSE(static_cast<bool>(exists_error));
}

TEST(ServiceModeTests, PreservesFifoResponseOrderPerClientConnection)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;
    ScopedFd client = connect_to_service_socket(service.socket_path());
    std::string client_read_buffer;

    send_socket_payload(client.get(), R"({"op":"fact","a":20})" "\n");
    send_socket_payload(client.get(), R"({"op":"add","a":1,"b":2})" "\n");
    send_socket_payload(client.get(), R"({"op":"pow","a":2,"b":10})" "\n");
    send_socket_payload(client.get(), R"({"op":"sub","a":10,"b":4})" "\n");

    const nlohmann::json first = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(first.at("ok").get<bool>());
    ASSERT_TRUE(first.contains("result"));
    if (first.at("result").is_number_unsigned()) {
        EXPECT_EQ(first.at("result").get<std::uint64_t>(), 2432902008176640000ULL);
    } else {
        EXPECT_EQ(first.at("result").get<std::int64_t>(), static_cast<std::int64_t>(2432902008176640000ULL));
    }

    const nlohmann::json second = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(second.at("ok").get<bool>());
    EXPECT_EQ(second.at("result").get<std::int64_t>(), 3);

    const nlohmann::json third = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(third.at("ok").get<bool>());
    EXPECT_EQ(third.at("result").get<std::int64_t>(), 1024);

    const nlohmann::json fourth = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(fourth.at("ok").get<bool>());
    EXPECT_EQ(fourth.at("result").get<std::int64_t>(), 6);

    EXPECT_EQ(service.stop(), 0);
}

TEST(ServiceModeTests, PreservesRequestIsolationForInterleavedClients)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;
    ScopedFd first_client = connect_to_service_socket(service.socket_path());
    ScopedFd second_client = connect_to_service_socket(service.socket_path());
    std::string first_read_buffer;
    std::string second_read_buffer;

    send_socket_payload(first_client.get(), R"({"op":"add","a":1,"b":2})" "\n");
    send_socket_payload(second_client.get(), R"({"op":"mul","a":3,"b":4})" "\n");
    send_socket_payload(first_client.get(), R"({"op":"pow","a":2,"b":8})" "\n");
    send_socket_payload(second_client.get(), R"({"op":"sub","a":10,"b":7})" "\n");

    const nlohmann::json first_client_first =
        parse_socket_json_line(read_socket_line(first_client.get(), first_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(first_client_first.at("ok").get<bool>());
    EXPECT_EQ(first_client_first.at("result").get<std::int64_t>(), 3);

    const nlohmann::json second_client_first =
        parse_socket_json_line(read_socket_line(second_client.get(), second_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(second_client_first.at("ok").get<bool>());
    EXPECT_EQ(second_client_first.at("result").get<std::int64_t>(), 12);

    const nlohmann::json first_client_second =
        parse_socket_json_line(read_socket_line(first_client.get(), first_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(first_client_second.at("ok").get<bool>());
    EXPECT_EQ(first_client_second.at("result").get<std::int64_t>(), 256);

    const nlohmann::json second_client_second =
        parse_socket_json_line(read_socket_line(second_client.get(), second_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(second_client_second.at("ok").get<bool>());
    EXPECT_EQ(second_client_second.at("result").get<std::int64_t>(), 3);

    EXPECT_EQ(service.stop(), 0);
}

TEST(ServiceModeTests, HandlesSixtyFourConcurrentClients)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;
    constexpr int kConcurrentClients = static_cast<int>(calc::kServiceMaxClients);

    std::vector<std::thread> workers;
    workers.reserve(kConcurrentClients);

    std::vector<std::string> worker_errors(kConcurrentClients);
    std::vector<std::int64_t> worker_results(kConcurrentClients, 0);

    for (int index = 0; index < kConcurrentClients; ++index) {
        workers.emplace_back([&, index]() {
            try {
                ScopedFd client = connect_to_service_socket(service.socket_path());
                std::string client_read_buffer;

                const std::int64_t a = static_cast<std::int64_t>(index + 1);
                const std::int64_t b = static_cast<std::int64_t>((index + 1) * 3);
                send_socket_payload(client.get(), make_json("add", a, b) + "\n");

                const nlohmann::json response =
                    parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(2)));
                if (!response.at("ok").get<bool>()) {
                    worker_errors[index] = response.dump();
                    return;
                }
                worker_results[index] = response.at("result").get<std::int64_t>();
            } catch (const std::exception& error) {
                worker_errors[index] = error.what();
            } catch (...) {
                worker_errors[index] = "unknown exception";
            }
        });
    }

    for (std::thread& worker : workers) {
        worker.join();
    }

    for (int index = 0; index < kConcurrentClients; ++index) {
        EXPECT_TRUE(worker_errors[index].empty()) << "client " << index << " failed: " << worker_errors[index];
        if (worker_errors[index].empty()) {
            const std::int64_t a = static_cast<std::int64_t>(index + 1);
            const std::int64_t b = static_cast<std::int64_t>((index + 1) * 3);
            EXPECT_EQ(worker_results[index], a + b) << "client " << index;
        }
    }

    EXPECT_EQ(service.stop(), 0);
}

TEST(ServiceModeTests, HandlesTwoHundredFiftySixConcurrentClientsWhenLimitRaised)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ScopedEnvVar max_clients_guard("CALC_SERVICE_MAX_CLIENTS", std::string("256"));
    ServiceRunner service;
    constexpr int kConcurrentClients = 256;

    std::vector<std::thread> workers;
    workers.reserve(kConcurrentClients);

    std::vector<std::string> worker_errors(kConcurrentClients);
    std::vector<std::int64_t> worker_results(kConcurrentClients, 0);

    for (int index = 0; index < kConcurrentClients; ++index) {
        workers.emplace_back([&, index]() {
            try {
                ScopedFd client = connect_to_service_socket(service.socket_path());
                std::string client_read_buffer;

                const std::int64_t a = static_cast<std::int64_t>(index + 1);
                const std::int64_t b = static_cast<std::int64_t>((index + 1) * 2);
                send_socket_payload(client.get(), make_json("add", a, b) + "\n");

                const nlohmann::json response =
                    parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(3)));
                if (!response.at("ok").get<bool>()) {
                    worker_errors[index] = response.dump();
                    return;
                }
                worker_results[index] = response.at("result").get<std::int64_t>();
            } catch (const std::exception& error) {
                worker_errors[index] = error.what();
            } catch (...) {
                worker_errors[index] = "unknown exception";
            }
        });
    }

    for (std::thread& worker : workers) {
        worker.join();
    }

    for (int index = 0; index < kConcurrentClients; ++index) {
        EXPECT_TRUE(worker_errors[index].empty()) << "client " << index << " failed: " << worker_errors[index];
        if (worker_errors[index].empty()) {
            const std::int64_t a = static_cast<std::int64_t>(index + 1);
            const std::int64_t b = static_cast<std::int64_t>((index + 1) * 2);
            EXPECT_EQ(worker_results[index], a + b) << "client " << index;
        }
    }

    EXPECT_EQ(service.stop(), 0);
}

TEST(ServiceModeTests, RejectsClientsAboveMaxConcurrentLimit)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;
    constexpr std::size_t kMaxClients = calc::kServiceMaxClients;

    {
        std::vector<ScopedFd> active_clients;
        active_clients.reserve(kMaxClients);
        for (std::size_t index = 0; index < kMaxClients; ++index) {
            active_clients.push_back(connect_to_service_socket(service.socket_path()));
        }

        ScopedFd overflow_client = connect_to_service_socket(service.socket_path());
        std::string overflow_client_read_buffer;
        const nlohmann::json overflow_response =
            parse_socket_json_line(read_socket_line(overflow_client.get(), overflow_client_read_buffer, std::chrono::seconds(2)));
        ASSERT_FALSE(overflow_response.at("ok").get<bool>());
        EXPECT_EQ(overflow_response.at("error").get<std::string>(), "busy");
        ASSERT_TRUE(overflow_response.contains("message"));
        EXPECT_FALSE(overflow_response.at("message").get<std::string>().empty());

        send_socket_payload(active_clients.front().get(), R"({"op":"mul","a":6,"b":7})" "\n");
        std::string active_client_read_buffer;
        const nlohmann::json response_after_overflow =
            parse_socket_json_line(read_socket_line(active_clients.front().get(), active_client_read_buffer, std::chrono::seconds(2)));
        ASSERT_TRUE(response_after_overflow.at("ok").get<bool>());
        EXPECT_EQ(response_after_overflow.at("result").get<std::int64_t>(), 42);
    }

    EXPECT_EQ(service.stop(), 0);
}

TEST(ServiceModeTests, ContinuesRespondingAfterBusyQueueBackpressure)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;
    ScopedFd client = connect_to_service_socket(service.socket_path());
    std::string client_read_buffer;

    constexpr std::size_t kRequests = 4096;
    send_socket_payload(client.get(), make_ndjson_batch(make_json("add", 1, 2), kRequests));
    ASSERT_EQ(::shutdown(client.get(), SHUT_WR), 0);

    std::size_t received = 0;
    std::size_t ok_count = 0;
    std::size_t busy_count = 0;

    while (received < kRequests) {
        const nlohmann::json response = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(5)));
        if (response.at("ok").get<bool>()) {
            expect_service_result_i64(response, 3);
            ++ok_count;
        } else {
            EXPECT_EQ(response.at("error").get<std::string>(), "busy");
            ++busy_count;
        }
        ++received;
    }

    EXPECT_EQ(received, kRequests);
    EXPECT_EQ(ok_count + busy_count, kRequests);
    EXPECT_GT(busy_count, 0U);
    EXPECT_EQ(service.stop(), 0);
}

TEST(ServiceModeTests, DrainsAcceptedInflightRequestsOnStopSignal)
{
    if (service_runner_unsupported_under_tsan()) {
        GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
    }
    if (!can_bind_unix_service_socket()) {
        GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
    }

    ServiceRunner service;
    ScopedFd client = connect_to_service_socket(service.socket_path());
    std::string client_read_buffer;

    constexpr std::size_t kRequests = 256;
    send_socket_payload(client.get(), make_ndjson_batch(make_json("fact", 20), kRequests));
    ASSERT_EQ(::shutdown(client.get(), SHUT_WR), 0);

    const nlohmann::json first_response =
        parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(3)));
    expect_service_result_i64(first_response, static_cast<std::int64_t>(2432902008176640000ULL));

    std::future<int> stop_future = std::async(std::launch::async, [&service]() {
        return service.stop();
    });

    std::size_t received = 1;
    while (received < kRequests) {
        const nlohmann::json response = parse_socket_json_line(read_socket_line(client.get(), client_read_buffer, std::chrono::seconds(3)));
        expect_service_result_i64(response, static_cast<std::int64_t>(2432902008176640000ULL));
        ++received;
    }

    EXPECT_EQ(received, kRequests);
    EXPECT_EQ(stop_future.get(), 0);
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
