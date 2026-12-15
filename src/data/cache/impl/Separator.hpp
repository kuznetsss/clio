#pragma once

#include <array>
#include <cstddef>

namespace data::cache::impl {

/**
 * @brief The 16 zero bytes placed between sections of the v2 cache format to detect corruption.
 */
inline constexpr std::array<std::byte, 16> kSeparator{};

}  // namespace data::cache::impl
