#include <calc/service_socket_server.h>

#include <calc/errors.h>
#include <calc/logger.h>
#include <calc/socket_path_guard.h>

#include <service_loop.h>
#include <socket_listener.h>

#include <utility>
namespace calc {

ServiceSocketServer::ServiceSocketServer(std::filesystem::path socket_path)
    : socket_path_(std::move(socket_path)) {}

void ServiceSocketServer::serve(const std::atomic<bool> &stop_requested,
                                const RequestHandler &request_handler) const {
  if (!request_handler) {
    throw InternalError(InternalErrorCode::internal,
                        "service request handler is not set");
  }

  // Pre-initialize logger.
  (void)Logger::instance();

  SocketPathGuard socket_path_guard(socket_path_);
  SocketListener listener(socket_path_);
  ServiceLoop service_loop(request_handler);

  service_loop.run(listener, stop_requested);
}

} // namespace calc
