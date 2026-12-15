#include "data/Types.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/Chunk.hpp"
#include "data/cache/impl/File.hpp"
#include "data/cache/impl/LittleEndian.hpp"
#include "data/cache/impl/Separator.hpp"
#include "util/MockAssert.hpp"
#include "util/NameGenerator.hpp"
#include "util/Shasum.hpp"
#include "util/StringUtils.hpp"
#include "util/TmpFile.hpp"

#include <fmt/format.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace data::cache;
using namespace data::cache::impl;

namespace {

constexpr std::uint32_t kVersion = 2;
constexpr std::size_t kHashSize = xrpl::uint256::kBytes;
constexpr std::size_t kLatestSeqOffset = sizeof(std::uint32_t);
constexpr std::size_t kNumChunksOffset = 2 * sizeof(std::uint32_t);
constexpr std::size_t kSeparatorOffset = 3 * sizeof(std::uint32_t);
constexpr std::size_t kFirstChunkOffset = kSeparatorOffset + kSeparator.size();

// The golden file: latestSeq = 0x0A0B0C0D and two chunks with one entry each
constexpr std::uint32_t kGoldenLatestSeq = 0x0A0B0C0Du;
constexpr std::string_view kGoldenKey0 =
    "000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F";
constexpr std::string_view kGoldenKey1 =
    "E0E1E2E3E4E5E6E7E8E9EAEBECEDEEEFF0F1F2F3F4F5F6F7F8F9FAFBFCFDFEFF";
constexpr std::string_view kGoldenHeaderHex =
    "02000000"                           // version = 2
    "0d0c0b0a"                           // latestSeq = 0x0A0B0C0D
    "02000000"                           // numChunks = 2
    "00000000000000000000000000000000";  // separator
constexpr std::string_view kGoldenChunk0Hex =
    "01000000"                                                          // numItems = 1
    "00000000000000000000000000000000"                                  // separator
    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"  // key
    "04030201"                                                          // seq = 0x01020304
    "00000000"                                                          // blobSize = 0
    // shasum -a 256 over the chunk bytes above
    "17c93b5a4fcdda03b5d737c6ae2a6dfb8907ae820cdfd8da3a090bbaa8557826";
constexpr std::string_view kGoldenChunk1Hex =
    "01000000"                                                          // numItems = 1
    "00000000000000000000000000000000"                                  // separator
    "e0e1e2e3e4e5e6e7e8e9eaebecedeeeff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"  // key
    "efbeadde"                                                          // seq = 0xDEADBEEF
    "03000000"                                                          // blobSize = 3
    "aabbcc"                                                            // blob
    // shasum -a 256 over the chunk bytes above
    "fc72bb0ab396c248243c6880ed2c9382d5c85920f0e26b7e00d39590c527c61d";
// shasum -a 256 over "02000000" "0d0c0b0a" "02000000" + the two chunk hashes above
constexpr std::string_view kGoldenFileHashHex =
    "f5b4fd373d1ab5349ad4a2be41fb55c852ee3629a23543c32bb7b1b369593ead";

constexpr std::size_t kGoldenChunk0Size = kGoldenChunk0Hex.size() / 2;
constexpr std::size_t kGoldenChunk1Offset = kFirstChunkOffset + kGoldenChunk0Size;
constexpr std::size_t kGoldenChunk1Size = kGoldenChunk1Hex.size() / 2;
constexpr std::size_t kGoldenFileHashOffset = kGoldenChunk1Offset + kGoldenChunk1Size;

[[nodiscard]] std::string
goldenFile()
{
    return hexStringToBinaryString(
        std::string{kGoldenHeaderHex} + std::string{kGoldenChunk0Hex} +
        std::string{kGoldenChunk1Hex} + std::string{kGoldenFileHashHex}
    );
}

[[nodiscard]] std::vector<KeyValue>
goldenChunk0Entries()
{
    return {
        KeyValue{
            .key = xrpl::uint256{kGoldenKey0},
            .entry = CacheEntry{.seq = 0x01020304u, .blob = {}},
        },
    };
}

[[nodiscard]] std::vector<KeyValue>
goldenChunk1Entries()
{
    return {
        KeyValue{
            .key = xrpl::uint256{kGoldenKey1},
            .entry = CacheEntry{.seq = 0xDEADBEEFu, .blob = {0xAA, 0xBB, 0xCC}},
        },
    };
}

[[nodiscard]] File::Data
goldenData()
{
    File::Data data{.latestSeq = kGoldenLatestSeq, .map = {}};
    for (auto const& entries : {goldenChunk0Entries(), goldenChunk1Entries()}) {
        for (auto const& [key, entry] : entries)
            data.map.emplace(key, entry);
    }
    return data;
}

[[nodiscard]] data::Blob
makeBlob(std::size_t size, unsigned char seed = 0)
{
    data::Blob blob(size);
    for (std::size_t i = 0; i < size; ++i)
        blob[i] = static_cast<unsigned char>((i * 31) + seed);
    return blob;
}

[[nodiscard]] KeyValue
makeEntry(std::uint64_t key, std::uint32_t seq, data::Blob blob = {})
{
    return KeyValue{
        .key = xrpl::uint256{key},
        .entry = CacheEntry{.seq = seq, .blob = std::move(blob)},
    };
}

[[nodiscard]] std::span<std::byte const>
asBytes(std::string_view data)
{
    return std::as_bytes(std::span{data});
}

template <EncodableInteger T>
void
appendLittleEndian(std::string& data, T value)
{
    auto const bytes = toLittleEndian(value);
    data.append(reinterpret_cast<char const*>(bytes.data()), bytes.size());
}

template <EncodableInteger T>
void
writeLittleEndianAt(std::string& data, std::size_t offset, T value)
{
    auto const bytes = toLittleEndian(value);
    data.replace(offset, bytes.size(), reinterpret_cast<char const*>(bytes.data()), bytes.size());
}

[[nodiscard]] std::string
withFlippedBit(std::string data, std::size_t offset)
{
    data[offset] = static_cast<char>(data[offset] ^ 0x01);
    return data;
}

/**
 * Builds a file from already encoded chunks with a correct file hash, independently of File. The
 * header may claim a different number of chunks than given.
 */
[[nodiscard]] std::string
buildFile(
    std::uint32_t latestSeq,
    std::vector<std::string> const& chunks,
    std::optional<std::uint32_t> numChunks = std::nullopt
)
{
    std::string header;
    appendLittleEndian(header, kVersion);
    appendLittleEndian(header, latestSeq);
    appendLittleEndian(header, numChunks.value_or(static_cast<std::uint32_t>(chunks.size())));

    std::string hashInput = header;
    std::string data = header;
    data.append(reinterpret_cast<char const*>(kSeparator.data()), kSeparator.size());
    for (auto const& chunk : chunks) {
        data += chunk;
        hashInput += chunk.substr(chunk.size() - kHashSize);
    }

    auto const hash = util::sha256sum(hashInput);
    data.append(reinterpret_cast<char const*>(hash.data()), kHashSize);
    return data;
}

[[nodiscard]] std::string
serializeChunk(std::vector<KeyValue> const& entries)
{
    return Chunk::serialize(entries).take();
}

[[nodiscard]] std::string
readFileContents(std::string const& path)
{
    std::ifstream file{path, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

}  // namespace

struct FileTest : virtual ::testing::Test {
    TmpFile tmpFile = TmpFile::empty();
    std::string const path = tmpFile.path;
    std::string const newPath = tmpFile.path + ".new";

    FileTest()
    {
        std::filesystem::remove(path);
    }

    ~FileTest() override
    {
        std::filesystem::remove(newPath);
    }

    FileTest(FileTest const&) = delete;
    FileTest(FileTest&&) = delete;
    FileTest&
    operator=(FileTest const&) = delete;
    FileTest&
    operator=(FileTest&&) = delete;

    void
    writeFile(std::uint32_t latestSeq, std::vector<std::vector<KeyValue>> const& chunks) const
    {
        auto writer =
            File::Writer::create(path, latestSeq, static_cast<std::uint32_t>(chunks.size()));
        ASSERT_TRUE(writer.has_value()) << writer.error();
        for (auto const& chunk : chunks) {
            auto const result = writer->writeChunk(chunk);
            ASSERT_TRUE(result.has_value()) << result.error();
        }
        auto const result = std::move(writer).value().finish();
        ASSERT_TRUE(result.has_value()) << result.error();
    }
};

TEST_F(FileTest, GoldenBytes)
{
    writeFile(kGoldenLatestSeq, {goldenChunk0Entries(), goldenChunk1Entries()});

    auto const contents = readFileContents(path);
    EXPECT_EQ(contents, goldenFile());

    auto const result = File::read(path, 0);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, goldenData());
}

TEST_F(FileTest, GoldenBytesEmpty)
{
    std::string const hex =
        "02000000"                          // version = 2
        "0d0c0b0a"                          // latestSeq = 0x0A0B0C0D
        "00000000"                          // numChunks = 0
        "00000000000000000000000000000000"  // separator
        // shasum -a 256 over "02000000" "0d0c0b0a" "00000000"
        "565f1cb804db5f5d6615cb305019dff002e29670ce0224f5fade3a0a3be8f076";

    writeFile(kGoldenLatestSeq, {});
    EXPECT_EQ(readFileContents(path), hexStringToBinaryString(hex));

    auto const result = File::read(path, 0);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(result->latestSeq, kGoldenLatestSeq);
    EXPECT_TRUE(result->map.empty());
}

TEST(FileDeserializeTest, GoldenBytes)
{
    auto const data = goldenFile();
    auto const result = File::deserialize(asBytes(data), kGoldenLatestSeq);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, goldenData());
}

