#pragma once
#ifndef CALC_CLIENT_SESSION_MANAGER_H
#define CALC_CLIENT_SESSION_MANAGER_H

#include <client_session.h>

#include <calc/scoped_fd.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace calc {

class ClientSessionManager final {
public:
  explicit ClientSessionManager(std::size_t max_clients);

  bool add_client(ScopedFd client_fd);
  void remove_closed();
  void remove_failed(const std::vector<std::size_t> &indices);
  void mark_all_for_shutdown();
  bool all_drained() const;

  std::vector<ClientSession> &clients();
  const std::vector<ClientSession> &clients() const;

  ClientSession *find_client_by_id(std::uint64_t id);
  void rebuild_index_if_needed();

private:
  static constexpr std::string_view kBusyResponse =
      "{\"ok\":false,\"error\":\"busy\",\"message\":\"service is busy\"}\n";

  void rebuild_index();
  void remove_at(const std::vector<std::size_t> &indices);

  std::size_t max_clients_;
  std::uint64_t next_client_id_ = 1;
  std::vector<ClientSession> clients_;
  std::unordered_map<std::uint64_t, std::size_t> client_index_by_id_;
  bool index_dirty_ = true;
};

} // namespace calc

#endif // CALC_CLIENT_SESSION_MANAGER_H
