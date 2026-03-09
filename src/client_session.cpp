#include <calc/client_session.h>

#include <calc/errors.h>
#include <calc/request_execution_pool.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <sys/socket.h>

namespace calc {

namespace {

constexpr std::size_t kServiceReadChunk = 4096;

std::string make_errno_message(std::string_view context, int error)
{
    return std::string(context) + ": " + std::strerror(error);
}

} // namespace

ClientSession::ClientSession(std::uint64_t id, ScopedFd fd)
    : id_(id)
    , fd_(std::move(fd))
{
    pending_request_data_.reserve(kServiceReadChunk);
    pending_response_data_.reserve(kServiceReadChunk);
}

int ClientSession::fd() const
{
    return fd_.get();
}

std::uint64_t ClientSession::id() const
{
    return id_;
}

void ClientSession::mark_for_close()
{
    close_after_write_ = true;
}

bool ClientSession::should_close() const
{
    return close_after_write_ && pending_response_data_.empty() && in_flight_requests_ == 0 && completed_responses_.empty();
}

void ClientSession::queue_response_line(std::string_view response_json)
{
    pending_response_data_.append(response_json.data(), response_json.size());
    pending_response_data_.push_back('\n');
}

void ClientSession::queue_completed_responses_in_order()
{
    while (true) {
        auto it = completed_responses_.find(next_response_sequence_);
        if (it == completed_responses_.end()) {
            return;
        }

        queue_response_line(it->second);
        completed_responses_.erase(it);
        ++next_response_sequence_;
    }
}

void ClientSession::enqueue_result(ExecutionResult result)
{
    if (in_flight_requests_ > 0) {
        --in_flight_requests_;
    }

    completed_responses_.insert_or_assign(result.sequence, std::move(result.response_json));
    queue_completed_responses_in_order();
}

bool ClientSession::flush_pending_writes()
{
    while (pending_response_offset_ < pending_response_data_.size()) {
        const ssize_t written = ::send(
            fd_.get(),
            pending_response_data_.data() + pending_response_offset_,
            pending_response_data_.size() - pending_response_offset_,
            MSG_NOSIGNAL);

        if (written > 0) {
            pending_response_offset_ += static_cast<std::size_t>(written);
            continue;
        }
        if (written == 0) {
            return false;
        }

        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        if (error == EAGAIN || error == EWOULDBLOCK) {
            break;
        }
        if (error == EPIPE || error == ECONNRESET) {
            return false;
        }

        throw InternalError(InternalErrorCode::internal, make_errno_message("failed to write service response", error));
    }

    if (pending_response_offset_ == pending_response_data_.size()) {
        pending_response_data_.clear();
        pending_response_offset_ = 0;
    }

    return true;
}

void ClientSession::dispatch_request_line(std::string request_line, RequestExecutionPool& execution_pool)
{
    const std::uint64_t sequence = next_request_sequence_;
    ++next_request_sequence_;

    ExecutionTask task;
    task.client_id = id_;
    task.sequence = sequence;
    task.request_line = std::move(request_line);

    if (!execution_pool.submit(std::move(task))) {
        // Queue busy response
        constexpr std::string_view kBusyPayload = "{\"ok\":false,\"error\":\"busy\",\"message\":\"service is busy\"}";
        completed_responses_.insert_or_assign(sequence, std::string(kBusyPayload));
        queue_completed_responses_in_order();
        return;
    }

    ++in_flight_requests_;
}

void ClientSession::dispatch_complete_request_lines(RequestExecutionPool& execution_pool)
{
    while (true) {
        const std::size_t new_line = pending_request_data_.find('\n');
        if (new_line == std::string::npos) {
            return;
        }

        std::string request_line = pending_request_data_.substr(0, new_line);
        pending_request_data_.erase(0, new_line + 1);
        if (!request_line.empty() && request_line.back() == '\r') {
            request_line.pop_back();
        }

        dispatch_request_line(std::move(request_line), execution_pool);
    }
}

bool ClientSession::receive_requests(RequestExecutionPool& execution_pool)
{
    std::array<char, kServiceReadChunk> read_buffer {};

    while (true) {
        const ssize_t read_size = ::recv(fd_.get(), read_buffer.data(), read_buffer.size(), 0);
        if (read_size > 0) {
            pending_request_data_.append(read_buffer.data(), static_cast<std::size_t>(read_size));
            dispatch_complete_request_lines(execution_pool);
            continue;
        }

        if (read_size == 0) {
            if (!pending_request_data_.empty()) {
                std::string trailing_request = std::move(pending_request_data_);
                pending_request_data_.clear();
                if (!trailing_request.empty() && trailing_request.back() == '\r') {
                    trailing_request.pop_back();
                }
                dispatch_request_line(std::move(trailing_request), execution_pool);
            }

            mark_for_close();
            return true;
        }

        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        if (error == EAGAIN || error == EWOULDBLOCK) {
            return true;
        }
        if (error == ECONNRESET) {
            return false;
        }

        throw InternalError(InternalErrorCode::internal, make_errno_message("failed to read service request", error));
    }
}

} // namespace calc