TEST(FileDeserializeTest, EmptyChunksAreAccepted)
{
    auto const data = buildFile(
        7,
        {
            serializeChunk({}),
            serializeChunk({makeEntry(1, 1)}),
            serializeChunk({}),
            serializeChunk({makeEntry(2, 2, makeBlob(3))}),
            serializeChunk({}),
        }
    );

    auto const result = File::deserialize(asBytes(data), 0);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(result->latestSeq, 7);
    EXPECT_EQ(
        result->map,
        (CacheMap{
            {xrpl::uint256{1}, CacheEntry{.seq = 1, .blob = {}}},
            {xrpl::uint256{2}, CacheEntry{.seq = 2, .blob = makeBlob(3)}},
        })
    );
}

struct FileRoundTripTestBundle {
    std::string testName;
    std::uint32_t latestSeq;
    std::vector<std::vector<KeyValue>> chunks;
};

namespace {

[[nodiscard]] std::vector<std::vector<KeyValue>>
makeManyChunks()
{
    static constexpr std::uint32_t kNumChunks = 10;
    static constexpr std::uint32_t kChunkSize = 100;
    std::vector<std::vector<KeyValue>> chunks(kNumChunks);
    for (std::uint32_t i = 0; i < kNumChunks * kChunkSize; ++i) {
        chunks[i / kChunkSize].push_back(
            makeEntry((i * 7) + 1, i, makeBlob(i % 50, static_cast<unsigned char>(i)))
        );
    }
    return chunks;
}

}  // namespace

