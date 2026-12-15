#pragma once

#include "data/Types.hpp"
#include "data/cache/impl/LittleEndian.hpp"
#include "util/Assert.hpp"

#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>

namespace data::cache::impl {

/**
 * @brief Appends bytes to an owned in-memory buffer.
 *
 * Every integer is encoded as a u32 in little-endian byte order, whatever its C++ type; values that
 * don't fit in a u32 are asserted.
 */
class ByteWriter {
    std::string buffer_;

public:
    /**
     * @brief Construct an empty writer.
     */
    ByteWriter() = default;

    /**
     * @brief Construct an empty writer with preallocated capacity.
     *
     * @param reserve The number of bytes to reserve
     */
    explicit ByteWriter(std::size_t reserve);

    /**
     * @brief Append raw bytes.
     *
     * @param bytes The bytes to append
     */
    void
    write(std::span<std::byte const> bytes);

    /**
     * @brief Append an unsigned integer as exactly 4 little-endian bytes.
     *
     * @note The value must fit in a u32; this is asserted. The check is compiled out for types
     * no wider than u32.
     *
     * @tparam T The unsigned integer type
     * @param value The value to append
     */
    template <EncodableInteger T>
    void
    write(T value)
    {
        if constexpr (sizeof(T) > sizeof(std::uint32_t)) {
            ASSERT(
                value <= std::numeric_limits<std::uint32_t>::max(),
                "Value {} doesn't fit in u32",
                value
            );
        }
        write(toLittleEndian(static_cast<std::uint32_t>(value)));
    }

    /**
     * @brief Append the 32 raw bytes of a 256-bit value in their in-memory order.
     *
     * @param value The value to append
     */
    void
    write(xrpl::uint256 const& value);

    /**
     * @brief Append the raw bytes of a blob without any length prefix.
     *
     * @param blob The blob to append
     */
    void
    write(Blob const& blob);

    /**
     * @brief Get the number of bytes written so far.
     *
     * @return The size of the buffer
     */
    [[nodiscard]] std::size_t
    size() const;

    /**
     * @brief Get a view of the bytes written so far.
     *
     * @return A view into the buffer; invalidated by the next write or by take()
     */
    [[nodiscard]] std::string_view
    view() const;

    /**
     * @brief Move the buffer out of the writer.
     *
     * @return The bytes written so far
     */
    [[nodiscard]] std::string
    take() &&;
};

}  // namespace data::cache::impl
