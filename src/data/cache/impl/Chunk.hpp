#pragma once

#include "data/cache/Types.hpp"
#include "data/cache/impl/ByteReader.hpp"

#include <xrpl/basics/base_uint.h>

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace data::cache::impl {

class Chunk;

/**
 * @brief An encoded chunk together with its hash.
 *
 * Can only be created by Chunk::serialize, so hash() always matches the trailing bytes of data().
 */
class SerializedChunk {
    std::string data_;
    xrpl::uint256 hash_;

    SerializedChunk(std::string data, xrpl::uint256 const& hash);

    friend class Chunk;

public:
    /**
     * @brief Get the hash of the chunk.
     *
     * @return The SHA-256 of all chunk bytes before the hash; equal to the last 32 bytes of data()
     */
    [[nodiscard]] xrpl::uint256
    hash() const;

    /**
     * @brief Get the encoded bytes of the chunk.
     *
     * @return A view of the encoded chunk, including the trailing hash; invalidated by take()
     */
    [[nodiscard]] std::string_view
    data() const;

    /**
     * @brief Move the encoded bytes out of the chunk.
     *
     * @return The encoded chunk, including the trailing hash
     */
    [[nodiscard]] std::string
    take() &&;
};

/**
 * @brief A chunk decoded and validated by Chunk::deserialize.
 */
struct DeserializedChunk {
    std::vector<KeyValue> entries;  ///< Entries in strictly ascending key order
    xrpl::uint256 hash;             ///< The hash stored in the chunk; verified against its content

    bool
    operator==(DeserializedChunk const&) const = default;
};

/**
 * @brief Codec for a chunk of cache entries in the v2 cache format.
 *
 * Layout, all integers u32 little-endian:
 * @code
 * u32 numItems
 * 16 zero bytes (separator)
 * [ key[32] | u32 seq | u32 blobSize | blob[blobSize] ] * numItems
 * sha256[32] over all preceding bytes of the chunk
 * @endcode
 */
class Chunk {
public:
    Chunk() = delete;

    /**
     * @brief Encode entries as a chunk.
     *
     * @note Keys must be strictly ascending and the number of entries and every blob size must fit
     * in a u32; all of this is asserted.
     *
     * @param entries The entries to encode
     * @return The encoded chunk
     */
    [[nodiscard]] static SerializedChunk
    serialize(std::span<KeyValue const> entries);

    /**
     * @brief Decode and validate one chunk.
     *
     * On success the reader is positioned right after the chunk; any following bytes are left
     * unconsumed. On error the reader position is unspecified.
     *
     * Validates the separator, the item count against the remaining bytes, every length field,
     * that keys are strictly ascending and that the stored hash matches the content.
     *
     * @param reader The reader positioned at the start of the chunk
     * @return The decoded chunk; an error as a string if the data is truncated or corrupt
     */
    [[nodiscard]] static std::expected<DeserializedChunk, std::string>
    deserialize(ByteReader& reader);
};

}  // namespace data::cache::impl
