#pragma once
#ifndef CALC_SIGNAL_WATCHER_H
#define CALC_SIGNAL_WATCHER_H

#include <atomic>
#include <thread>

namespace calc {

class SignalWatcher final {
public:
    SignalWatcher();
    ~SignalWatcher();

    SignalWatcher(const SignalWatcher&) = delete;
    SignalWatcher& operator=(const SignalWatcher&) = delete;

    // Returns reference to the stop_requested flag
    const std::atomic<bool>& stop_requested() const;

private:
    void signal_loop();

    std::atomic<bool> stop_requested_;
    std::thread signal_thread_;
};

} // namespace calc

#endif // CALC_SIGNAL_WATCHER_H
