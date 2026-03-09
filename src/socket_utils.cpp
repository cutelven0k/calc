#include <socket_utils.h>

#include <calc/errors.h>

#include <cerrno>
#include <cstring>
#include <fcntl.h>

namespace calc {

std::string SocketUtils::make_errno_message(std::string_view context,
    int error)
{
    return std::string(context) + ": " + std::strerror(error);
}

void SocketUtils::set_non_blocking(int fd, std::string_view context)
{
    const int current_flags = ::fcntl(fd, F_GETFL, 0);
    if (current_flags < 0) {
        throw InternalError(InternalErrorCode::internal,
            make_errno_message(context, errno));
    }

    if ((current_flags & O_NONBLOCK) != 0) {
        return;
    }

    if (::fcntl(fd, F_SETFL, current_flags | O_NONBLOCK) != 0) {
        throw InternalError(InternalErrorCode::internal,
            make_errno_message(context, errno));
    }
}

} // namespace calc
