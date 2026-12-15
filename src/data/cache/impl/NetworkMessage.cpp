#include "data/cache/impl/NetworkMessage.hpp"

#include "data/cache/Types.hpp"
#include "data/cache/impl/ByteReader.hpp"
#include "data/cache/impl/ByteWriter.hpp"
#include "data/cache/impl/Chunk.hpp"
#include "util/Assert.hpp"
#include "util/Shasum.hpp"

#include <fmt/format.h>
#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace data::cache::impl {

namespace {

constexpr std::uint32_t kVersion = 2;
constexpr std::uint32_t kMarkerLast = 0;
constexpr std::uint32_t kMarkerMore = std::numeric_limits<std::uint32_t>::max();

constexpr std::size_t kHashSize = xrpl::uint256::kBytes;
constexpr std::size_t kFieldSize = sizeof(std::uint32_t);
constexpr std::size_t kHashInputSize = (3 * kFieldSize) + kHashSize;

[[nodiscard]] std::uint32_t
toMarker(Continuation continuation)
{
    return continuation == Continuation::More ? kMarkerMore : kMarkerLast;
}

[[nodiscard]] xrpl::uint256
messageHash(std::uint32_t currentSeq, xrpl::uint256 const& chunkHash, std::uint32_t marker)
{
    ByteWriter hashInput{kHashInputSize};
    hashInput.write(kVersion);
    hashInput.write(currentSeq);
    hashInput.write(chunkHash);
    hashInput.write(marker);
    return util::sha256sum(hashInput.view());
}

}  // namespace

std::string
NetworkMessage::serialize(
    std::uint32_t currentSeq,
    std::span<KeyValue const> entries,
    Continuation continuation
)
{
    ASSERT(
        not entries.empty() or continuation == Continuation::Last,
        "An empty network message must be the last one"
    );

    auto const chunk = Chunk::serialize(entries);
    auto const marker = toMarker(continuation);
    auto const size = (2 * kFieldSize) + chunk.data().size() + kFieldSize + kHashSize;

    ByteWriter writer{size};
    writer.write(kVersion);
    writer.write(currentSeq);
    writer.write(std::as_bytes(std::span{chunk.data()}));
    writer.write(marker);
    writer.write(messageHash(currentSeq, chunk.hash(), marker));
    ASSERT(
        writer.size() == size,
        "Network message size {} doesn't match the expected {}",
        writer.size(),
        size
    );

    return std::move(writer).take();
}

std::expected<DeserializedNetworkMessage, std::string>
NetworkMessage::deserialize(std::string_view data)
{
    ByteReader reader{data};

    auto const version = reader.read<std::uint32_t>();
    if (not version.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read network message version: {}", version.error())
        };
    }
    if (*version != kVersion) {
        return std::unexpected{
            fmt::format("Unsupported network message version {}, expected {}", *version, kVersion)
        };
    }

    auto const currentSeq = reader.read<std::uint32_t>();
    if (not currentSeq.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read network message current sequence: {}", currentSeq.error())
        };
    }

    auto chunk = Chunk::deserialize(reader);
    if (not chunk.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read network message chunk: {}", chunk.error())
        };
    }

    auto const marker = reader.read<std::uint32_t>();
    if (not marker.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read network message continuation: {}", marker.error())
        };
    }
    if (*marker != kMarkerLast and *marker != kMarkerMore) {
        return std::unexpected{fmt::format(
            "Invalid network message continuation {:#x}, expected {:#x} or {:#x}",
            *marker,
            kMarkerLast,
            kMarkerMore
        )};
    }

    if (reader.remaining() != kHashSize) {
        return std::unexpected{fmt::format(
            "Expected only the {}-byte network message hash after the continuation, but {} bytes "
            "remain",
            kHashSize,
            reader.remaining()
        )};
    }

    auto const storedHash = reader.read<xrpl::uint256>();
    if (not storedHash.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read network message hash: {}", storedHash.error())
        };
    }
    if (auto const computedHash = messageHash(*currentSeq, chunk->hash, *marker);
        computedHash != *storedHash) {
        return std::unexpected{fmt::format(
            "Network message hash mismatch: stored {}, computed {}",
            xrpl::to_string(*storedHash),
            xrpl::to_string(computedHash)
        )};
    }

    auto const continuation = *marker == kMarkerMore ? Continuation::More : Continuation::Last;
    if (chunk->entries.empty() and continuation == Continuation::More) {
        return std::unexpected{"Network message has an empty chunk but claims more data follows"};
    }

    return DeserializedNetworkMessage{
        .currentSeq = *currentSeq,
        .entries = std::move(chunk->entries),
        .continuation = continuation,
    };
}

}  // namespace data::cache::impl
