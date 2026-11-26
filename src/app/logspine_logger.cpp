#include "app/logspine_logger.hpp"

#include <logspine/async_dispatcher.hpp>
#include <logspine/field.hpp>
#include <logspine/level.hpp>
#include <logspine/sink.hpp>
#include <logspine/sinks/console_sink.hpp>
#include <memory>
#include <string>
#include <vector>

namespace gridphonic::app {
namespace {

[[nodiscard]] std::vector<logspine::field> to_logspine_fields(std::span<const LogField> fields)
{
    std::vector<logspine::field> converted;
    converted.reserve(fields.size() + 1);
    converted.push_back(logspine::kv("product", "Gridphonic"));
    for (const LogField& field : fields) {
        converted.push_back(logspine::kv(field.key, field.value));
    }
    return converted;
}

} // namespace

LogSpineApplicationLogger::LogSpineApplicationLogger(
    std::shared_ptr<logspine::logger_registry> registry)
    : registry_(std::move(registry))
{
}

void LogSpineApplicationLogger::info(std::string_view category, std::string_view message,
                                     std::span<const LogField> fields)
{
    registry_->get(category)->log(logspine::level::info, message, to_logspine_fields(fields));
}

void LogSpineApplicationLogger::warn(std::string_view category, std::string_view message,
                                     std::span<const LogField> fields)
{
    registry_->get(category)->log(logspine::level::warn, message, to_logspine_fields(fields));
}

void LogSpineApplicationLogger::error(std::string_view category, std::string_view message,
                                      std::span<const LogField> fields)
{
    registry_->get(category)->log(logspine::level::error, message, to_logspine_fields(fields));
}

void LogSpineRuntime::flush() const
{
    registry->flush();
}

LogSpineRuntime create_logspine_runtime()
{
    auto console = std::make_shared<logspine::sinks::console_sink>(
        logspine::sinks::console_sink_options{.format = logspine::sink_format::human});
    std::vector<std::shared_ptr<logspine::sink>> sinks{console};
    auto dispatcher = std::make_shared<logspine::async_dispatcher>(
        std::move(sinks), logspine::async_options{
                              .queue_capacity = 8192,
                              .overflow = logspine::overflow_policy::drop_oldest,
                              .batch_size = 64,
                          });
    auto registry = std::make_shared<logspine::logger_registry>(dispatcher, logspine::level::debug);
    auto application_logger = std::make_shared<LogSpineApplicationLogger>(registry);
    return LogSpineRuntime{
        .dispatcher = dispatcher,
        .registry = registry,
        .application_logger = application_logger,
    };
}

} // namespace gridphonic::app
