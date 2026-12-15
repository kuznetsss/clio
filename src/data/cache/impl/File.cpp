#include "data/cache/impl/File.hpp"

#include "data/cache/Types.hpp"
#include "data/cache/impl/ByteReader.hpp"
#include "data/cache/impl/ByteWriter.hpp"
#include "data/cache/impl/Chunk.hpp"
#include "data/cache/impl/FileWriter.hpp"
#include "data/cache/impl/MappedFile.hpp"
#include "data/cache/impl/Separator.hpp"
#include "util/Assert.hpp"
#include "util/Shasum.hpp"

#include <fmt/format.h>
#include <xrpl/basics/base_uint.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <utility>

namespace data::cache::impl {

namespace {

constexpr std::uint32_t kVersion = 2;

constexpr std::size_t kHashSize = xrpl::uint256::kBytes;
constexpr std::size_t kHeaderFieldsSize = 3 * sizeof(std::uint32_t);
constexpr std::size_t kSeparatorOffset = kHeaderFieldsSize;
// The smallest possible chunk: numItems, separator and hash, with no entries
constexpr std::size_t kMinChunkSize = sizeof(std::uint32_t) + kSeparator.size() + kHashSize;

[[nodiscard]] std::size_t
hashInputSize(std::uint32_t numChunks)
{
    return kHeaderFieldsSize + (static_cast<std::size_t>(numChunks) * kHashSize);
}

[[nodiscard]] ByteWriter
makeHeader(std::uint32_t latestSeq, std::uint32_t numChunks, std::size_t reserve)
{
    ByteWriter writer{reserve};
    writer.write(kVersion);
    writer.write(latestSeq);
    writer.write(numChunks);
    return writer;
}

[[nodiscard]] std::span<std::byte const>
asBytes(xrpl::uint256 const& value)
{
    return std::as_bytes(std::span{value.data(), xrpl::uint256::kBytes});
}

}  // namespace

File::Writer::Writer(
    FileWriter file,
    std::string path,
    std::string newPath,
    std::uint32_t numChunks,
    ByteWriter hashInput
)
    : file_(std::move(file))
    , path_(std::move(path))
    , newPath_(std::move(newPath))
    , numChunks_(numChunks)
    , hashInput_(std::move(hashInput))
{
}

std::expected<File::Writer, std::string>
File::Writer::create(std::string const& path, std::uint32_t latestSeq, std::uint32_t numChunks)
{
    auto newPath = fmt::format("{}.new", path);
    auto file = FileWriter::open(newPath);
    if (not file.has_value())
        return std::unexpected{std::move(file).error()};

    // The header fields start the file hash input; the separator is not part of it.
    auto hashInput = makeHeader(latestSeq, numChunks, hashInputSize(numChunks));
    auto const headerBytes = std::as_bytes(std::span{hashInput.view()});
    if (auto const result = file->write(headerBytes); not result.has_value())
        return std::unexpected{result.error()};
    if (auto const result = file->write(kSeparator); not result.has_value())
        return std::unexpected{result.error()};

    return Writer{
        std::move(file).value(), path, std::move(newPath), numChunks, std::move(hashInput)
    };
}

std::expected<void, std::string>
File::Writer::writeChunk(std::span<KeyValue const> entries)
{
    ASSERT(
        chunksWritten_ < numChunks_,
        "Writing more chunks than the {} declared in the file header",
        numChunks_
    );

    auto const chunk = Chunk::serialize(entries);
    if (auto const result = file_.write(std::as_bytes(std::span{chunk.data()}));
        not result.has_value()) {
        return std::unexpected{result.error()};
    }

    hashInput_.write(chunk.hash());
    ++chunksWritten_;
    return {};
}

std::expected<void, std::string>
File::Writer::finish() &&
{
    ASSERT(
        chunksWritten_ == numChunks_,
        "Finishing the file after {} chunks, but the header declares {}",
        chunksWritten_,
        numChunks_
    );

    auto const fileHash = util::sha256sum(hashInput_.view());
    if (auto const result = file_.write(asBytes(fileHash)); not result.has_value())
        return std::unexpected{result.error()};
    if (auto const result = file_.close(); not result.has_value())
        return std::unexpected{result.error()};

    try {
        std::filesystem::rename(newPath_, path_);
    } catch (std::exception const& e) {
        return std::unexpected{
            fmt::format("Error moving cache file from {} to {}: {}", newPath_, path_, e.what())
        };
    }

    return {};
}

std::expected<File::Data, std::string>
File::deserialize(std::span<std::byte const> bytes, std::uint32_t minLatestSeq)
{
    ByteReader reader{bytes};

    auto const version = reader.read<std::uint32_t>();
    if (not version.has_value())
        return std::unexpected{fmt::format("Failed to read file version: {}", version.error())};
    if (*version != kVersion) {
        return std::unexpected{
            fmt::format("Unsupported cache file version {}, expected {}", *version, kVersion)
        };
    }

    auto const latestSeq = reader.read<std::uint32_t>();
    if (not latestSeq.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read file latest sequence: {}", latestSeq.error())
        };
    }
    if (*latestSeq < minLatestSeq) {
        return std::unexpected{fmt::format(
            "Latest sequence {} in the cache file is lower than the minimum {}",
            *latestSeq,
            minLatestSeq
        )};
    }

