#pragma once
#ifndef CALC_LOGGER_H
#define CALC_LOGGER_H

#include <memory>

#include <spdlog/spdlog.h>

namespace calc {

class Logger {
public:
    static Logger& instance();

    std::shared_ptr<spdlog::logger> get() const;

private:
    Logger();

    std::shared_ptr<spdlog::logger> logger_;
};

} // namespace calc

#endif // CALC_LOGGER_H
