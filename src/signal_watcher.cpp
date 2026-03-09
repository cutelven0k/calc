#include <calc/signal_watcher.h>

#include <calc/logger.h>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <pthread.h>
#include <stdexcept>

namespace calc {

SignalWatcher::SignalWatcher()
    : stop_requested_(false)
{
    sigset_t signal_set;
    if (sigemptyset(&signal_set) != 0 || sigaddset(&signal_set, SIGINT) != 0 || sigaddset(&signal_set, SIGTERM) != 0) {
        throw std::runtime_error("failed to initialize signal set");
    }

    sigset_t previous_mask;
    if (pthread_sigmask(SIG_BLOCK, &signal_set, &previous_mask) != 0) {
        throw std::runtime_error("failed to block signals");
    }

    try {
        signal_thread_ = std::thread([this, signal_set]() { signal_loop(); });
    } catch (...) {
        pthread_sigmask(SIG_SETMASK, &previous_mask, nullptr);
        throw;
    }
}

SignalWatcher::~SignalWatcher()
{
    stop_requested_.store(true, std::memory_order_relaxed);
    if (signal_thread_.joinable()) {
        signal_thread_.join();
    }
}

const std::atomic<bool>& SignalWatcher::stop_requested() const
{
    return stop_requested_;
}

void SignalWatcher::signal_loop()
{
    sigset_t signal_set;
    if (sigemptyset(&signal_set) != 0 || sigaddset(&signal_set, SIGINT) != 0 || sigaddset(&signal_set, SIGTERM) != 0) {
        Logger::instance().error("failed to initialize signal set in signal thread");
        return;
    }

    constexpr timespec kSignalWaitTimeout { 0, 100 * 1000 * 1000 }; // 100ms

    while (!stop_requested_.load(std::memory_order_relaxed)) {
        const int signal_number = sigtimedwait(&signal_set, nullptr, &kSignalWaitTimeout);
        if (signal_number < 0) {
            if (errno == EAGAIN || errno == EINTR) {
                continue;
            }
            Logger::instance().error("service signal loop: sigtimedwait failed");
            continue;
        }

        if (signal_number == SIGINT || signal_number == SIGTERM) {
            stop_requested_.store(true, std::memory_order_relaxed);
            break;
        }
    }
}

} // namespace calc
