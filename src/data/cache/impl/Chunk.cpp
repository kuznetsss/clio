#include "data/cache/impl/Chunk.hpp"

#include "data/Types.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/ByteReader.hpp"
#include "data/cache/impl/ByteWriter.hpp"
#include "data/cache/impl/Separator.hpp"
#include "util/Assert.hpp"
#include "util/Shasum.hpp"

#include <fmt/format.h>
#include <xrpl/basics/base_uint.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace data::cache::impl {

namespace {

constexpr std::size_t kKeySize = xrpl::uint256::kBytes;
constexpr std::size_t kHashSize = xrpl::uint256::kBytes;
constexpr std::size_t kNumItemsSize = sizeof(std::uint32_t);
constexpr std::size_t kHeaderSize = kNumItemsSize + kSeparator.size();
constexpr std::size_t kEntryFixedSize = kKeySize + sizeof(std::uint32_t) + sizeof(std::uint32_t);

[[nodiscard]] std::string_view
asStringView(std::span<std::byte const> bytes)
{
    return {reinterpret_cast<char const*>(bytes.data()), bytes.size()};
}

}  // namespace

SerializedChunk::SerializedChunk(std::string data, xrpl::uint256 const& hash)
    : data_(std::move(data)), hash_(hash)
{
}

xrpl::uint256
SerializedChunk::hash() const
{
    return hash_;
}

std::string_view
SerializedChunk::data() const
{
    return data_;
}

std::string
SerializedChunk::take() &&
{
    return std::move(data_);
}

SerializedChunk
Chunk::serialize(std::span<KeyValue const> entries)
{
    std::size_t size = kHeaderSize + kHashSize;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        ASSERT(
            i == 0 or entries[i - 1].key < entries[i].key,
            "Keys are not strictly ascending at entry {}",
            i
        );
        size += kEntryFixedSize + entries[i].entry.blob.size();
    }

    ByteWriter writer{size};
    writer.write(entries.size());
    writer.write(kSeparator);
    for (auto const& [key, entry] : entries) {
        writer.write(key);
        writer.write(entry.seq);
        writer.write(entry.blob.size());
        writer.write(entry.blob);
    }

    auto const hash = util::sha256sum(writer.view());
    writer.write(hash);
    ASSERT(
        writer.size() == size, "Chunk size {} doesn't match the expected {}", writer.size(), size
    );

    return SerializedChunk{std::move(writer).take(), hash};
}

std::expected<DeserializedChunk, std::string>
Chunk::deserialize(ByteReader& reader)
{
    auto const start = reader.position();

    auto const numItems = reader.read();
    if (not numItems.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read chunk item count: {}", numItems.error())
        };
    }

    auto const separator = reader.readBytes(kSeparator.size());
    if (not separator.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read chunk separator: {}", separator.error())
        };
    }
    if (not std::ranges::equal(*separator, kSeparator)) {
        return std::unexpected{
            fmt::format("Chunk separator at offset {} is not all zeros", start + kNumItemsSize)
        };
    }

    // Every entry takes at least kEntryFixedSize bytes and the hash kHashSize, so this bounds
    // numItems before anything is reserved for it.
    auto const remaining = reader.remaining();
    if (remaining < kHashSize or *numItems > (remaining - kHashSize) / kEntryFixedSize) {
        return std::unexpected{fmt::format(
            "Chunk item count {} doesn't fit in the {} remaining bytes", *numItems, remaining
        )};
    }

    DeserializedChunk result;
    result.entries.reserve(*numItems);
    for (std::uint32_t i = 0; i < *numItems; ++i) {
        auto const keyBytes = reader.readBytes(kKeySize);
        if (not keyBytes.has_value()) {
            return std::unexpected{
                fmt::format("Failed to read key of entry {}: {}", i, keyBytes.error())
            };
        }
        auto const key = xrpl::uint256::fromVoid(keyBytes->data());
        if (not result.entries.empty() and not(result.entries.back().key < key)) {
            return std::unexpected{fmt::format("Keys are not strictly ascending at entry {}", i)};
        }

        auto const seq = reader.read();
        if (not seq.has_value()) {
            return std::unexpected{
                fmt::format("Failed to read sequence of entry {}: {}", i, seq.error())
            };
        }

        auto const blobSize = reader.read();
        if (not blobSize.has_value()) {
            return std::unexpected{
                fmt::format("Failed to read blob size of entry {}: {}", i, blobSize.error())
            };
        }

        // Read before allocating so an untrusted blobSize can't trigger a large allocation.
        auto const blobBytes = reader.readBytes(*blobSize);
        if (not blobBytes.has_value()) {
            return std::unexpected{
                fmt::format("Failed to read blob of entry {}: {}", i, blobBytes.error())
            };
        }

        auto const* blobData = reinterpret_cast<unsigned char const*>(blobBytes->data());
        result.entries.push_back(
            KeyValue{
                .key = key,
                .entry =
                    CacheEntry{.seq = *seq, .blob = Blob(blobData, blobData + blobBytes->size())},
            }
        );
    }

    auto const content = reader.bytesSince(start);
    auto const storedHash = reader.readBytes(kHashSize);
    if (not storedHash.has_value()) {
        return std::unexpected{fmt::format("Failed to read chunk hash: {}", storedHash.error())};
    }

    result.hash = xrpl::uint256::fromVoid(storedHash->data());
    if (auto const computedHash = util::sha256sum(asStringView(content));
        computedHash != result.hash) {
        return std::unexpected{fmt::format(
            "Chunk hash mismatch: stored {}, computed {}",
            xrpl::to_string(result.hash),
            xrpl::to_string(computedHash)
        )};
    }

    return result;
}

}  // namespace data::cache::impl
