#pragma once
#ifndef CALC_SOCKET_UTILS_H
#define CALC_SOCKET_UTILS_H

#include <string>
#include <string_view>

namespace calc {

struct SocketUtils final {
    static std::string make_errno_message(std::string_view context, int error);
    static void set_non_blocking(int fd, std::string_view context);
};

} // namespace calc

#endif // CALC_SOCKET_UTILS_H
