#pragma once

#include <span>
#include <string>
#include <string_view>

namespace gridphonic::app {

struct LogField
{
    std::string key;
    std::string value;
};

class IApplicationLogger
{
  public:
    virtual ~IApplicationLogger() = default;

    virtual void info(std::string_view category, std::string_view message,
                      std::span<const LogField> fields) = 0;
    virtual void warn(std::string_view category, std::string_view message,
                      std::span<const LogField> fields) = 0;
    virtual void error(std::string_view category, std::string_view message,
                       std::span<const LogField> fields) = 0;
};

class NullApplicationLogger final : public IApplicationLogger
{
  public:
    void info(std::string_view category, std::string_view message,
              std::span<const LogField> fields) override;
    void warn(std::string_view category, std::string_view message,
              std::span<const LogField> fields) override;
    void error(std::string_view category, std::string_view message,
               std::span<const LogField> fields) override;
};

} // namespace gridphonic::app
