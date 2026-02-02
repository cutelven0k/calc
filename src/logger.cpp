#include <calc/logger.h>

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <memory>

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

    void error(std::string_view message) const override
    {
        logger_->error("{}", message);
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