struct FileRoundTripTest : FileTest, testing::WithParamInterface<FileRoundTripTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    FileRoundTripTestGroup,
    FileRoundTripTest,
    testing::Values(
        FileRoundTripTestBundle{.testName = "NoChunks", .latestSeq = 1, .chunks = {}},
        FileRoundTripTestBundle{.testName = "OneEmptyChunk", .latestSeq = 1, .chunks = {{}}},
        FileRoundTripTestBundle{
            .testName = "OneChunk",
            .latestSeq = 100,
            .chunks = {{makeEntry(1, 1, makeBlob(5)), makeEntry(2, 2)}}
        },
        FileRoundTripTestBundle{
            .testName = "ManyChunks",
            .latestSeq = 1000,
            .chunks = makeManyChunks()
        },
        FileRoundTripTestBundle{
            .testName = "EmptyChunksInBetween",
            .latestSeq = 5,
            .chunks = {{}, {makeEntry(1, 1)}, {}, {}, {makeEntry(2, 2, makeBlob(4))}, {}}
        },
        FileRoundTripTestBundle{
            .testName = "MaxLatestSeq",
            .latestSeq = std::numeric_limits<std::uint32_t>::max(),
            .chunks = {{makeEntry(1, std::numeric_limits<std::uint32_t>::max())}}
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(FileRoundTripTest, RoundTrip)
{
    auto const latestSeq = GetParam().latestSeq;
    auto const& chunks = GetParam().chunks;
    writeFile(latestSeq, chunks);

    File::Data expected{.latestSeq = latestSeq, .map = {}};
    for (auto const& chunk : chunks) {
        for (auto const& [key, entry] : chunk)
            expected.map.emplace(key, entry);
    }

    auto const result = File::read(path, latestSeq);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, expected);

    auto const contents = readFileContents(path);
    auto const deserialized = File::deserialize(asBytes(contents), latestSeq);
    ASSERT_TRUE(deserialized.has_value()) << deserialized.error();
    EXPECT_EQ(*deserialized, expected);
}

TEST_F(FileTest, CreateWritesToNewFileAndFinishRenamesIt)
{
    auto writer = File::Writer::create(path, 1, 1);
    ASSERT_TRUE(writer.has_value()) << writer.error();
    EXPECT_TRUE(std::filesystem::exists(newPath));
    EXPECT_FALSE(std::filesystem::exists(path));

    ASSERT_TRUE(writer->writeChunk(std::vector{makeEntry(1, 1)}).has_value());
    EXPECT_TRUE(std::filesystem::exists(newPath));
    EXPECT_FALSE(std::filesystem::exists(path));

    auto const result = std::move(writer).value().finish();
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_FALSE(std::filesystem::exists(newPath));
    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST_F(FileTest, FinishReplacesExistingFile)
{
    writeFile(1, {{makeEntry(1, 1)}});
    writeFile(2, {{makeEntry(2, 2)}, {makeEntry(3, 3)}});

    auto const result = File::read(path, 0);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(result->latestSeq, 2);
    EXPECT_EQ(result->map.size(), 2);
    EXPECT_FALSE(std::filesystem::exists(newPath));
}

TEST_F(FileTest, AbandonedWriterKeepsNewFile)
{
    {
        auto writer = File::Writer::create(path, 1, 2);
        ASSERT_TRUE(writer.has_value()) << writer.error();
        ASSERT_TRUE(writer->writeChunk(std::vector{makeEntry(1, 1)}).has_value());
    }

    EXPECT_TRUE(std::filesystem::exists(newPath));
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST_F(FileTest, FinishFailsWhenRenameFails)
{
    // A directory at the destination makes the rename fail
    std::filesystem::create_directory(path);

    auto writer = File::Writer::create(path, 1, 0);
    ASSERT_TRUE(writer.has_value()) << writer.error();

    auto const result = std::move(writer).value().finish();
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), testing::HasSubstr(newPath));
    EXPECT_TRUE(std::filesystem::is_regular_file(newPath));
    EXPECT_TRUE(std::filesystem::is_directory(path));
}

TEST(FileWriterCreateTest, NonexistentDirectoryFails)
{
    std::string const path = "/nonexistent_clio_test_dir/cache.bin";
    auto const writer = File::Writer::create(path, 1, 0);
    ASSERT_FALSE(writer.has_value());
    EXPECT_THAT(writer.error(), testing::HasSubstr(path + ".new"));
}

TEST_F(FileTest, ReadNonexistentFileFails)
{
    auto const result = File::read(path, 0);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), testing::HasSubstr(path));
}

