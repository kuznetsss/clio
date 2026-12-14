#pragma once

#include "data/cache/impl/LittleEndian.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace data::cache::impl {

/**
 * @brief Appends bytes to an owned in-memory buffer.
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
     * @brief Append bytes to the buffer.
     *
     * @param bytes The bytes to append
     */
    void
    write(std::span<std::byte const> bytes);

    /**
     * @brief Append an integer as fixed-width little-endian bytes.
     *
     * @tparam T The integer type
     * @param value The value to append
     */
    template <EncodableInteger T>
    void
    writeLittleEndian(T value)
    {
        write(toLittleEndian(value));
    }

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
