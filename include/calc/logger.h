#pragma once
#ifndef CALC_LOGGER_H
#define CALC_LOGGER_H

#include <string_view>

namespace calc {

class Logger {
public:
    static Logger& instance();

    virtual ~Logger() = default;
    virtual void error(std::string_view message) const noexcept = 0;

protected:
    Logger() = default;
};

} // namespace calc

#endif // CALC_LOGGER_H
