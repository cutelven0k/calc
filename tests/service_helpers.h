#pragma once

#include <gtest/gtest.h>

#include <calc/scoped_fd.h>

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <optional>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

inline bool service_runner_unsupported_under_tsan()
{
#if defined(CALC_TSAN_BUILD)
    return true;
#else
    return false;
#endif
}

inline std::string make_socket_errno_message(const std::string& context, int error)
{
    return context + ": " + std::strerror(error);
}

inline void spin_pause()
{
    (void)::poll(nullptr, 0, 1);
}

inline std::filesystem::path make_service_socket_path()
{
    const auto seed = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / ("calc_service_" + std::to_string(::getpid()) + "_" + std::to_string(seed) + ".sock");
}

inline std::filesystem::path current_executable_path()
{
    std::array<char, 4096> executable_path_buffer {};
    const ssize_t path_length = ::readlink("/proc/self/exe", executable_path_buffer.data(), executable_path_buffer.size() - 1);
    if (path_length <= 0) {
        throw std::runtime_error(make_socket_errno_message("failed to resolve test binary path", errno));
    }
    executable_path_buffer[static_cast<std::size_t>(path_length)] = '\0';
    return std::filesystem::path(executable_path_buffer.data());
}

inline bool can_bind_unix_service_socket()
{
    calc::ScopedFd probe_fd(::socket(AF_UNIX, SOCK_STREAM, 0));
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

inline bool wait_for_child_exit(pid_t child_pid, std::chrono::milliseconds timeout, int& status)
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

inline int decode_child_exit_status(int status)
{
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
}

inline bool wait_for_socket(const std::filesystem::path& socket_path, std::chrono::milliseconds timeout)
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

inline calc::ScopedFd connect_to_service_socket(const std::filesystem::path& socket_path)
{
    calc::ScopedFd client_fd(::socket(AF_UNIX, SOCK_STREAM, 0));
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

inline void send_socket_payload(int fd, const std::string& payload)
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

inline bool try_pop_socket_line(std::string& pending, std::string& line)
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

inline std::string read_socket_line(int fd, std::string& pending, std::chrono::milliseconds timeout)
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

inline nlohmann::json parse_socket_json_line(const std::string& response_line)
{
    try {
        return nlohmann::json::parse(response_line);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("service returned invalid json: ") + error.what());
    }
}

inline void expect_service_result_i64(const nlohmann::json& response, std::int64_t expected)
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

class ServiceTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        if (service_runner_unsupported_under_tsan()) {
            GTEST_SKIP() << "ServiceRunner integration tests are skipped under TSAN because forked child binaries fail with sanitizer runtime mapping errors.";
        }
        if (!can_bind_unix_service_socket()) {
            GTEST_SKIP() << "Unix domain sockets are not available in this test environment.";
        }
        service_.emplace();
    }

    ServiceRunner& service() { return *service_; }

private:
    std::optional<ServiceRunner> service_;
};
