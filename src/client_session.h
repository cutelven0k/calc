#pragma once
#ifndef CALC_CLIENT_SESSION_H
#define CALC_CLIENT_SESSION_H

#include <calc/scoped_fd.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace calc {

struct ExecutionResult;
class RequestExecutionPool;

class ClientSession final {
public:
    ClientSession(std::uint64_t id, ScopedFd fd);

    ClientSession(const ClientSession&) = delete;
    ClientSession& operator=(const ClientSession&) = delete;

    ClientSession(ClientSession&&) = default;
    ClientSession& operator=(ClientSession&&) = default;

    ~ClientSession() = default;

    bool receive_requests(RequestExecutionPool& execution_pool);
    void enqueue_result(ExecutionResult result);
    bool flush_pending_writes();

    void mark_for_close();
    bool should_close() const;
    bool wants_write_poll() const;
    bool is_closing_after_write() const;

    int fd() const;
    std::uint64_t id() const;

private:
    static constexpr std::size_t kServiceReadChunk = 4096;
    static constexpr std::string_view kBusyPayload = "{\"ok\":false,\"error\":\"busy\",\"message\":\"service is busy\"}";

    void dispatch_complete_request_lines(RequestExecutionPool& execution_pool);
    void dispatch_request_line(std::string request_line,
        RequestExecutionPool& execution_pool);
    void queue_completed_responses_in_order();
    void queue_response_line(std::string_view response_json);

    std::uint64_t id_;
    ScopedFd fd_;
    std::string pending_request_data_;
    std::string pending_response_data_;
    std::size_t pending_response_offset_ = 0;
    bool close_after_write_ = false;

    std::uint64_t next_request_sequence_ = 0;
    std::uint64_t next_response_sequence_ = 0;
    std::size_t in_flight_requests_ = 0;
    std::unordered_map<std::uint64_t, std::string> completed_responses_;
};

} // namespace calc

#endif // CALC_CLIENT_SESSION_H