    auto const numChunks = reader.read<std::uint32_t>();
    if (not numChunks.has_value()) {
        return std::unexpected{
            fmt::format("Failed to read file chunk count: {}", numChunks.error())
        };
    }

    auto const separator = reader.readBytes(kSeparator.size());
    if (not separator.has_value()) {
        return std::unexpected{fmt::format("Failed to read file separator: {}", separator.error())};
    }
    if (not std::ranges::equal(*separator, kSeparator)) {
        return std::unexpected{
            fmt::format("File separator at offset {} is not all zeros", kSeparatorOffset)
        };
    }

    // Every chunk takes at least kMinChunkSize bytes and the file hash kHashSize, so this bounds
    // numChunks before anything is reserved for it.
    auto const remaining = reader.remaining();
    if (remaining < kHashSize or *numChunks > (remaining - kHashSize) / kMinChunkSize) {
        return std::unexpected{fmt::format(
            "File chunk count {} doesn't fit in the {} remaining bytes", *numChunks, remaining
        )};
    }

    auto hashInput = makeHeader(*latestSeq, *numChunks, hashInputSize(*numChunks));
    Data result{.latestSeq = *latestSeq, .map = {}};

    for (std::uint32_t i = 0; i < *numChunks; ++i) {
        auto chunk = Chunk::deserialize(reader);
        if (not chunk.has_value())
            return std::unexpected{fmt::format("Failed to read chunk {}: {}", i, chunk.error())};

        if (not chunk->entries.empty() and not result.map.empty() and
            not(result.map.rbegin()->first < chunk->entries.front().key)) {
            return std::unexpected{fmt::format(
                "Keys are not strictly ascending across chunks: the first key of chunk {} is not "
                "greater than the last key before it",
                i
            )};
        }

        for (auto& [key, entry] : chunk->entries)
            result.map.emplace_hint(result.map.end(), key, std::move(entry));

        hashInput.write(chunk->hash);
    }

    if (reader.remaining() != kHashSize) {
        return std::unexpected{fmt::format(
            "Expected only the {}-byte file hash after {} chunks, but {} bytes remain",
            kHashSize,
            *numChunks,
            reader.remaining()
        )};
    }

    auto const storedHash = reader.read<xrpl::uint256>();
    if (not storedHash.has_value())
        return std::unexpected{fmt::format("Failed to read file hash: {}", storedHash.error())};

    if (auto const computedHash = util::sha256sum(hashInput.view()); computedHash != *storedHash) {
        return std::unexpected{fmt::format(
            "File hash mismatch: stored {}, computed {}",
            xrpl::to_string(*storedHash),
            xrpl::to_string(computedHash)
        )};
    }

    return result;
}

std::expected<File::Data, std::string>
File::read(std::string const& path, std::uint32_t minLatestSeq)
{
    auto const file = MappedFile::open(path);
    if (not file.has_value())
        return std::unexpected{file.error()};

    return deserialize(file->bytes(), minLatestSeq);
}

}  // namespace data::cache::impl
