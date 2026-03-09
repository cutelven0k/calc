#include <service_loop.h>
#include <socket_listener.h>
#include <socket_utils.h>

#include <calc/errors.h>
#include <calc/logger.h>
#include <calc/scoped_fd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace calc {

ServiceLoop::ServiceLoop(
    const ServiceSocketServer::RequestHandler& request_handler)
    : max_clients_(resolve_max_client_connections())
    , manager_(max_clients_)
    , execution_pool_(RequestExecutionPool::RequestHandler(request_handler),
          resolve_worker_count(), kServiceTaskQueueCapacity,
          std::string(kInternalWorkerPayload))
{
    poll_set_.reserve(2 + max_clients_);
}

void ServiceLoop::run(const SocketListener& listener,
    const std::atomic<bool>& stop_requested)
{
    while (true) {
        manager_.rebuild_index_if_needed();
        drain_completed_results();
        manager_.remove_closed();

        if (!shutdown_drain_started_ && stop_requested.load(std::memory_order_relaxed)) {
            begin_shutdown_drain();
        }

        if (shutdown_drain_started_) {
            if (manager_.all_drained()) {
                break;
            }
            if (std::chrono::steady_clock::now() >= shutdown_drain_deadline_) {
                Logger::instance().error("service shutdown drain timeout reached; "
                                         "closing remaining client connections");
                break;
            }
        }

        rebuild_poll_set(listener);
        if (poll_set_.empty()) {
            continue;
        }

        const int poll_result = ::poll(poll_set_.data(), poll_set_.size(),
            static_cast<int>(kServicePollTimeout.count()));
        if (poll_result < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw InternalError(
                InternalErrorCode::internal,
                SocketUtils::make_errno_message("service listener poll failed",
                    errno));
        }
        if (poll_result == 0) {
            continue;
        }

        std::size_t poll_index = 0;

        if (!shutdown_drain_started_ && poll_index < poll_set_.size() && poll_set_[poll_index].fd == listener.fd()) {
            const short revents = poll_set_[poll_index].revents;
            if ((revents & (POLLERR | POLLNVAL)) != 0) {
                throw InternalError(InternalErrorCode::internal,
                    "service listener reported an error");
            }
            if ((revents & POLLIN) != 0) {
                accept_ready_clients(listener);
            }
            ++poll_index;
        }

        if (poll_index < poll_set_.size() && poll_set_[poll_index].fd == execution_pool_.eventfd()) {
            if ((poll_set_[poll_index].revents & POLLIN) != 0) {
                clear_eventfd_wakeup();
            }
            ++poll_index;
        }

        process_client_io(poll_index);
    }

    drain_before_exit();
}

void ServiceLoop::drain_completed_results()
{
    std::vector<ExecutionResult> completed_results = execution_pool_.drain_results();
    for (ExecutionResult& result : completed_results) {
        ClientSession* client = manager_.find_client_by_id(result.client_id);
        if (client != nullptr) {
            client->enqueue_result(std::move(result));
        }
    }
}

void ServiceLoop::begin_shutdown_drain()
{
    shutdown_drain_started_ = true;
    shutdown_drain_deadline_ = std::chrono::steady_clock::now() + kServiceShutdownDrainTimeout;
    manager_.mark_all_for_shutdown();
}

void ServiceLoop::rebuild_poll_set(const SocketListener& listener)
{
    poll_set_.clear();
    if (!shutdown_drain_started_) {
        poll_set_.push_back(pollfd { listener.fd(), POLLIN, 0 });
    }
    if (execution_pool_.eventfd() >= 0) {
        poll_set_.push_back(pollfd { execution_pool_.eventfd(), POLLIN, 0 });
    }
    for (ClientSession& client : manager_.clients()) {
        short events = POLLIN;
        if (client.wants_write_poll()) {
            events = static_cast<short>(events | POLLOUT);
        }
        poll_set_.push_back(pollfd { client.fd(), events, 0 });
    }
}

