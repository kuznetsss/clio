#pragma once

#include <cstddef>
#include <cstdint>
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
    readBytes(std::size_t size);

    /**
     * @brief Read an integer stored as 4 little-endian bytes, the encoding ByteWriter uses for
     * every integer.
     *
     * If fewer than 4 bytes remain, an error is returned and nothing is consumed.
     *
     * @return The decoded value; an error as a string if not enough bytes remain
     */
    [[nodiscard]] std::expected<std::uint32_t, std::string>
    read();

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
