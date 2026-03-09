#include <calc/socket_path_guard.h>

#include <calc/logger.h>

#include <string>
#include <utility>

namespace calc {

SocketPathGuard::SocketPathGuard(std::filesystem::path path)
    : path_(std::move(path))
{
}

SocketPathGuard::~SocketPathGuard()
{
    std::error_code remove_error;
    (void)std::filesystem::remove(path_, remove_error);
    if (remove_error) {
        const std::string message = "failed to remove service socket: " + remove_error.message();
        Logger::instance().error(message);
    }
}

} // namespace calc