struct FileMinLatestSeqTestBundle {
    std::string testName;
    std::uint32_t minLatestSeq;
    bool shouldSucceed;
};

struct FileMinLatestSeqTest : testing::TestWithParam<FileMinLatestSeqTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    FileMinLatestSeqTestGroup,
    FileMinLatestSeqTest,
    testing::Values(
        FileMinLatestSeqTestBundle{.testName = "Zero", .minLatestSeq = 0, .shouldSucceed = true},
        FileMinLatestSeqTestBundle{
            .testName = "Lower",
            .minLatestSeq = kGoldenLatestSeq - 1,
            .shouldSucceed = true
        },
        FileMinLatestSeqTestBundle{
            .testName = "Equal",
            .minLatestSeq = kGoldenLatestSeq,
            .shouldSucceed = true
        },
        FileMinLatestSeqTestBundle{
            .testName = "Greater",
            .minLatestSeq = kGoldenLatestSeq + 1,
            .shouldSucceed = false
        },
        FileMinLatestSeqTestBundle{
            .testName = "Max",
            .minLatestSeq = std::numeric_limits<std::uint32_t>::max(),
            .shouldSucceed = false
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(FileMinLatestSeqTest, Validate)
{
    auto const data = goldenFile();
    auto const result = File::deserialize(asBytes(data), GetParam().minLatestSeq);
    if (GetParam().shouldSucceed) {
        ASSERT_TRUE(result.has_value()) << result.error();
        EXPECT_EQ(*result, goldenData());
    } else {
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(
            result.error(),
            fmt::format(
                "Latest sequence {} in the cache file is lower than the minimum {}",
                kGoldenLatestSeq,
                GetParam().minLatestSeq
            )
        );
    }
}

TEST(FileDeserializeTest, TruncatedFileFails)
{
    auto const data = goldenFile();
    for (std::size_t size = 0; size < data.size(); ++size) {
        SCOPED_TRACE(size);
        auto const result = File::deserialize(asBytes(std::string_view{data}.substr(0, size)), 0);
        ASSERT_FALSE(result.has_value());
    }
}

struct FileSeparatorTest : testing::TestWithParam<std::size_t> {};

INSTANTIATE_TEST_SUITE_P(
    FileSeparatorTestGroup,
    FileSeparatorTest,
    testing::Range(std::size_t{0}, kSeparator.size())
);

TEST_P(FileSeparatorTest, NonZeroSeparatorByteFails)
{
    auto data = goldenFile();
    data[kSeparatorOffset + GetParam()] = '\x80';

    auto const result = File::deserialize(asBytes(data), 0);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "File separator at offset 12 is not all zeros");
}

struct FileCorruptionTestBundle {
    std::string testName;
    std::function<std::string()> makeData;
    std::string expectedError;
};

struct FileCorruptionTest : testing::TestWithParam<FileCorruptionTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    FileCorruptionTestGroup,
    FileCorruptionTest,
    testing::Values(
        FileCorruptionTestBundle{
            .testName = "Empty",
            .makeData = [] { return std::string{}; },
            .expectedError = "Failed to read file version: Not enough data"
        },
        FileCorruptionTestBundle{
            .testName = "VersionOne",
            .makeData =
                [] {
                    auto data = goldenFile();
                    writeLittleEndianAt(data, 0, std::uint32_t{1});
                    return data;
                },
            .expectedError = "Unsupported cache file version 1, expected 2"
        },
        FileCorruptionTestBundle{
            .testName = "VersionThree",
            .makeData =
                [] {
                    auto data = goldenFile();
                    writeLittleEndianAt(data, 0, std::uint32_t{3});
                    return data;
                },
            .expectedError = "Unsupported cache file version 3, expected 2"
        },
        FileCorruptionTestBundle{
            .testName = "NumChunksMax",
            .makeData =
                [] {
                    auto data = goldenFile();
                    writeLittleEndianAt(
                        data, kNumChunksOffset, std::numeric_limits<std::uint32_t>::max()
                    );
                    return data;
                },
            .expectedError = "File chunk count 4294967295 doesn't fit in the 219 remaining bytes"
        },
        FileCorruptionTestBundle{
            // 219 remaining bytes minus the file hash fit at most 3 minimal 52-byte chunks
            .testName = "NumChunksOneMoreThanFits",
            .makeData =
                [] {
                    auto data = goldenFile();
                    writeLittleEndianAt(data, kNumChunksOffset, std::uint32_t{4});
                    return data;
                },
            .expectedError = "File chunk count 4 doesn't fit in the 219 remaining bytes"
        },
        FileCorruptionTestBundle{
            .testName = "NoRoomForFileHash",
            .makeData =
                [] {
                    auto data = goldenFile();
                    data.resize(kFirstChunkOffset + kHashSize - 1);
                    writeLittleEndianAt(data, kNumChunksOffset, std::uint32_t{0});
                    return data;
                },
            .expectedError = "File chunk count 0 doesn't fit in the 31 remaining bytes"
        },
        FileCorruptionTestBundle{
            .testName = "FewerChunksThanDeclared",
            .makeData =
                [] {
                    return buildFile(
                        1,
                        {serializeChunk(goldenChunk0Entries()),
                         serializeChunk(goldenChunk1Entries())},
                        3
                    );
                },
            .expectedError = "Failed to read chunk 2: "
        },
        FileCorruptionTestBundle{
            .testName = "MoreChunksThanDeclared",
            .makeData =
                [] {
                    return buildFile(
                        1,
                        {serializeChunk(goldenChunk0Entries()),
                         serializeChunk(goldenChunk1Entries())},
                        1
                    );
                },
            .expectedError =
                "Expected only the 32-byte file hash after 1 chunks, but 127 bytes remain"
        },
        FileCorruptionTestBundle{
            .testName = "TrailingByte",
            .makeData = [] { return goldenFile() + "x"; },
            .expectedError =
                "Expected only the 32-byte file hash after 2 chunks, but 33 bytes remain"
        },
        FileCorruptionTestBundle{
            .testName = "KeysOutOfOrderAcrossChunks",
            .makeData =
                [] {
                    return buildFile(
                        1, {serializeChunk({makeEntry(2, 1)}), serializeChunk({makeEntry(1, 1)})}
                    );
                },
            .expectedError = "Keys are not strictly ascending across chunks: the first key of "
                             "chunk 1 is not greater than the last key before it"
        },
        FileCorruptionTestBundle{
            .testName = "DuplicateKeyAcrossChunks",
            .makeData =
                [] {
                    return buildFile(
                        1,
                        {serializeChunk({makeEntry(1, 1), makeEntry(2, 1)}),
                         serializeChunk({makeEntry(2, 2), makeEntry(3, 2)})}
                    );
                },
            .expectedError = "Keys are not strictly ascending across chunks: the first key of "
                             "chunk 1 is not greater than the last key before it"
        },
        FileCorruptionTestBundle{
            .testName = "KeysOutOfOrderAcrossEmptyChunk",
            .makeData =
                [] {
                    return buildFile(
                        1,
                        {serializeChunk({makeEntry(2, 1)}),
                         serializeChunk({}),
                         serializeChunk({makeEntry(1, 1)})}
                    );
                },
            .expectedError = "Keys are not strictly ascending across chunks: the first key of "
                             "chunk 2 is not greater than the last key before it"
        },
        FileCorruptionTestBundle{
            .testName = "LatestSeqChanged",
            .makeData =
                [] {
                    auto data = goldenFile();
                    writeLittleEndianAt(data, kLatestSeqOffset, kGoldenLatestSeq + 1);
                    return data;
                },
            .expectedError = "File hash mismatch"
        },
        FileCorruptionTestBundle{
            .testName = "ChunkByteChanged",
            .makeData =
                [] {
                    // The last blob byte of chunk 1
                    return withFlippedBit(goldenFile(), kGoldenFileHashOffset - kHashSize - 1);
                },
            .expectedError = "Failed to read chunk 1: Chunk hash mismatch"
        },
        FileCorruptionTestBundle{
            .testName = "ChunkReplacedByValidChunk",
            .makeData =
                [] {
                    // A consistent chunk with a different hash is caught by the file hash only
                    auto data = goldenFile();
                    auto entries = goldenChunk1Entries();
                    entries.front().entry.seq += 1;
                    auto const chunk = serializeChunk(entries);
                    data.replace(kGoldenChunk1Offset, chunk.size(), chunk);
                    return data;
                },
            .expectedError = "File hash mismatch"
        },
        FileCorruptionTestBundle{
            .testName = "FileHashChanged",
            .makeData = [] { return withFlippedBit(goldenFile(), kGoldenFileHashOffset); },
            .expectedError = "File hash mismatch"
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(FileCorruptionTest, Fails)
{
    auto const data = GetParam().makeData();

    auto const result = File::deserialize(asBytes(data), 0);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), testing::StartsWith(GetParam().expectedError));
}

struct FileAssertTest : FileTest, common::util::WithMockAssert {};

TEST_F(FileAssertTest, TooManyChunks)
{
    auto writer = File::Writer::create(path, 1, 1);
    ASSERT_TRUE(writer.has_value()) << writer.error();
    ASSERT_TRUE(writer->writeChunk(std::vector{makeEntry(1, 1)}).has_value());

    EXPECT_CLIO_ASSERT_FAIL_WITH_MESSAGE(
        { [[maybe_unused]] auto const unused = writer->writeChunk(std::vector{makeEntry(2, 1)}); },
        "more chunks than the 1 declared"
    );
}

TEST_F(FileAssertTest, FinishWithTooFewChunks)
{
    auto writer = File::Writer::create(path, 1, 2);
    ASSERT_TRUE(writer.has_value()) << writer.error();
    ASSERT_TRUE(writer->writeChunk(std::vector{makeEntry(1, 1)}).has_value());

    EXPECT_CLIO_ASSERT_FAIL_WITH_MESSAGE(
        { [[maybe_unused]] auto const unused = std::move(writer).value().finish(); },
        "after 1 chunks, but the header declares 2"
    );
}
