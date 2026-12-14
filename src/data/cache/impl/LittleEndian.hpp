#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <span>

namespace data::cache::impl {

/**
 * @brief An unsigned integer type that can be encoded as fixed-width little-endian bytes.
 */
template <typename T>
concept EncodableInteger = std::unsigned_integral<T> and not std::same_as<T, bool>;

/**
 * @brief Encode an integer as fixed-width little-endian bytes; host byte order doesn't matter.
 *
 * @tparam T The integer type
 * @param value The value to encode
 * @return sizeof(T) bytes, least significant byte first
 */
template <EncodableInteger T>
[[nodiscard]] std::array<std::byte, sizeof(T)>
toLittleEndian(T value)
{
    std::array<std::byte, sizeof(T)> bytes{};
    for (std::size_t i = 0; i < sizeof(T); ++i)
        bytes[i] = static_cast<std::byte>(value >> (8 * i));
    return bytes;
}

/**
 * @brief Decode an integer from fixed-width little-endian bytes; host byte order doesn't matter.
 *
 * @tparam T The integer type
 * @param bytes sizeof(T) bytes, least significant byte first
 * @return The decoded value
 */
template <EncodableInteger T>
[[nodiscard]] T
fromLittleEndian(std::span<std::byte const, sizeof(T)> bytes)
{
    T value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i)
        value |= static_cast<T>(static_cast<T>(bytes[i]) << (8 * i));
    return value;
}

}  // namespace data::cache::impl
