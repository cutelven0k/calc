#pragma once
#ifndef CALC_SOCKET_LISTENER_H
#define CALC_SOCKET_LISTENER_H

#include <calc/scoped_fd.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace calc {

class SocketListener final {
public:
    explicit SocketListener(const std::filesystem::path& socket_path);
    ~SocketListener() = default;

    SocketListener(const SocketListener&) = delete;
    SocketListener& operator=(const SocketListener&) = delete;

    int fd() const;

private:
    static constexpr int kServiceListenBacklog = 128;

    static std::string make_filesystem_message(std::string_view context,
        const std::error_code& error);

    int open_server_socket();
    void prepare_socket_path();

    std::filesystem::path socket_path_;
    ScopedFd server_fd_;
};

} // namespace calc

#endif // CALC_SOCKET_LISTENER_H
