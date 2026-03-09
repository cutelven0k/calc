#include <calc/service_socket_server.h>

#include <calc/client_session.h>
#include <calc/errors.h>
#include <calc/logger.h>
#include <calc/request_execution_pool.h>
#include <calc/service_limits.h>
#include <calc/scoped_fd.h>
#include <calc/socket_path_guard.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <poll.h>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <sys/socket.h>
#include <sys/un.h>
#include <utility>
#include <vector>

namespace calc {
namespace {

constexpr std::chrono::milliseconds kServicePollTimeout(50);
constexpr std::chrono::milliseconds kServiceShutdownDrainTimeout(2000);
constexpr int kServiceListenBacklog = 128;
constexpr std::size_t kServiceTaskQueueCapacity = 512;
constexpr std::size_t kServiceMaxWorkers = 8;

constexpr std::string_view kBusyResponse = "{\"ok\":false,\"error\":\"busy\",\"message\":\"service is busy\"}\n";
constexpr std::string_view kInternalWorkerPayload = "{\"ok\":false,\"error\":\"internal\",\"message\":\"request handler failed\"}";

std::string make_errno_message(std::string_view context, int error)
{
    return std::string(context) + ": " + std::strerror(error);
}

std::string make_filesystem_message(std::string_view context, const std::error_code& error)
{
    return std::string(context) + ": " + error.message();
}

void set_non_blocking(int fd, std::string_view context)
{
    const int current_flags = ::fcntl(fd, F_GETFL, 0);
    if (current_flags < 0) {
        throw InternalError(InternalErrorCode::internal, make_errno_message(context, errno));
    }

    if ((current_flags & O_NONBLOCK) != 0) {
        return;
    }

    if (::fcntl(fd, F_SETFL, current_flags | O_NONBLOCK) != 0) {
        throw InternalError(InternalErrorCode::internal, make_errno_message(context, errno));
    }
}

std::size_t resolve_worker_count()
{
    const unsigned int hardware_threads = std::thread::hardware_concurrency();
    if (hardware_threads == 0) {
        return 1;
    }

    return std::max<std::size_t>(1, std::min<std::size_t>(hardware_threads, kServiceMaxWorkers));
}

std::size_t resolve_max_client_connections()
{
    const char* configured_max_clients = std::getenv(kServiceMaxClientsEnv);
    if (configured_max_clients == nullptr || configured_max_clients[0] == '\0') {
        return kServiceMaxClients;
    }

    char* parse_end = nullptr;
    errno = 0;
    const unsigned long long parsed_value = std::strtoull(configured_max_clients, &parse_end, 10);
    if (errno != 0 || parse_end == configured_max_clients || (parse_end != nullptr && *parse_end != '\0') || parsed_value == 0
        || parsed_value > kServiceMaxClientsUpperBound) {
        Logger::instance().error("invalid CALC_SERVICE_MAX_CLIENTS value; using default");
        return kServiceMaxClients;
    }

    return static_cast<std::size_t>(parsed_value);
}

// SocketListener wraps the listening socket
class SocketListener final {
public:
    explicit SocketListener(const std::filesystem::path& socket_path);
    ~SocketListener() = default;

    SocketListener(const SocketListener&) = delete;
    SocketListener& operator=(const SocketListener&) = delete;

    int fd() const { return server_fd_.get(); }

private:
    void prepare_socket_path();
    int open_server_socket();

