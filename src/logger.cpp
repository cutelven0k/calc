#include <calc/logger.h>

#include <spdlog/sinks/stdout_color_sinks.h>
namespace calc {

Logger& Logger::instance()
{
    static Logger instance;
    return instance;
}

Logger::Logger()
{
    auto sink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
    logger_ = std::make_shared<spdlog::logger>("calc", sink);
    logger_->set_level(spdlog::level::info);
    logger_->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
}

std::shared_ptr<spdlog::logger> Logger::get() const
{
    return logger_;
}

} // namespace calc
