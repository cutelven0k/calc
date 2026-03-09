#include <helpers.h>
#include <service_helpers.h>

#include <cstdint>
#include <future>
#include <string>
#include <thread>
#include <vector>

using calc::ScopedFd;

namespace {

constexpr std::size_t kDefaultServiceMaxClients = 64;
constexpr char kServiceMaxClientsEnv[] = "CALC_SERVICE_MAX_CLIENTS";

} // namespace

TEST_F(ServiceTest, HandlesNdjsonRequestsAndKeepsConnectionAliveAfterErrors) {
  ScopedFd client = connect_to_service_socket(service().socket_path());
  std::string client_read_buffer;

  send_socket_payload(client.get(), R"({"op":"add","a":2,"b":3})"
                                    "\n");
  const nlohmann::json first = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(first.at("ok").get<bool>());
  ASSERT_TRUE(first.contains("result"));
  EXPECT_EQ(first.at("result").get<std::int64_t>(), 5);

  send_socket_payload(client.get(), R"({"op":"add","a":2)"
                                    "\n");
  const nlohmann::json second = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(2)));
  ASSERT_FALSE(second.at("ok").get<bool>());
  EXPECT_EQ(second.at("error").get<std::string>(), "json");
  ASSERT_TRUE(second.contains("message"));
  EXPECT_FALSE(second.at("message").get<std::string>().empty());

  send_socket_payload(client.get(), R"({"op":"fact","a":5})"
                                    "\n");
  const nlohmann::json third = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(third.at("ok").get<bool>());
  ASSERT_TRUE(third.contains("result"));
  if (third.at("result").is_number_unsigned()) {
    EXPECT_EQ(third.at("result").get<std::uint64_t>(), 120ULL);
  } else {
    EXPECT_EQ(third.at("result").get<std::int64_t>(), 120);
  }

  EXPECT_EQ(service().stop(), 0);
}