void ServiceLoop::accept_ready_clients(const SocketListener& listener)
{
    while (true) {
        ScopedFd client_fd(::accept(listener.fd(), nullptr, nullptr));
        if (!client_fd.valid()) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            throw InternalError(
                InternalErrorCode::internal,
                SocketUtils::make_errno_message("failed to accept service client",
                    errno));
        }

        SocketUtils::set_non_blocking(
            client_fd.get(),
            "failed to set service client socket to non-blocking mode");
        manager_.add_client(std::move(client_fd));
    }
}

void ServiceLoop::clear_eventfd_wakeup()
{
    std::uint64_t counter = 0;
    const ssize_t read_size = ::read(execution_pool_.eventfd(), &counter, sizeof(counter));
    if (read_size < 0 && errno != EINTR && errno != EAGAIN) {
        throw InternalError(
            InternalErrorCode::internal,
            SocketUtils::make_errno_message("failed to clear service worker eventfd",
                errno));
    }
}

void ServiceLoop::process_client_io(std::size_t poll_index)
{
    std::vector<std::size_t> clients_to_remove;

    for (std::size_t client_index = 0; client_index < manager_.clients().size();
         ++client_index) {
        if (poll_index >= poll_set_.size()) {
            break;
        }

        ClientSession& client = manager_.clients()[client_index];
        const short revents = poll_set_[poll_index].revents;
        ++poll_index;

        if (revents == 0) {
            continue;
        }

        bool client_ok = true;
        if ((revents & POLLNVAL) != 0) {
            client_ok = false;
        } else if (!client.is_closing_after_write() && (revents & (POLLIN | POLLHUP)) != 0) {
            try {
                if (!client.receive_requests(execution_pool_)) {
                    client_ok = false;
                }
            } catch (...) {
                client_ok = false;
            }
        } else if ((revents & POLLERR) != 0 && !client.wants_write_poll()) {
            client_ok = false;
        }

        if (client_ok && ((revents & POLLOUT) != 0 || client.wants_write_poll())) {
            try {
                if (!client.flush_pending_writes()) {
                    client_ok = false;
                }
            } catch (...) {
                client_ok = false;
            }
        }

        if (client_ok && (revents & POLLHUP) != 0 && !client.is_closing_after_write() && !client.wants_write_poll()) {
            client_ok = false;
        }

        if (!client_ok) {
            clients_to_remove.push_back(client_index);
        }
    }

    manager_.remove_failed(clients_to_remove);
}

void ServiceLoop::drain_before_exit()
{
    execution_pool_.stop();
    manager_.rebuild_index_if_needed();
    drain_completed_results();
    manager_.remove_closed();

    for (ClientSession& client : manager_.clients()) {
        try {
            (void)client.flush_pending_writes();
        } catch (...) {
            client.mark_for_close();
        }
    }
    manager_.remove_closed();
}

std::size_t ServiceLoop::resolve_worker_count()
{
    const unsigned int hardware_threads = std::thread::hardware_concurrency();
    if (hardware_threads == 0) {
        return 1;
    }

    return std::max<std::size_t>(
        1, std::min<std::size_t>(hardware_threads, kServiceMaxWorkers));
}

std::size_t ServiceLoop::resolve_max_client_connections()
{
    const char* configured_max_clients = std::getenv(kServiceMaxClientsEnv);
    if (configured_max_clients == nullptr || configured_max_clients[0] == '\0') {
        return kDefaultMaxClients;
    }

    char* parse_end = nullptr;
    errno = 0;
    const unsigned long long parsed_value = std::strtoull(configured_max_clients, &parse_end, 10);
    if (errno != 0 || parse_end == configured_max_clients || (parse_end != nullptr && *parse_end != '\0') || parsed_value == 0 || parsed_value > kMaxClientsUpperBound) {
        Logger::instance().error(
            "invalid CALC_SERVICE_MAX_CLIENTS value; using default");
        return kDefaultMaxClients;
    }

    return static_cast<std::size_t>(parsed_value);
}

} // namespace calc
