#include <calc/service_socket_server.h>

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
#include <thread>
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
constexpr std::size_t kServiceReadChunk = 4096;
constexpr std::size_t kServiceTaskQueueCapacity = 512;
constexpr std::size_t kServiceMaxWorkers = 8;

constexpr std::string_view kServiceBusyPayload =
    "{\"ok\":false,\"error\":\"busy\",\"message\":\"service is busy\"}";
constexpr std::string_view kServiceBusyPayloadLine =
    "{\"ok\":false,\"error\":\"busy\",\"message\":\"service is busy\"}\n";
constexpr std::string_view kServiceInternalWorkerPayload =
    "{\"ok\":false,\"error\":\"internal\",\"message\":\"request handler failed\"}";

struct ClientSession final {
    std::uint64_t id = 0;
    ScopedFd fd;
    std::string pending_request_data;
    std::string pending_response_data;
    std::size_t pending_response_offset = 0;
    bool close_after_write = false;

    std::uint64_t next_request_sequence = 0;
    std::uint64_t next_response_sequence = 0;
    std::size_t in_flight_requests = 0;
    std::unordered_map<std::uint64_t, std::string> completed_responses;
};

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

struct WriteAttempt final {
    bool complete = false;
    bool wrote_any = false;
};

WriteAttempt write_socket_payload(int fd, std::string_view payload)
{
    std::size_t written_total = 0;
    while (written_total < payload.size()) {
        const ssize_t written = ::send(fd, payload.data() + written_total, payload.size() - written_total, MSG_NOSIGNAL);
        if (written > 0) {
            written_total += static_cast<std::size_t>(written);
            continue;
        }
        if (written == 0) {
            return WriteAttempt { false, written_total > 0 };
        }

        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        if (error == EAGAIN || error == EWOULDBLOCK) {
            return WriteAttempt { false, written_total > 0 };
        }
        if (error == EPIPE || error == ECONNRESET) {
            return WriteAttempt { false, written_total > 0 };
        }
        throw InternalError(InternalErrorCode::internal, make_errno_message("failed to write service response", error));
    }

    return WriteAttempt { true, written_total > 0 };
}

void queue_response_line(ClientSession& client, std::string_view response_json)
{
    client.pending_response_data.append(response_json.data(), response_json.size());
    client.pending_response_data.push_back('\n');
}

void queue_completed_responses_in_order(ClientSession& client);

void queue_completed_response(ClientSession& client, std::uint64_t sequence, std::string response_json)
{
    client.completed_responses.insert_or_assign(sequence, std::move(response_json));
    queue_completed_responses_in_order(client);
}

void queue_completed_responses_in_order(ClientSession& client)
{
    while (true) {
        auto it = client.completed_responses.find(client.next_response_sequence);
        if (it == client.completed_responses.end()) {
            return;
        }

        queue_response_line(client, it->second);
        client.completed_responses.erase(it);
        ++client.next_response_sequence;
    }
}

