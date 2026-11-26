#pragma once

#include "app/services.hpp"

#include <logspine/logspine.hpp>
#include <memory>
#include <span>
#include <string_view>

namespace gridphonic::app {

class LogSpineApplicationLogger final : public IApplicationLogger
{
  public:
    explicit LogSpineApplicationLogger(std::shared_ptr<logspine::logger_registry> registry);

    void info(std::string_view category, std::string_view message,
              std::span<const LogField> fields) override;
    void warn(std::string_view category, std::string_view message,
              std::span<const LogField> fields) override;
    void error(std::string_view category, std::string_view message,
               std::span<const LogField> fields) override;

  private:
    std::shared_ptr<logspine::logger_registry> registry_;
};

struct LogSpineRuntime
{
    std::shared_ptr<logspine::dispatcher> dispatcher;
    std::shared_ptr<logspine::logger_registry> registry;
    std::shared_ptr<IApplicationLogger> application_logger;

    void flush() const;
};

[[nodiscard]] LogSpineRuntime create_logspine_runtime();

} // namespace gridphonic::app
