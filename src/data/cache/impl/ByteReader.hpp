#pragma once

#include "data/cache/impl/LittleEndian.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace data::cache::impl {

/**
 * @brief A cursor over non-owning contiguous memory that returns views into it.
 *
 * The source memory must outlive the reader and every view returned by it.
 */
class ByteReader {
    std::span<std::byte const> data_;
    std::size_t position_ = 0;

public:
    /**
     * @brief Construct a reader over the given bytes.
     *
     * @param data The bytes to read
     */
    explicit ByteReader(std::span<std::byte const> data);

    /**
     * @brief Construct a reader over the bytes of a string.
     *
     * @param data The bytes to read
     */
    explicit ByteReader(std::string_view data);

    /**
     * @brief Read the next bytes.
     *
     * If fewer than size bytes remain, an error is returned and nothing is consumed.
     *
     * @param size The number of bytes to read
     * @return A view into the source memory; an error as a string if not enough bytes remain
     */
    [[nodiscard]] std::expected<std::span<std::byte const>, std::string>
    read(std::size_t size);

    /**
     * @brief Read an integer stored as fixed-width little-endian bytes.
     *
     * If fewer than sizeof(T) bytes remain, an error is returned and nothing is consumed.
     *
     * @tparam T The integer type
     * @return The decoded value; an error as a string if not enough bytes remain
     */
    template <EncodableInteger T>
    [[nodiscard]] std::expected<T, std::string>
    readLittleEndian()
    {
        return read(sizeof(T)).transform([](std::span<std::byte const> bytes) {
            return fromLittleEndian<T>(bytes.first<sizeof(T)>());
        });
    }

    /**
     * @brief Get the number of bytes left to read.
     *
     * @return The number of remaining bytes
     */
    [[nodiscard]] std::size_t
    remaining() const;

    /**
     * @brief Get the number of bytes consumed so far.
     *
     * @return The current offset from the start of the source
     */
    [[nodiscard]] std::size_t
    position() const;

    /**
     * @brief Get the bytes consumed since the given position.
     *
     * @param startPosition A position previously returned by position(); must not exceed position()
     * @return A view of the source bytes in [startPosition, position())
     */
    [[nodiscard]] std::span<std::byte const>
    bytesSince(std::size_t startPosition) const;
};

}  // namespace data::cache::impl