    std::filesystem::path socket_path_;
    ScopedFd server_fd_;
};

SocketListener::SocketListener(const std::filesystem::path& socket_path)
    : socket_path_(socket_path)
    , server_fd_(open_server_socket())
{
}

void SocketListener::prepare_socket_path()
{
    std::error_code exists_error;
    const bool socket_exists = std::filesystem::exists(socket_path_, exists_error);
    if (exists_error) {
        throw InternalError(InternalErrorCode::internal, make_filesystem_message("failed to inspect service socket path", exists_error));
    }
    if (!socket_exists) {
        return;
    }

    std::error_code status_error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(socket_path_, status_error);
    if (status_error) {
        throw InternalError(InternalErrorCode::internal, make_filesystem_message("failed to inspect service socket status", status_error));
    }
    if (!std::filesystem::is_socket(status)) {
        throw InputError(InputErrorCode::usage, "Socket path exists and is not a socket: " + socket_path_.string());
    }

    std::error_code remove_error;
    (void)std::filesystem::remove(socket_path_, remove_error);
    if (remove_error) {
        throw InternalError(InternalErrorCode::internal, make_filesystem_message("failed to remove existing service socket", remove_error));
    }
}

int SocketListener::open_server_socket()
{
    prepare_socket_path();

    const std::string socket_path_text = socket_path_.string();
    sockaddr_un address {};
    if (socket_path_text.size() >= sizeof(address.sun_path)) {
        throw InputError(InputErrorCode::usage, "Socket path is too long: " + socket_path_text);
    }

    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, socket_path_text.data(), socket_path_text.size());

    ScopedFd server_fd(::socket(AF_UNIX, SOCK_STREAM, 0));
    if (!server_fd.valid()) {
        throw InternalError(InternalErrorCode::internal, make_errno_message("failed to create service socket", errno));
    }

    set_non_blocking(server_fd.get(), "failed to set service listener socket to non-blocking mode");

    if (::bind(server_fd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        throw InternalError(InternalErrorCode::internal, make_errno_message("failed to bind service socket", errno));
    }
    if (::listen(server_fd.get(), kServiceListenBacklog) != 0) {
        throw InternalError(InternalErrorCode::internal, make_errno_message("failed to listen on service socket", errno));
    }

    return server_fd.release();
}

// ClientSessionManager owns and manages all client sessions
class ClientSessionManager final {
public:
    ClientSessionManager(std::size_t max_clients);

    bool add_client(ScopedFd client_fd);
    void remove_closed();
    void remove_failed(const std::vector<std::size_t>& indices);
    void mark_all_for_shutdown();
    bool all_drained() const;

    std::vector<ClientSession>& clients() { return clients_; }
    const std::vector<ClientSession>& clients() const { return clients_; }

    ClientSession* find_client_by_id(std::uint64_t id);

    // Must be called before find_client_by_id when dirty
    void rebuild_index_if_needed();

private:
    void rebuild_index();
    void remove_at(const std::vector<std::size_t>& indices);

