#include <socket_listener.h>
#include <socket_utils.h>

#include <calc/errors.h>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>

namespace calc {

SocketListener::SocketListener(const std::filesystem::path& socket_path)
    : socket_path_(socket_path)
    , server_fd_(open_server_socket())
{
}

int SocketListener::fd() const { return server_fd_.get(); }

int SocketListener::open_server_socket()
{
    prepare_socket_path();

    const std::string socket_path_text = socket_path_.string();
    sockaddr_un address {};
    if (socket_path_text.size() >= sizeof(address.sun_path)) {
        throw InputError(InputErrorCode::usage,
            "Socket path is too long: " + socket_path_text);
    }

    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, socket_path_text.data(),
        socket_path_text.size());

    ScopedFd server_fd(::socket(AF_UNIX, SOCK_STREAM, 0));
    if (!server_fd.valid()) {
        throw InternalError(
            InternalErrorCode::internal,
            SocketUtils::make_errno_message("failed to create service socket",
                errno));
    }

    SocketUtils::set_non_blocking(
        server_fd.get(),
        "failed to set service listener socket to non-blocking mode");

    if (::bind(server_fd.get(), reinterpret_cast<const sockaddr*>(&address),
            sizeof(address))
        != 0) {
        throw InternalError(
            InternalErrorCode::internal,
            SocketUtils::make_errno_message("failed to bind service socket",
                errno));
    }
    if (::listen(server_fd.get(), kServiceListenBacklog) != 0) {
        throw InternalError(
            InternalErrorCode::internal,
            SocketUtils::make_errno_message("failed to listen on service socket",
                errno));
    }

    return server_fd.release();
}

void SocketListener::prepare_socket_path()
{
    std::error_code exists_error;
    const bool socket_exists = std::filesystem::exists(socket_path_, exists_error);
    if (exists_error) {
        throw InternalError(
            InternalErrorCode::internal,
            make_filesystem_message("failed to inspect service socket path",
                exists_error));
    }
    if (!socket_exists) {
        return;
    }

    std::error_code status_error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(socket_path_, status_error);
    if (status_error) {
        throw InternalError(
            InternalErrorCode::internal,
            make_filesystem_message("failed to inspect service socket status",
                status_error));
    }
    if (!std::filesystem::is_socket(status)) {
        throw InputError(InputErrorCode::usage,
            "Socket path exists and is not a socket: " + socket_path_.string());
    }

    std::error_code remove_error;
    (void)std::filesystem::remove(socket_path_, remove_error);
    if (remove_error) {
        throw InternalError(
            InternalErrorCode::internal,
            make_filesystem_message("failed to remove existing service socket",
                remove_error));
    }
}

std::string
SocketListener::make_filesystem_message(std::string_view context,
    const std::error_code& error)
{
    return std::string(context) + ": " + error.message();
}

} // namespace calc
