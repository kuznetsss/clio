#pragma once

#include "data/cache/Types.hpp"
#include "data/cache/impl/ByteWriter.hpp"
#include "data/cache/impl/FileWriter.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace data::cache::impl {

/**
 * @brief Codec for the v2 cache file.
 *
 * Layout, all integers u32 little-endian:
 * @code
 * u32 version = 2
 * u32 latestSeq
 * u32 numChunks
 * 16 zero bytes (separator)
 * chunk * numChunks (see Chunk)
 * sha256[32] over version | latestSeq | numChunks | chunkHash_0 | ... | chunkHash_{numChunks-1}
 * @endcode
 *
 * The file hash covers the 12 encoded header bytes and the 32-byte chunk hashes, but not the
 * separator; each chunk protects its own content with its hash.
 */
class File {
public:
    File() = delete;

    /**
     * @brief The content of a decoded cache file.
     */
    struct Data {
        std::uint32_t latestSeq = 0;  ///< The ledger sequence the cache was saved at
        CacheMap map;                 ///< All cache entries

        bool
        operator==(Data const&) const = default;
    };

    /**
     * @brief Writes a cache file chunk by chunk.
     *
     * The data goes to `<path>.new`, which is renamed to `path` by finish(). If anything fails, or
     * the writer is destroyed without finish(), `<path>.new` is left on disk for investigation.
     */
    class Writer {
        FileWriter file_;
        std::string path_;
        std::string newPath_;
        std::uint32_t numChunks_;
        std::uint32_t chunksWritten_ = 0;
        ByteWriter hashInput_;

        Writer(
            FileWriter file,
            std::string path,
            std::string newPath,
            std::uint32_t numChunks,
            ByteWriter hashInput
        );

    public:
        /**
         * @brief Create `<path>.new` and write the file header and separator to it.
         *
         * @param path The final path of the cache file
         * @param latestSeq The ledger sequence the cache is saved at
         * @param numChunks The exact number of chunks that will be written
         * @return The writer; an error as a string if the file can't be created or written
         */
        [[nodiscard]] static std::expected<Writer, std::string>
        create(std::string const& path, std::uint32_t latestSeq, std::uint32_t numChunks);

        Writer(Writer const&) = delete;
        Writer(Writer&&) = default;
        Writer&
        operator=(Writer const&) = delete;
        Writer&
        operator=(Writer&&) = default;
        ~Writer() = default;

        /**
         * @brief Encode entries as the next chunk and write it.
         *
         * @note Must be called at most numChunks times; this is asserted. Keys must be strictly
         * ascending within the chunk and greater than every key of the previous chunks.
         *
         * @param entries The entries of the chunk; may be empty
         * @return An error as a string if the write failed
         */
        [[nodiscard]] std::expected<void, std::string>
        writeChunk(std::span<KeyValue const> entries);

        /**
         * @brief Write the file hash, close the file and rename `<path>.new` to `path`.
         *
         * @note Exactly numChunks chunks must have been written; this is asserted.
         *
         * @return An error as a string if writing, closing or renaming failed
         */
        [[nodiscard]] std::expected<void, std::string>
        finish() &&;
    };

    /**
     * @brief Decode and validate a whole cache file.
     *
     * Validates the version, that latestSeq is at least minLatestSeq, the separator, every chunk,
     * that keys are strictly ascending across chunks, the file hash and that no bytes follow it.
     *
     * @param bytes The contents of the file
     * @param minLatestSeq The minimum acceptable latestSeq
     * @return The decoded cache; an error as a string if the data is invalid or too old
     */
    [[nodiscard]] static std::expected<Data, std::string>
    deserialize(std::span<std::byte const> bytes, std::uint32_t minLatestSeq);

    /**
     * @brief Memory-map the cache file at the given path and decode it with deserialize().
     *
     * @param path The path of the cache file
     * @param minLatestSeq The minimum acceptable latestSeq
     * @return The decoded cache; an error as a string if the file can't be read or is invalid
     */
    [[nodiscard]] static std::expected<Data, std::string>
    read(std::string const& path, std::uint32_t minLatestSeq);
};

}  // namespace data::cache::impl