bool flush_pending_responses(ClientSession& client)
{
    while (client.pending_response_offset < client.pending_response_data.size()) {
        const ssize_t written = ::send(
            client.fd.get(),
            client.pending_response_data.data() + client.pending_response_offset,
            client.pending_response_data.size() - client.pending_response_offset,
            MSG_NOSIGNAL);

        if (written > 0) {
            client.pending_response_offset += static_cast<std::size_t>(written);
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

    if (client.pending_response_offset == client.pending_response_data.size()) {
        client.pending_response_data.clear();
        client.pending_response_offset = 0;
    }

    return true;
}

bool should_close_client(const ClientSession& client)
{
    return client.close_after_write && client.pending_response_data.empty() && client.in_flight_requests == 0 && client.completed_responses.empty();
}

using ClientIndexById = std::unordered_map<std::uint64_t, std::size_t>;

void rebuild_client_index(const std::vector<ClientSession>& clients, ClientIndexById& client_index_by_id)
{
    client_index_by_id.clear();
    client_index_by_id.reserve(clients.size());

    for (std::size_t index = 0; index < clients.size(); ++index) {
        client_index_by_id.insert_or_assign(clients[index].id, index);
    }
}

void reject_client_as_busy(int client_fd)
{
    try {
        const WriteAttempt write_attempt = write_socket_payload(client_fd, kServiceBusyPayloadLine);
        if (write_attempt.complete) {
            return;
        }

        if (write_attempt.wrote_any) {
            Logger::instance().error("busy response partially delivered to overflow client");
        } else {
            Logger::instance().error("busy response was not delivered to overflow client");
        }
    } catch (const std::exception& error) {
        Logger::instance().error("overflow busy response failed");
        Logger::instance().error(error.what());
    } catch (...) {
        Logger::instance().error("failed to deliver busy response to overflow client: unknown exception");
    }
}

void queue_busy_response(ClientSession& client, std::uint64_t sequence)
{
    queue_completed_response(client, sequence, std::string(kServiceBusyPayload));
}

void dispatch_result_to_client(ClientSession& client, ExecutionResult result)
{
    if (client.in_flight_requests > 0) {
        --client.in_flight_requests;
    }

    queue_completed_response(client, result.sequence, std::move(result.response_json));
}

void drain_worker_results(std::vector<ClientSession>& clients, const ClientIndexById& client_index_by_id, RequestExecutionPool& execution_pool)
{
    std::vector<ExecutionResult> completed_results = execution_pool.drain_results();
    for (ExecutionResult& result : completed_results) {
        const auto client_index = client_index_by_id.find(result.client_id);
        if (client_index == client_index_by_id.end() || client_index->second >= clients.size()) {
            continue;
        }

        dispatch_result_to_client(clients[client_index->second], std::move(result));
    }
}

void dispatch_request_line(ClientSession& client, std::string request_line, RequestExecutionPool& execution_pool)
{
    const std::uint64_t sequence = client.next_request_sequence;
    ++client.next_request_sequence;

    ExecutionTask task;
    task.client_id = client.id;
    task.sequence = sequence;
    task.request_line = std::move(request_line);

    if (!execution_pool.submit(std::move(task))) {
        queue_busy_response(client, sequence);
        return;
    }

    ++client.in_flight_requests;
}

void dispatch_complete_request_lines(ClientSession& client, RequestExecutionPool& execution_pool)
{
    while (true) {
        const std::size_t new_line = client.pending_request_data.find('\n');
        if (new_line == std::string::npos) {
            return;
        }

        std::string request_line = client.pending_request_data.substr(0, new_line);
        client.pending_request_data.erase(0, new_line + 1);
        if (!request_line.empty() && request_line.back() == '\r') {
            request_line.pop_back();
        }

        dispatch_request_line(client, std::move(request_line), execution_pool);
    }
}

bool receive_client_requests(ClientSession& client, RequestExecutionPool& execution_pool)
{
    std::array<char, kServiceReadChunk> read_buffer {};

    while (true) {
        const ssize_t read_size = ::recv(client.fd.get(), read_buffer.data(), read_buffer.size(), 0);
        if (read_size > 0) {
            client.pending_request_data.append(read_buffer.data(), static_cast<std::size_t>(read_size));
            dispatch_complete_request_lines(client, execution_pool);
            continue;
        }

        if (read_size == 0) {
            if (!client.pending_request_data.empty()) {
                std::string trailing_request = std::move(client.pending_request_data);
                client.pending_request_data.clear();
                if (!trailing_request.empty() && trailing_request.back() == '\r') {
                    trailing_request.pop_back();
                }
                dispatch_request_line(client, std::move(trailing_request), execution_pool);
            }

            client.close_after_write = true;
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

bool process_client_io(ClientSession& client, short revents, RequestExecutionPool& execution_pool)
{
    if ((revents & POLLNVAL) != 0) {
        return false;
    }

    if (!client.close_after_write && (revents & (POLLIN | POLLHUP)) != 0) {
        if (!receive_client_requests(client, execution_pool)) {
            return false;
        }
    } else if ((revents & POLLERR) != 0 && client.pending_response_data.empty()) {
        return false;
    }

    if ((revents & POLLOUT) != 0 || !client.pending_response_data.empty()) {
        if (!flush_pending_responses(client)) {
            return false;
        }
    }

    if ((revents & POLLHUP) != 0 && !client.close_after_write && client.pending_response_data.empty()) {
        return false;
    }

    return true;
}

void remove_closed_clients(std::vector<ClientSession>& clients)
{
    std::vector<std::size_t> to_remove;
    to_remove.reserve(clients.size());

    for (std::size_t index = 0; index < clients.size(); ++index) {
        if (should_close_client(clients[index])) {
            to_remove.push_back(index);
        }
    }

    for (auto it = to_remove.rbegin(); it != to_remove.rend(); ++it) {
        const std::size_t index = *it;
        if (index >= clients.size()) {
            continue;
        }

        if (index + 1 != clients.size()) {
            clients[index] = std::move(clients.back());
        }
        clients.pop_back();
    }
}

void mark_clients_for_shutdown_drain(std::vector<ClientSession>& clients)
{
    for (ClientSession& client : clients) {
        client.close_after_write = true;
    }
}

void accept_ready_clients(int server_fd, std::uint64_t& next_client_id, std::vector<ClientSession>& clients, std::size_t max_clients)
{
    while (true) {
        ScopedFd client_fd(::accept(server_fd, nullptr, nullptr));
        if (!client_fd.valid()) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return;
            }
            throw InternalError(InternalErrorCode::internal, make_errno_message("failed to accept service client", errno));
        }

        if (clients.size() >= max_clients) {
            reject_client_as_busy(client_fd.get());
            continue;
        }

        set_non_blocking(client_fd.get(), "failed to set service client socket to non-blocking mode");

        ClientSession session;
        session.id = next_client_id;
        ++next_client_id;
        session.fd = std::move(client_fd);
        session.pending_request_data.reserve(kServiceReadChunk);
        session.pending_response_data.reserve(kServiceReadChunk);
        clients.emplace_back(std::move(session));
    }
}

void rebuild_poll_set(int server_fd, const std::vector<ClientSession>& clients, bool poll_listener, std::vector<pollfd>& poll_set)
{
    poll_set.clear();
    poll_set.reserve((poll_listener ? 1U : 0U) + clients.size());

    if (poll_listener) {
        poll_set.push_back(pollfd { server_fd, POLLIN, 0 });
    }
    for (const ClientSession& client : clients) {
        short events = POLLIN;
        if (!client.pending_response_data.empty()) {
            events = static_cast<short>(events | POLLOUT);
        }
        poll_set.push_back(pollfd { client.fd.get(), events, 0 });
    }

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

    prepare_socket_path();

    SocketPathGuard socket_path_guard(socket_path_);
    ScopedFd server_fd(open_server_socket());
    serve_clients(server_fd.get(), stop_requested, request_handler);
}

void ServiceSocketServer::prepare_socket_path() const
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

int ServiceSocketServer::open_server_socket() const
{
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

void ServiceSocketServer::serve_clients(
    int server_fd,
    const std::atomic<bool>& stop_requested,
    const RequestHandler& request_handler) const
{
    const std::size_t max_clients = resolve_max_client_connections();

    std::vector<ClientSession> clients;
    clients.reserve(max_clients);
    ClientIndexById client_index_by_id;
    client_index_by_id.reserve(max_clients);
    std::vector<pollfd> poll_set;
    poll_set.reserve(1 + max_clients);

    RequestExecutionPool execution_pool(
        RequestExecutionPool::RequestHandler(request_handler),
        resolve_worker_count(),
        kServiceTaskQueueCapacity,
        std::string(kServiceInternalWorkerPayload));
    std::uint64_t next_client_id = 1;
    bool shutdown_drain_started = false;
    std::chrono::steady_clock::time_point shutdown_drain_deadline = std::chrono::steady_clock::time_point::max();

    while (true) {
        rebuild_client_index(clients, client_index_by_id);
        drain_worker_results(clients, client_index_by_id, execution_pool);
        remove_closed_clients(clients);

        if (!shutdown_drain_started && stop_requested.load(std::memory_order_relaxed)) {
            shutdown_drain_started = true;
            shutdown_drain_deadline = std::chrono::steady_clock::now() + kServiceShutdownDrainTimeout;
            mark_clients_for_shutdown_drain(clients);
        }

        if (shutdown_drain_started) {
            if (clients.empty()) {
                break;
            }
            if (std::chrono::steady_clock::now() >= shutdown_drain_deadline) {
                Logger::instance().error("service shutdown drain timeout reached; closing remaining client connections");
                break;
            }
        }

        rebuild_poll_set(server_fd, clients, !shutdown_drain_started, poll_set);
        if (poll_set.empty()) {
            continue;
        }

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

        std::size_t client_poll_offset = 0;
        if (!shutdown_drain_started) {
            const short listener_revents = poll_set[0].revents;
            if ((listener_revents & (POLLERR | POLLNVAL)) != 0) {
                throw InternalError(InternalErrorCode::internal, "service listener reported an error");
            }
            if ((listener_revents & POLLIN) != 0) {
                accept_ready_clients(server_fd, next_client_id, clients, max_clients);
            }
            client_poll_offset = 1;
        }

        std::vector<std::size_t> to_remove;
        to_remove.reserve(clients.size());

        for (std::size_t index = 0; index < clients.size(); ++index) {
            const std::size_t poll_index = index + client_poll_offset;
            if (poll_index >= poll_set.size()) {
                break;
            }

            const short revents = poll_set[poll_index].revents;
            if (revents == 0) {
                continue;
            }

            if (!process_client_io(clients[index], revents, execution_pool)) {
                to_remove.push_back(index);
            }
        }

        for (auto it = to_remove.rbegin(); it != to_remove.rend(); ++it) {
            const std::size_t index = *it;
            if (index >= clients.size()) {
                continue;
            }
            if (index + 1 != clients.size()) {
                clients[index] = std::move(clients.back());
            }
            clients.pop_back();
        }
    }

    execution_pool.stop();
    rebuild_client_index(clients, client_index_by_id);
    drain_worker_results(clients, client_index_by_id, execution_pool);
    remove_closed_clients(clients);

    for (ClientSession& client : clients) {
        if (!flush_pending_responses(client)) {
            client.close_after_write = true;
        }
    }
    remove_closed_clients(clients);
}

} // namespace calc