TEST_F(ServiceTest, AcceptsSequentialClientConnections) {
  {
    ScopedFd first_client = connect_to_service_socket(service().socket_path());
    std::string first_client_read_buffer;
    send_socket_payload(first_client.get(), R"({"op":"sub","a":9,"b":4})"
                                            "\n");
    const nlohmann::json response = parse_socket_json_line(read_socket_line(
        first_client.get(), first_client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(response.at("ok").get<bool>());
    EXPECT_EQ(response.at("result").get<std::int64_t>(), 5);
  }

  {
    ScopedFd second_client = connect_to_service_socket(service().socket_path());
    std::string second_client_read_buffer;
    send_socket_payload(second_client.get(), R"({"op":"mul","a":7,"b":6})"
                                             "\n");
    const nlohmann::json response = parse_socket_json_line(
        read_socket_line(second_client.get(), second_client_read_buffer,
                         std::chrono::seconds(2)));
    ASSERT_TRUE(response.at("ok").get<bool>());
    EXPECT_EQ(response.at("result").get<std::int64_t>(), 42);
  }

  EXPECT_EQ(service().stop(), 0);
  std::error_code exists_error;
  EXPECT_FALSE(std::filesystem::exists(service().socket_path(), exists_error));
  EXPECT_FALSE(static_cast<bool>(exists_error));
}

TEST_F(ServiceTest, PreservesFifoResponseOrderPerClientConnection) {
  ScopedFd client = connect_to_service_socket(service().socket_path());
  std::string client_read_buffer;

  send_socket_payload(client.get(), R"({"op":"fact","a":20})"
                                    "\n");
  send_socket_payload(client.get(), R"({"op":"add","a":1,"b":2})"
                                    "\n");
  send_socket_payload(client.get(), R"({"op":"pow","a":2,"b":10})"
                                    "\n");
  send_socket_payload(client.get(), R"({"op":"sub","a":10,"b":4})"
                                    "\n");

  const nlohmann::json first = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(first.at("ok").get<bool>());
  ASSERT_TRUE(first.contains("result"));
  if (first.at("result").is_number_unsigned()) {
    EXPECT_EQ(first.at("result").get<std::uint64_t>(), 2432902008176640000ULL);
  } else {
    EXPECT_EQ(first.at("result").get<std::int64_t>(),
static_cast<std::int64_t>(2432902008176640000ULL));
  }

  const nlohmann::json second = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(second.at("ok").get<bool>());
  EXPECT_EQ(second.at("result").get<std::int64_t>(), 3);

  const nlohmann::json third = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(third.at("ok").get<bool>());
  EXPECT_EQ(third.at("result").get<std::int64_t>(), 1024);

  const nlohmann::json fourth = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(fourth.at("ok").get<bool>());
  EXPECT_EQ(fourth.at("result").get<std::int64_t>(), 6);

  EXPECT_EQ(service().stop(), 0);
}

TEST_F(ServiceTest, PreservesRequestIsolationForInterleavedClients) {
  ScopedFd first_client = connect_to_service_socket(service().socket_path());
  ScopedFd second_client = connect_to_service_socket(service().socket_path());
  std::string first_read_buffer;
  std::string second_read_buffer;

  send_socket_payload(first_client.get(), R"({"op":"add","a":1,"b":2})"
                                          "\n");
  send_socket_payload(second_client.get(), R"({"op":"mul","a":3,"b":4})"
                                           "\n");
  send_socket_payload(first_client.get(), R"({"op":"pow","a":2,"b":8})"
                                          "\n");
  send_socket_payload(second_client.get(), R"({"op":"sub","a":10,"b":7})"
                                           "\n");

  const nlohmann::json first_client_first =
      parse_socket_json_line(read_socket_line(
          first_client.get(), first_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(first_client_first.at("ok").get<bool>());
  EXPECT_EQ(first_client_first.at("result").get<std::int64_t>(), 3);

  const nlohmann::json second_client_first =
      parse_socket_json_line(read_socket_line(
          second_client.get(), second_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(second_client_first.at("ok").get<bool>());
  EXPECT_EQ(second_client_first.at("result").get<std::int64_t>(), 12);

  const nlohmann::json first_client_second =
      parse_socket_json_line(read_socket_line(
          first_client.get(), first_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(first_client_second.at("ok").get<bool>());
  EXPECT_EQ(first_client_second.at("result").get<std::int64_t>(), 256);

  const nlohmann::json second_client_second =
      parse_socket_json_line(read_socket_line(
          second_client.get(), second_read_buffer, std::chrono::seconds(2)));
  ASSERT_TRUE(second_client_second.at("ok").get<bool>());
  EXPECT_EQ(second_client_second.at("result").get<std::int64_t>(), 3);

  EXPECT_EQ(service().stop(), 0);
}

TEST_F(ServiceTest, HandlesSixtyFourConcurrentClients) {
  constexpr int kConcurrentClients =
      static_cast<int>(kDefaultServiceMaxClients);

  std::vector<std::thread> workers;
  workers.reserve(kConcurrentClients);

  std::vector<std::string> worker_errors(kConcurrentClients);
  std::vector<std::int64_t> worker_results(kConcurrentClients, 0);

  for (int index = 0; index < kConcurrentClients; ++index) {
    workers.emplace_back([&, index]() {
      try {
        ScopedFd client = connect_to_service_socket(service().socket_path());
        std::string client_read_buffer;

        const std::int64_t a = static_cast<std::int64_t>(index + 1);
        const std::int64_t b = static_cast<std::int64_t>((index + 1) * 3);
        send_socket_payload(client.get(), make_json("add", a, b) + "\n");

        const nlohmann::json response = parse_socket_json_line(read_socket_line(
            client.get(), client_read_buffer, std::chrono::seconds(2)));
        if (!response.at("ok").get<bool>()) {
          worker_errors[index] = response.dump();
          return;
        }
        worker_results[index] = response.at("result").get<std::int64_t>();
      } catch (const std::exception &error) {
        worker_errors[index] = error.what();
      } catch (...) {
        worker_errors[index] = "unknown exception";
      }
    });
  }

  for (std::thread &worker : workers) {
    worker.join();
  }

  for (int index = 0; index < kConcurrentClients; ++index) {
    EXPECT_TRUE(worker_errors[index].empty())
        << "client " << index << " failed: " << worker_errors[index];
    if (worker_errors[index].empty()) {
      const std::int64_t a = static_cast<std::int64_t>(index + 1);
      const std::int64_t b = static_cast<std::int64_t>((index + 1) * 3);
      EXPECT_EQ(worker_results[index], a + b) << "client " << index;
    }
  }

  EXPECT_EQ(service().stop(), 0);
}

TEST(ServiceModeTests,
     HandlesTwoHundredFiftySixConcurrentClientsWhenLimitRaised) {
  if (service_runner_unsupported_under_tsan()) {
    GTEST_SKIP()
        << "ServiceRunner integration tests are skipped under TSAN because "
           "forked child binaries fail with sanitizer runtime mapping errors.";
  }
  if (!can_bind_unix_service_socket()) {
    GTEST_SKIP()
        << "Unix domain sockets are not available in this test environment.";
  }

  ScopedEnvVar max_clients_guard(kServiceMaxClientsEnv, std::string("256"));
  ServiceRunner service;
  constexpr int kConcurrentClients = 256;

  std::vector<std::thread> workers;
  workers.reserve(kConcurrentClients);

  std::vector<std::string> worker_errors(kConcurrentClients);
  std::vector<std::int64_t> worker_results(kConcurrentClients, 0);

  for (int index = 0; index < kConcurrentClients; ++index) {
    workers.emplace_back([&, index]() {
      try {
        ScopedFd client = connect_to_service_socket(service.socket_path());
        std::string client_read_buffer;

        const std::int64_t a = static_cast<std::int64_t>(index + 1);
        const std::int64_t b = static_cast<std::int64_t>((index + 1) * 2);
        send_socket_payload(client.get(), make_json("add", a, b) + "\n");

        const nlohmann::json response = parse_socket_json_line(read_socket_line(
            client.get(), client_read_buffer, std::chrono::seconds(3)));
        if (!response.at("ok").get<bool>()) {
          worker_errors[index] = response.dump();
          return;
        }
        worker_results[index] = response.at("result").get<std::int64_t>();
      } catch (const std::exception &error) {
        worker_errors[index] = error.what();
      } catch (...) {
        worker_errors[index] = "unknown exception";
      }
    });
  }

  for (std::thread &worker : workers) {
    worker.join();
  }

  for (int index = 0; index < kConcurrentClients; ++index) {
    EXPECT_TRUE(worker_errors[index].empty())
        << "client " << index << " failed: " << worker_errors[index];
    if (worker_errors[index].empty()) {
      const std::int64_t a = static_cast<std::int64_t>(index + 1);
      const std::int64_t b = static_cast<std::int64_t>((index + 1) * 2);
      EXPECT_EQ(worker_results[index], a + b) << "client " << index;
    }
  }

  EXPECT_EQ(service.stop(), 0);
}

TEST_F(ServiceTest, RejectsClientsAboveMaxConcurrentLimit) {
  constexpr std::size_t kMaxClients = kDefaultServiceMaxClients;

  {
    std::vector<ScopedFd> active_clients;
    active_clients.reserve(kMaxClients);
    for (std::size_t index = 0; index < kMaxClients; ++index) {
      active_clients.push_back(
          connect_to_service_socket(service().socket_path()));
    }

    ScopedFd overflow_client =
        connect_to_service_socket(service().socket_path());
    std::string overflow_client_read_buffer;
    const nlohmann::json overflow_response = parse_socket_json_line(
        read_socket_line(overflow_client.get(), overflow_client_read_buffer,
                         std::chrono::seconds(2)));
    ASSERT_FALSE(overflow_response.at("ok").get<bool>());
    EXPECT_EQ(overflow_response.at("error").get<std::string>(), "busy");
    ASSERT_TRUE(overflow_response.contains("message"));
    EXPECT_FALSE(overflow_response.at("message").get<std::string>().empty());

    send_socket_payload(active_clients.front().get(),
                        R"({"op":"mul","a":6,"b":7})"
                        "\n");
    std::string active_client_read_buffer;
    const nlohmann::json response_after_overflow = parse_socket_json_line(
        read_socket_line(active_clients.front().get(),
                         active_client_read_buffer, std::chrono::seconds(2)));
    ASSERT_TRUE(response_after_overflow.at("ok").get<bool>());
    EXPECT_EQ(response_after_overflow.at("result").get<std::int64_t>(), 42);
  }

  EXPECT_EQ(service().stop(), 0);
}

TEST_F(ServiceTest, ContinuesRespondingAfterBusyQueueBackpressure) {
  ScopedFd client = connect_to_service_socket(service().socket_path());
  std::string client_read_buffer;

  constexpr std::size_t kRequests = 4096;
  send_socket_payload(client.get(),
                      make_ndjson_batch(make_json("add", 1, 2), kRequests));
  ASSERT_EQ(::shutdown(client.get(), SHUT_WR), 0);

  std::size_t received = 0;
  std::size_t ok_count = 0;
  std::size_t busy_count = 0;

  while (received < kRequests) {
    const nlohmann::json response = parse_socket_json_line(read_socket_line(
        client.get(), client_read_buffer, std::chrono::seconds(5)));
    if (response.at("ok").get<bool>()) {
      expect_service_result_i64(response, 3);
      ++ok_count;
    } else {
      EXPECT_EQ(response.at("error").get<std::string>(), "busy");
      ++busy_count;
    }
    ++received;
  }

  EXPECT_EQ(received, kRequests);
  EXPECT_EQ(ok_count + busy_count, kRequests);
  EXPECT_GT(busy_count, 0U);
  EXPECT_EQ(service().stop(), 0);
}

TEST_F(ServiceTest, DrainsAcceptedInflightRequestsOnStopSignal) {
  ScopedFd client = connect_to_service_socket(service().socket_path());
  std::string client_read_buffer;

  constexpr std::size_t kRequests = 256;
  send_socket_payload(client.get(),
                      make_ndjson_batch(make_json("fact", 20), kRequests));
  ASSERT_EQ(::shutdown(client.get(), SHUT_WR), 0);

  const nlohmann::json first_response = parse_socket_json_line(read_socket_line(
      client.get(), client_read_buffer, std::chrono::seconds(3)));
  expect_service_result_i64(first_response,
                            static_cast<std::int64_t>(2432902008176640000ULL));

  std::future<int> stop_future =
      std::async(std::launch::async, [this]() { return service().stop(); });

  std::size_t received = 1;
  while (received < kRequests) {
    const nlohmann::json response = parse_socket_json_line(read_socket_line(
        client.get(), client_read_buffer, std::chrono::seconds(3)));
    expect_service_result_i64(
        response, static_cast<std::int64_t>(2432902008176640000ULL));
    ++received;
  }

  EXPECT_EQ(received, kRequests);
  EXPECT_EQ(stop_future.get(), 0);
}
