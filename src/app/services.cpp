#include "app/services.hpp"

namespace gridphonic::app {

void NullApplicationLogger::info(std::string_view category, std::string_view message,
                                 std::span<const LogField> fields)
{
    static_cast<void>(category);
    static_cast<void>(message);
    static_cast<void>(fields);
}

void NullApplicationLogger::warn(std::string_view category, std::string_view message,
                                 std::span<const LogField> fields)
{
    static_cast<void>(category);
    static_cast<void>(message);
    static_cast<void>(fields);
}

void NullApplicationLogger::error(std::string_view category, std::string_view message,
                                  std::span<const LogField> fields)
{
    static_cast<void>(category);
    static_cast<void>(message);
    static_cast<void>(fields);
}

} // namespace gridphonic::app
