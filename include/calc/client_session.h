#pragma once
#ifndef CALC_CLIENT_SESSION_H
#define CALC_CLIENT_SESSION_H

#include <calc/scoped_fd.h>

#include <cstdint>
#include <string>
#include <unordered_map>

namespace calc {

struct ExecutionResult;

class ClientSession final {
public:
    ClientSession(std::uint64_t id, ScopedFd fd);

    ClientSession(const ClientSession&) = delete;
    ClientSession& operator=(const ClientSession&) = delete;

    ClientSession(ClientSession&&) = default;
    ClientSession& operator=(ClientSession&&) = default;

    ~ClientSession() = default;

    // I/O operations
    bool receive_requests(class RequestExecutionPool& execution_pool);
    bool flush_pending_writes();

    // Result handling
    void enqueue_result(ExecutionResult result);

    // Lifecycle
    void mark_for_close();
    bool should_close() const;

    // Accessors
    int fd() const;
    std::uint64_t id() const;

private:
    void queue_response_line(std::string_view response_json);
    void queue_completed_responses_in_order();
    void dispatch_request_line(std::string request_line, RequestExecutionPool& execution_pool);
    void dispatch_complete_request_lines(RequestExecutionPool& execution_pool);

public:
    // Public for poll set building and error handling by service_socket_server
    std::string pending_response_data_;
    bool close_after_write_ = false;

private:
    std::uint64_t id_;
    ScopedFd fd_;
    std::string pending_request_data_;
    std::size_t pending_response_offset_ = 0;

    std::uint64_t next_request_sequence_ = 0;
    std::uint64_t next_response_sequence_ = 0;
    std::size_t in_flight_requests_ = 0;
    std::unordered_map<std::uint64_t, std::string> completed_responses_;
};

} // namespace calc

#endif // CALC_CLIENT_SESSION_H
