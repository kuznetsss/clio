#pragma once

#include "data/cache/Types.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace data::cache::impl {

/**
 * @brief Whether more network messages follow the current one.
 */
enum class Continuation {
    Last,  ///< This is the last chunk of the cache
    More,  ///< More chunks follow; request the entries after the last key of this one
};

/**
 * @brief A network message decoded and validated by NetworkMessage::deserialize.
 */
struct DeserializedNetworkMessage {
    std::uint32_t currentSeq = 0;   ///< The sender's latest ledger sequence when it read the chunk
    std::vector<KeyValue> entries;  ///< Entries of the chunk in strictly ascending key order
    Continuation continuation = Continuation::Last;  ///< Whether more messages follow

    bool
    operator==(DeserializedNetworkMessage const&) const = default;
};

/**
 * @brief Codec for one message of the v2 cache transfer over the network.
 *
 * Layout, all integers u32 little-endian:
 * @code
 * u32 version = 2
 * u32 currentSeq
 * chunk (see Chunk)
 * u32 continuation: 0 = Last, UINT32_MAX = More; any other value is invalid
 * sha256[32] over version | currentSeq | chunkHash | continuation
 * @endcode
 *
 * The message hash covers the 4-byte encoded fields and the 32-byte chunk hash; the chunk protects
 * its own content with its hash.
 */
class NetworkMessage {
public:
    NetworkMessage() = delete;

    /**
     * @brief Encode entries as a network message.
     *
     * @note Keys must be strictly ascending, and empty entries are only allowed with
     * Continuation::Last; both are asserted.
     *
     * @param currentSeq The sender's latest ledger sequence when it read the entries
     * @param entries The entries of the chunk
     * @param continuation Whether more messages follow this one
     * @return The encoded message
     */
    [[nodiscard]] static std::string
    serialize(
        std::uint32_t currentSeq,
        std::span<KeyValue const> entries,
        Continuation continuation
    );

    /**
     * @brief Decode and validate a whole network message.
     *
     * Validates the version, the chunk, the continuation marker, that no bytes follow the message
     * hash, the message hash, and that an empty chunk is only sent with Continuation::Last.
     *
     * @param data The bytes of the message
     * @return The decoded message; an error as a string if the data is invalid
     */
    [[nodiscard]] static std::expected<DeserializedNetworkMessage, std::string>
    deserialize(std::string_view data);
};

}  // namespace data::cache::impl