    std::size_t max_clients_;
    std::uint64_t next_client_id_ = 1;
    std::vector<ClientSession> clients_;
    std::unordered_map<std::uint64_t, std::size_t> client_index_by_id_;
    bool index_dirty_ = true;
};

ClientSessionManager::ClientSessionManager(std::size_t max_clients)
    : max_clients_(max_clients)
{
    clients_.reserve(max_clients);
}

bool ClientSessionManager::add_client(ScopedFd client_fd)
{
    if (clients_.size() >= max_clients_) {
        // Send busy response and disconnect
        try {
            (void)::send(client_fd.get(), kBusyResponse.data(), kBusyResponse.size(), MSG_NOSIGNAL);
        } catch (...) {
        }
        return false;
    }

    clients_.emplace_back(next_client_id_++, std::move(client_fd));
    index_dirty_ = true;
    return true;
}

void ClientSessionManager::rebuild_index()
{
    client_index_by_id_.clear();
    client_index_by_id_.reserve(clients_.size());

    for (std::size_t index = 0; index < clients_.size(); ++index) {
        client_index_by_id_.insert_or_assign(clients_[index].id(), index);
    }
    index_dirty_ = false;
}

void ClientSessionManager::rebuild_index_if_needed()
{
    if (index_dirty_) {
        rebuild_index();
    }
}

ClientSession* ClientSessionManager::find_client_by_id(std::uint64_t id)
{
    auto it = client_index_by_id_.find(id);
    if (it == client_index_by_id_.end() || it->second >= clients_.size()) {
        return nullptr;
    }
    return &clients_[it->second];
}

void ClientSessionManager::remove_at(const std::vector<std::size_t>& indices)
{
    for (auto it = indices.rbegin(); it != indices.rend(); ++it) {
        const std::size_t index = *it;
        if (index >= clients_.size()) {
            continue;
        }
        if (index + 1 != clients_.size()) {
            clients_[index] = std::move(clients_.back());
        }
        clients_.pop_back();
    }
    if (!indices.empty()) {
        index_dirty_ = true;
    }
}

void ClientSessionManager::remove_closed()
{
    std::vector<std::size_t> to_remove;
    to_remove.reserve(clients_.size());

    for (std::size_t index = 0; index < clients_.size(); ++index) {
        if (clients_[index].should_close()) {
            to_remove.push_back(index);
        }
    }

    remove_at(to_remove);
}

void ClientSessionManager::remove_failed(const std::vector<std::size_t>& indices)
{
    remove_at(indices);
}

void ClientSessionManager::mark_all_for_shutdown()
{
    for (ClientSession& client : clients_) {
        client.mark_for_close();
    }
}

bool ClientSessionManager::all_drained() const
{
    return clients_.empty();
}

void serve_clients_impl(
    const SocketListener& listener,
    const std::atomic<bool>& stop_requested,
    const ServiceSocketServer::RequestHandler& request_handler)
{
    const std::size_t max_clients = resolve_max_client_connections();

    ClientSessionManager manager(max_clients);
    std::vector<pollfd> poll_set;
    poll_set.reserve(2 + max_clients);

    RequestExecutionPool execution_pool(
        RequestExecutionPool::RequestHandler(request_handler),
        resolve_worker_count(),
        kServiceTaskQueueCapacity,
        std::string(kInternalWorkerPayload));

    bool shutdown_drain_started = false;
    std::chrono::steady_clock::time_point shutdown_drain_deadline = std::chrono::steady_clock::time_point::max();

    while (true) {
        manager.rebuild_index_if_needed();

        // Drain completed worker results
        {
            std::vector<ExecutionResult> completed_results = execution_pool.drain_results();
            for (ExecutionResult& result : completed_results) {
                ClientSession* client = manager.find_client_by_id(result.client_id);
                if (client != nullptr) {
                    client->enqueue_result(std::move(result));
                }
            }
        }

        // Remove closed clients
        manager.remove_closed();

        // Check for shutdown signal
        if (!shutdown_drain_started && stop_requested.load(std::memory_order_relaxed)) {
            shutdown_drain_started = true;
            shutdown_drain_deadline = std::chrono::steady_clock::now() + kServiceShutdownDrainTimeout;
            manager.mark_all_for_shutdown();
        }

        // Check if shutdown is complete
        if (shutdown_drain_started) {
            if (manager.all_drained()) {
                break;
            }
            if (std::chrono::steady_clock::now() >= shutdown_drain_deadline) {
                Logger::instance().error("service shutdown drain timeout reached; closing remaining client connections");
                break;
            }
        }

        // Rebuild poll set with listener, clients, and eventfd
        poll_set.clear();
        if (!shutdown_drain_started) {
            poll_set.push_back(pollfd { listener.fd(), POLLIN, 0 });
        }
        if (execution_pool.eventfd() >= 0) {
            poll_set.push_back(pollfd { execution_pool.eventfd(), POLLIN, 0 });
        }
        for (ClientSession& client : manager.clients()) {
            short events = POLLIN;
            if (!client.pending_response_data_.empty()) {
                events = static_cast<short>(events | POLLOUT);
            }
            poll_set.push_back(pollfd { client.fd(), events, 0 });
        }

        if (poll_set.empty()) {
            continue;
        }

        // Poll for events
        const int poll_result = ::poll(poll_set.data(), poll_set.size(), static_cast<int>(kServicePollTimeout.count()));
        if (poll_result < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw InternalError(InternalErrorCode::internal, make_errno_message("service listener poll failed", errno));
        }
        if (poll_result == 0) {
            continue;
        }

        // Process poll results
        std::size_t poll_index = 0;

        // Handle listener accept (if not in shutdown)
        if (!shutdown_drain_started && poll_index < poll_set.size() && poll_set[poll_index].fd == listener.fd()) {
            const short revents = poll_set[poll_index].revents;
            if ((revents & (POLLERR | POLLNVAL)) != 0) {
                throw InternalError(InternalErrorCode::internal, "service listener reported an error");
            }
            if ((revents & POLLIN) != 0) {
                while (true) {
                    ScopedFd client_fd(::accept(listener.fd(), nullptr, nullptr));
                    if (!client_fd.valid()) {
                        if (errno == EINTR) {
                            continue;
                        }
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;
                        }
                        throw InternalError(InternalErrorCode::internal, make_errno_message("failed to accept service client", errno));
                    }

                    set_non_blocking(client_fd.get(), "failed to set service client socket to non-blocking mode");
                    manager.add_client(std::move(client_fd));
                }
            }
            ++poll_index;
        }

        // Handle eventfd wakeup (if present)
        if (poll_index < poll_set.size() && poll_set[poll_index].fd == execution_pool.eventfd()) {
            const short revents = poll_set[poll_index].revents;
            if ((revents & POLLIN) != 0) {
                // Clear the eventfd counter
                std::uint64_t counter = 0;
                (void)::read(execution_pool.eventfd(), &counter, sizeof(counter));
            }
            ++poll_index;
        }

        // Process client I/O
        std::vector<std::size_t> clients_to_remove;
        for (std::size_t client_index = 0; client_index < manager.clients().size(); ++client_index) {
            if (poll_index >= poll_set.size()) {
                break;
            }

            ClientSession& client = manager.clients()[client_index];
            const short revents = poll_set[poll_index].revents;
            ++poll_index;

            if (revents == 0) {
                continue;
            }

            // Handle client read/errors
            bool client_ok = true;
            if ((revents & POLLNVAL) != 0) {
                client_ok = false;
            } else if (!client.close_after_write_ && (revents & (POLLIN | POLLHUP)) != 0) {
                try {
                    if (!client.receive_requests(execution_pool)) {
                        client_ok = false;
                    }
                } catch (...) {
                    client_ok = false;
                }
            } else if ((revents & POLLERR) != 0 && client.pending_response_data_.empty()) {
                client_ok = false;
            }

            // Handle client write
            if (client_ok && ((revents & POLLOUT) != 0 || !client.pending_response_data_.empty())) {
                try {
                    if (!client.flush_pending_writes()) {
                        client_ok = false;
                    }
                } catch (...) {
                    client_ok = false;
                }
            }

            // Handle POLLHUP after write attempt
            if (client_ok && (revents & POLLHUP) != 0 && !client.close_after_write_ && client.pending_response_data_.empty()) {
                client_ok = false;
            }

            if (!client_ok) {
                clients_to_remove.push_back(client_index);
            }
        }

        // Remove clients that failed I/O
        manager.remove_failed(clients_to_remove);
    }

