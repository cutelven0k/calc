#include <calc/logger.h>

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <memory>
#include <unistd.h>

namespace calc {

class SpdlogLogger final : public Logger {
public:
    SpdlogLogger()
    {
        auto sink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
        logger_ = std::make_shared<spdlog::logger>("calc", sink);
        logger_->set_level(spdlog::level::info);
        logger_->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
    }

    void error(std::string_view message) const noexcept override
    {
        try {
            logger_->error("{}", message);
            return;
        } catch (...) {
        }

        if (!message.empty()) {
            const ssize_t write_result = ::write(STDERR_FILENO, message.data(), message.size());
            (void)write_result;
        }
        const ssize_t newline_write_result = ::write(STDERR_FILENO, "\n", 1);
        (void)newline_write_result;
    }

private:
    std::shared_ptr<spdlog::logger> logger_;
};

Logger& Logger::instance()
{
    static SpdlogLogger instance;
    return instance;
}

} // namespace calc
