#pragma once
#ifndef CALC_SERVICE_LOOP_H
#define CALC_SERVICE_LOOP_H

#include <client_session_manager.h>

#include <calc/request_execution_pool.h>
#include <calc/service_socket_server.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <poll.h>
#include <string>
#include <string_view>
#include <vector>

namespace calc {

class SocketListener;

class ServiceLoop final {
public:
    explicit ServiceLoop(
        const ServiceSocketServer::RequestHandler& request_handler);

    void run(const SocketListener& listener,
        const std::atomic<bool>& stop_requested);

private:
    static constexpr std::chrono::milliseconds kServicePollTimeout { 50 };
    static constexpr std::chrono::milliseconds kServiceShutdownDrainTimeout { 2000 };
    static constexpr std::size_t kServiceTaskQueueCapacity = 512;
    static constexpr std::size_t kServiceMaxWorkers = 8;
    static constexpr std::size_t kDefaultMaxClients = 64;
    static constexpr std::size_t kMaxClientsUpperBound = 4096;
    static constexpr const char* kServiceMaxClientsEnv = "CALC_SERVICE_MAX_CLIENTS";
    static constexpr std::string_view kInternalWorkerPayload = "{\"ok\":false,\"error\":\"internal\",\"message\":\"request handler "
                                                               "failed\"}";

    void drain_completed_results();
    void begin_shutdown_drain();
    void rebuild_poll_set(const SocketListener& listener);
    void accept_ready_clients(const SocketListener& listener);
    void clear_eventfd_wakeup();
    void process_client_io(std::size_t poll_index);
    void drain_before_exit();
    static std::size_t resolve_worker_count();
    static std::size_t resolve_max_client_connections();

    const std::size_t max_clients_;
    ClientSessionManager manager_;
    std::vector<pollfd> poll_set_;
    RequestExecutionPool execution_pool_;
    bool shutdown_drain_started_ = false;
    std::chrono::steady_clock::time_point shutdown_drain_deadline_ = std::chrono::steady_clock::time_point::max();
};

} // namespace calc

#endif // CALC_SERVICE_LOOP_H
