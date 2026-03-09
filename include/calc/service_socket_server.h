#pragma once
#ifndef CALC_SERVICE_SOCKET_SERVER_H
#define CALC_SERVICE_SOCKET_SERVER_H

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace calc {

class ServiceSocketServer {
public:
    using RequestHandler = std::function<std::string(std::string_view)>;

    explicit ServiceSocketServer(std::filesystem::path socket_path);

    void serve(const std::atomic<bool>& stop_requested, const RequestHandler& request_handler) const;

private:
    std::filesystem::path socket_path_;
};

} // namespace calc

#endif // CALC_SERVICE_SOCKET_SERVER_H
