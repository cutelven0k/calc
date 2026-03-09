#include <calc/request_execution_pool.h>

#include <utility>

namespace calc {

RequestExecutionPool::RequestExecutionPool(
    RequestHandler request_handler,
    std::size_t worker_count,
    std::size_t queue_capacity,
    std::string worker_error_response)
    : request_handler_(std::move(request_handler))
    , queue_capacity_(queue_capacity)
    , worker_error_response_(std::move(worker_error_response))
{
    workers_.reserve(worker_count);

    for (std::size_t index = 0; index < worker_count; ++index) {
        workers_.emplace_back([this]() { worker_loop(); });
    }
}

RequestExecutionPool::~RequestExecutionPool()
{
    stop();
}

bool RequestExecutionPool::submit(ExecutionTask task)
{
    {
        std::lock_guard<std::mutex> task_lock(task_mutex_);
        if (stop_requested_) {
            return false;
        }
        if (pending_tasks_.size() >= queue_capacity_) {
            return false;
        }
        pending_tasks_.push_back(std::move(task));
    }
    task_cv_.notify_one();
    return true;
}

std::vector<ExecutionResult> RequestExecutionPool::drain_results()
{
    std::lock_guard<std::mutex> result_lock(result_mutex_);

    std::vector<ExecutionResult> ready_results;
    ready_results.swap(completed_results_);
    return ready_results;
}

void RequestExecutionPool::stop()
{
    {
        std::lock_guard<std::mutex> task_lock(task_mutex_);
        if (stop_requested_) {
            return;
        }
        stop_requested_ = true;
    }

    task_cv_.notify_all();

    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    workers_.clear();
}

std::string RequestExecutionPool::process_request(const std::string& request_line) const
{
    try {
        return request_handler_(request_line);
    } catch (...) {
        return worker_error_response_;
    }
}

void RequestExecutionPool::worker_loop()
{
    for (;;) {
        ExecutionTask task;
        {
            std::unique_lock<std::mutex> task_lock(task_mutex_);
            task_cv_.wait(task_lock, [this]() {
                return stop_requested_ || !pending_tasks_.empty();
            });

            if (stop_requested_ && pending_tasks_.empty()) {
                return;
            }

            task = std::move(pending_tasks_.front());
            pending_tasks_.pop_front();
        }

        ExecutionResult result;
        result.client_id = task.client_id;
        result.sequence = task.sequence;
        result.response_json = process_request(task.request_line);

        {
            std::lock_guard<std::mutex> result_lock(result_mutex_);
            completed_results_.emplace_back(std::move(result));
        }
    }
}

} // namespace calc
