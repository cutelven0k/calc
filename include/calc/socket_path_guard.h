#pragma once
#ifndef CALC_SOCKET_PATH_GUARD_H
#define CALC_SOCKET_PATH_GUARD_H

#include <filesystem>

namespace calc {

class SocketPathGuard final {
public:
    explicit SocketPathGuard(std::filesystem::path path);
    ~SocketPathGuard();

    SocketPathGuard(const SocketPathGuard&) = delete;
    SocketPathGuard& operator=(const SocketPathGuard&) = delete;
    SocketPathGuard(SocketPathGuard&&) = delete;
    SocketPathGuard& operator=(SocketPathGuard&&) = delete;

private:
    std::filesystem::path path_;
};

} // namespace calc

#endif // CALC_SOCKET_PATH_GUARD_H