    // Drain phase
    execution_pool.stop();
    manager.rebuild_index_if_needed();

    {
        std::vector<ExecutionResult> completed_results = execution_pool.drain_results();
        for (ExecutionResult& result : completed_results) {
            ClientSession* client = manager.find_client_by_id(result.client_id);
            if (client != nullptr) {
                client->enqueue_result(std::move(result));
            }
        }
    }

    manager.remove_closed();

    // Flush any remaining responses
    for (ClientSession& client : manager.clients()) {
        try {
            (void)client.flush_pending_writes();
        } catch (...) {
            client.mark_for_close();
        }
    }
    manager.remove_closed();
}

} // namespace

ServiceSocketServer::ServiceSocketServer(std::filesystem::path socket_path)
    : socket_path_(std::move(socket_path))
{
}

void ServiceSocketServer::serve(const std::atomic<bool>& stop_requested, const RequestHandler& request_handler) const
{
    if (!request_handler) {
        throw InternalError(InternalErrorCode::internal, "service request handler is not set");
    }

    // Initialize logger once in a normal code path so catch blocks in I/O paths
    // do not trigger first-time singleton construction.
    (void)Logger::instance();

    SocketPathGuard socket_path_guard(socket_path_);
    SocketListener listener(socket_path_);

    serve_clients_impl(listener, stop_requested, request_handler);
}

} // namespace calc
