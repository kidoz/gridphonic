#include "core/pattern.hpp"

#include <stdexcept>
namespace gridphonic::core {
Pattern::Pattern(std::uint16_t channels, std::uint16_t rows)
    : channels_(channels), rows_(rows), cells_()
{
    if (channels == 0 || channels > 32 || rows == 0 || rows > 256) {
        throw std::invalid_argument{"pattern dimensions must be 1..32 channels and 1..256 rows"};
    }
    cells_.resize(static_cast<std::size_t>(channels) * rows);
}

std::uint16_t Pattern::channels() const
{
    return channels_;
}

std::uint16_t Pattern::rows() const
{
    return rows_;
}

PatternCell& Pattern::cell(std::uint16_t row, std::uint16_t channel)
{
    return cells_.at(index(row, channel));
}

const PatternCell& Pattern::cell(std::uint16_t row, std::uint16_t channel) const
{
    return cells_.at(index(row, channel));
}

void Pattern::insert_row(std::uint16_t row)
{
    if (row > rows_ || rows_ == 256) {
        throw std::out_of_range{"invalid row insertion"};
    }
    const auto insert_at = static_cast<std::ptrdiff_t>(static_cast<std::size_t>(row) * channels_);
    cells_.insert(cells_.begin() + insert_at, channels_, PatternCell{});
    ++rows_;
}

void Pattern::delete_row(std::uint16_t row)
{
    if (row >= rows_) {
        throw std::out_of_range{"invalid row deletion"};
    }
    if (rows_ <= 1) {
        return;
    }
    const auto erase_at = cells_.begin() + static_cast<std::ptrdiff_t>(index(row, 0));
    cells_.erase(erase_at, erase_at + channels_);
    --rows_;
}

std::size_t Pattern::index(std::uint16_t row, std::uint16_t channel) const
{
    if (row >= rows_ || channel >= channels_) {
        throw std::out_of_range{"invalid pattern cell"};
    }
    return static_cast<std::size_t>(row) * channels_ + channel;
}

} // namespace gridphonic::core
