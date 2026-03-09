#pragma once

#include <cstddef>

namespace calc {

// Maximum simultaneously connected clients accepted by service socket server.
inline constexpr std::size_t kServiceMaxClients = 64;
inline constexpr std::size_t kServiceMaxClientsUpperBound = 4096;
inline constexpr const char* kServiceMaxClientsEnv = "CALC_SERVICE_MAX_CLIENTS";

} // namespace calc
