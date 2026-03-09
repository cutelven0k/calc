#include <client_session_manager.h>

#include <algorithm>
#include <cassert>
#include <sys/socket.h>

namespace calc {

ClientSessionManager::ClientSessionManager(std::size_t max_clients)
    : max_clients_(max_clients)
{
    clients_.reserve(max_clients);
}

bool ClientSessionManager::add_client(ScopedFd client_fd)
{
    if (clients_.size() >= max_clients_) {
        (void)::send(client_fd.get(), kBusyResponse.data(), kBusyResponse.size(),
            MSG_NOSIGNAL);
        return false;
    }

    clients_.emplace_back(next_client_id_++, std::move(client_fd));
    index_dirty_ = true;
    return true;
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

void ClientSessionManager::remove_failed(
    const std::vector<std::size_t>& indices)
{
    remove_at(indices);
}

void ClientSessionManager::mark_all_for_shutdown()
{
    for (ClientSession& client : clients_) {
        client.mark_for_close();
    }
}

bool ClientSessionManager::all_drained() const { return clients_.empty(); }

std::vector<ClientSession>& ClientSessionManager::clients() { return clients_; }

const std::vector<ClientSession>& ClientSessionManager::clients() const
{
    return clients_;
}

ClientSession* ClientSessionManager::find_client_by_id(std::uint64_t id)
{
    auto it = client_index_by_id_.find(id);
    if (it == client_index_by_id_.end() || it->second >= clients_.size()) {
        return nullptr;
    }
    return &clients_[it->second];
}

void ClientSessionManager::rebuild_index_if_needed()
{
    if (index_dirty_) {
        rebuild_index();
    }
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

void ClientSessionManager::remove_at(const std::vector<std::size_t>& indices)
{
    assert(std::is_sorted(indices.begin(), indices.end()));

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

} // namespace calc
