#pragma once
#ifndef CALC_REQUEST_EXECUTION_POOL_H
#define CALC_REQUEST_EXECUTION_POOL_H

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace calc {

struct ExecutionTask final {
    std::uint64_t client_id = 0;
    std::uint64_t sequence = 0;
    std::string request_line;
};

struct ExecutionResult final {
    std::uint64_t client_id = 0;
    std::uint64_t sequence = 0;
    std::string response_json;
};

class RequestExecutionPool final {
public:
    using RequestHandler = std::function<std::string(std::string_view)>;

    RequestExecutionPool(
        RequestHandler request_handler,
        std::size_t worker_count,
        std::size_t queue_capacity,
        std::string worker_error_response);
    ~RequestExecutionPool();

    RequestExecutionPool(const RequestExecutionPool&) = delete;
    RequestExecutionPool& operator=(const RequestExecutionPool&) = delete;

    bool submit(ExecutionTask task);
    std::vector<ExecutionResult> drain_results();
    void stop();

    int eventfd() const;

private:
    std::string process_request(const std::string& request_line) const;
    void worker_loop();

    RequestHandler request_handler_;
    std::size_t queue_capacity_ = 0;
    std::string worker_error_response_;

    std::mutex task_mutex_;
    std::condition_variable task_cv_;
    std::deque<ExecutionTask> pending_tasks_;
    bool stop_requested_ = false;

    std::mutex result_mutex_;
    std::vector<ExecutionResult> completed_results_;

    std::vector<std::thread> workers_;
    int eventfd_;
};

} // namespace calc

#endif // CALC_REQUEST_EXECUTION_POOL_H
