#include "data/Types.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/ByteReader.hpp"
#include "data/cache/impl/Chunk.hpp"
#include "data/cache/impl/LittleEndian.hpp"
#include "data/cache/impl/Separator.hpp"
#include "util/MockAssert.hpp"
#include "util/NameGenerator.hpp"
#include "util/Shasum.hpp"
#include "util/StringUtils.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace data::cache;
using namespace data::cache::impl;
using namespace std::string_view_literals;

namespace {

constexpr std::size_t kSeparatorOffset = sizeof(std::uint32_t);
constexpr std::size_t kFirstEntryOffset = kSeparatorOffset + kSeparator.size();
constexpr std::size_t kKeySize = xrpl::uint256::kBytes;
constexpr std::size_t kEntryFixedSize = kKeySize + (2 * sizeof(std::uint32_t));
constexpr std::size_t kHashSize = xrpl::uint256::kBytes;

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

[[nodiscard]] std::string
serialize(std::vector<KeyValue> const& entries)
{
    return Chunk::serialize(entries).take();
}

template <EncodableInteger T>
void
writeLittleEndianAt(std::string& data, std::size_t offset, T value)
{
    auto const bytes = toLittleEndian(value);
    data.replace(offset, bytes.size(), reinterpret_cast<char const*>(bytes.data()), bytes.size());
}

[[nodiscard]] std::string
withRecomputedHash(std::string data)
{
    auto const contentSize = data.size() - kHashSize;
    auto const hash = util::sha256sum(std::string_view{data}.substr(0, contentSize));
    data.replace(contentSize, kHashSize, reinterpret_cast<char const*>(hash.data()), kHashSize);
    return data;
}

[[nodiscard]] std::string
withFlippedBit(std::string data, std::size_t offset)
{
    data[offset] = static_cast<char>(data[offset] ^ 0x01);
    return data;
}

// Three entries with empty blobs, so entry i starts at kFirstEntryOffset + i * kEntryFixedSize
[[nodiscard]] std::string
makeChunkWithEmptyBlobs()
{
    return serialize({makeEntry(1, 10), makeEntry(2, 20), makeEntry(3, 30)});
}

[[nodiscard]] std::size_t
emptyBlobEntryOffset(std::size_t index)
{
    return kFirstEntryOffset + (index * kEntryFixedSize);
}

[[nodiscard]] std::string
makeChunkWithBlobs()
{
    return serialize({
        makeEntry(1, 10, makeBlob(5)),
        makeEntry(2, 20, makeBlob(7, 1)),
        makeEntry(3, 30, makeBlob(3, 2)),
    });
}

[[nodiscard]] std::vector<KeyValue>
makeManyEntries()
{
    static constexpr std::uint32_t kCount = 1000;
    std::vector<KeyValue> entries;
    entries.reserve(kCount);
    for (std::uint32_t i = 0; i < kCount; ++i)
        entries.push_back(makeEntry(i * 7, i, makeBlob(i % 50, static_cast<unsigned char>(i))));
    return entries;
}

}  // namespace

TEST(ChunkTest, GoldenBytes)
{
    std::vector<KeyValue> const entries{
        KeyValue{
            .key =
                xrpl::uint256{"000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F"},
            .entry = CacheEntry{.seq = 0x01020304u, .blob = {}},
        },
        KeyValue{
            .key =
                xrpl::uint256{"E0E1E2E3E4E5E6E7E8E9EAEBECEDEEEFF0F1F2F3F4F5F6F7F8F9FAFBFCFDFEFF"},
            .entry = CacheEntry{.seq = 0xDEADBEEFu, .blob = {0xAA, 0xBB, 0xCC}},
        },
    };
    std::string const contentHex =
        "02000000"                                                          // numItems = 2
        "00000000000000000000000000000000"                                  // separator
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"  // key 0
        "04030201"                                                          // seq 0 = 0x01020304
        "00000000"                                                          // blobSize 0 = 0
        "e0e1e2e3e4e5e6e7e8e9eaebecedeeeff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"  // key 1
        "efbeadde"                                                          // seq 1 = 0xDEADBEEF
        "03000000"                                                          // blobSize 1 = 3
        "aabbcc";                                                           // blob 1
    // shasum -a 256 over the content bytes above
    std::string const hashHex = "c6f001630f2a4f06beff1ce5a204fbef42f2bb2845d99b775d923a6698c6eccc";

    auto const chunk = Chunk::serialize(entries);
    auto const data = chunk.data();
    EXPECT_EQ(data, hexStringToBinaryString(contentHex + hashHex));
    EXPECT_EQ(chunk.hash(), xrpl::uint256{std::string_view{hashHex}});
    EXPECT_EQ(
        chunk.hash(), binaryStringToUint256(std::string{data.substr(data.size() - kHashSize)})
    );

    ByteReader reader{data};
    auto const result = Chunk::deserialize(reader);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(result->entries, entries);
    EXPECT_EQ(result->hash, chunk.hash());
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ChunkTest, GoldenBytesEmpty)
{
    std::string const contentHex =
        "00000000"                           // numItems = 0
        "00000000000000000000000000000000";  // separator
    // shasum -a 256 over the content bytes above
    std::string const hashHex = "de47c9b27eb8d300dbb5f2c353e632c393262cf06340c4fa7f1b40c4cbd36f90";

    auto const chunk = Chunk::serialize({});
    EXPECT_EQ(chunk.data(), hexStringToBinaryString(contentHex + hashHex));
    EXPECT_EQ(chunk.hash(), xrpl::uint256{std::string_view{hashHex}});
}

TEST(ChunkTest, TakeReturnsData)
{
    auto chunk = Chunk::serialize(std::vector{makeEntry(1, 2, makeBlob(3))});
    std::string const expected{chunk.data()};
    EXPECT_EQ(std::move(chunk).take(), expected);
}

struct ChunkRoundTripTestBundle {
    std::string testName;
    std::vector<KeyValue> entries;
};

struct ChunkRoundTripTest : testing::TestWithParam<ChunkRoundTripTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    ChunkRoundTripTestGroup,
    ChunkRoundTripTest,
    testing::Values(
        ChunkRoundTripTestBundle{.testName = "Empty", .entries = {}},
        ChunkRoundTripTestBundle{
            .testName = "SingleEntry",
            .entries = {makeEntry(42, 7, makeBlob(10))}
        },
        ChunkRoundTripTestBundle{.testName = "EmptyBlob", .entries = {makeEntry(42, 7)}},
        ChunkRoundTripTestBundle{.testName = "ManyEntries", .entries = makeManyEntries()},
        ChunkRoundTripTestBundle{
            .testName = "LargeBlob",
            .entries =
                {makeEntry(1, 1, makeBlob(3)),
                 makeEntry(2, 2, makeBlob(1024 * 1024, 5)),
                 makeEntry(3, 3)}
        },
        ChunkRoundTripTestBundle{
            .testName = "HighBits",
            .entries =
                {makeEntry(0x8000000000000001u, 0x80000000u, makeBlob(0x80)),
                 makeEntry(0xFFFFFFFFFFFFFF00u, 0xFFFFFFFFu, makeBlob(0xFF, 0x80)),
                 KeyValue{
                     .key =
                         xrpl::uint256{
                             "FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF"
                         },
                     .entry = CacheEntry{.seq = 0xFF00FF00u, .blob = makeBlob(0x1FF, 0xFF)}
                 }}
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(ChunkRoundTripTest, RoundTrip)
{
    auto const& entries = GetParam().entries;
    auto const chunk = Chunk::serialize(entries);

    ByteReader reader{chunk.data()};
    auto const result = Chunk::deserialize(reader);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(reader.remaining(), 0);
    EXPECT_EQ(result->entries, entries);
    EXPECT_EQ(result->hash, chunk.hash());
}

TEST(ChunkTest, BackToBackChunksAreReadSequentially)
{
    std::vector const first{makeEntry(1, 1, makeBlob(4)), makeEntry(2, 2)};
    std::vector<KeyValue> const second{};
    std::vector const third{makeEntry(1, 3, makeBlob(9, 1))};

    auto const firstChunk = Chunk::serialize(first);
    auto const secondChunk = Chunk::serialize(second);
    auto const thirdChunk = Chunk::serialize(third);
    auto const tail = "tail"sv;

    std::string data;
    data += firstChunk.data();
    data += secondChunk.data();
    data += thirdChunk.data();
    data += tail;

    ByteReader reader{data};
    auto const firstResult = Chunk::deserialize(reader);
    ASSERT_TRUE(firstResult.has_value()) << firstResult.error();
    EXPECT_EQ(firstResult->entries, first);
    EXPECT_EQ(firstResult->hash, firstChunk.hash());
    EXPECT_EQ(reader.position(), firstChunk.data().size());

    auto const secondResult = Chunk::deserialize(reader);
    ASSERT_TRUE(secondResult.has_value()) << secondResult.error();
    EXPECT_EQ(secondResult->entries, second);
    EXPECT_EQ(secondResult->hash, secondChunk.hash());
    EXPECT_EQ(reader.position(), firstChunk.data().size() + secondChunk.data().size());

    auto const thirdResult = Chunk::deserialize(reader);
    ASSERT_TRUE(thirdResult.has_value()) << thirdResult.error();
    EXPECT_EQ(thirdResult->entries, third);
    EXPECT_EQ(thirdResult->hash, thirdChunk.hash());

    EXPECT_EQ(reader.remaining(), tail.size());
    auto const rest = reader.readBytes(tail.size());
    ASSERT_TRUE(rest.has_value()) << rest.error();
    EXPECT_EQ(std::string_view(reinterpret_cast<char const*>(rest->data()), rest->size()), tail);
}

TEST(ChunkTest, TruncatedChunkFails)
{
    auto const data = makeChunkWithBlobs();
    for (std::size_t size = 0; size < data.size(); ++size) {
        SCOPED_TRACE(size);
        ByteReader reader{std::string_view{data}.substr(0, size)};
        auto const result = Chunk::deserialize(reader);
        ASSERT_FALSE(result.has_value());
        EXPECT_THAT(
            result.error(),
            testing::AnyOf(testing::HasSubstr("Not enough data"), testing::HasSubstr("doesn't fit"))
        );
    }
}

struct ChunkSeparatorTest : testing::TestWithParam<std::size_t> {};

INSTANTIATE_TEST_SUITE_P(
    ChunkSeparatorTestGroup,
    ChunkSeparatorTest,
    testing::Range(std::size_t{0}, kSeparator.size())
);

TEST_P(ChunkSeparatorTest, NonZeroSeparatorByteFails)
{
    auto data = makeChunkWithBlobs();
    data[kSeparatorOffset + GetParam()] = '\x80';
    data = withRecomputedHash(std::move(data));

    ByteReader reader{data};
    auto const result = Chunk::deserialize(reader);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Chunk separator at offset 4 is not all zeros");
}

struct ChunkCorruptionTestBundle {
    std::string testName;
    std::function<std::string()> makeData;
    std::string expectedError;
};

struct ChunkCorruptionTest : testing::TestWithParam<ChunkCorruptionTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    ChunkCorruptionTestGroup,
    ChunkCorruptionTest,
    testing::Values(
        ChunkCorruptionTestBundle{
            .testName = "PayloadBitFlip",
            .makeData =
                [] {
                    auto data = makeChunkWithBlobs();
                    auto const lastBlobByte = data.size() - kHashSize - 1;
                    return withFlippedBit(std::move(data), lastBlobByte);
                },
            .expectedError = "Chunk hash mismatch"
        },
        ChunkCorruptionTestBundle{
            .testName = "StoredHashBitFlip",
            .makeData =
                [] {
                    auto data = makeChunkWithBlobs();
                    auto const lastHashByte = data.size() - 1;
                    return withFlippedBit(std::move(data), lastHashByte);
                },
            .expectedError = "Chunk hash mismatch"
        },
        ChunkCorruptionTestBundle{
            .testName = "NumItemsTooSmall",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    writeLittleEndianAt(data, 0, std::uint32_t{2});
                    return data;
                },
            .expectedError = "Chunk hash mismatch"
        },
        ChunkCorruptionTestBundle{
            .testName = "NumItemsMax",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    writeLittleEndianAt(data, 0, std::numeric_limits<std::uint32_t>::max());
                    return withRecomputedHash(std::move(data));
                },
            .expectedError = "Chunk item count 4294967295 doesn't fit in the 152 remaining bytes"
        },
        ChunkCorruptionTestBundle{
            .testName = "NumItemsOneMoreThanFits",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    writeLittleEndianAt(data, 0, std::uint32_t{4});
                    return withRecomputedHash(std::move(data));
                },
            .expectedError = "Chunk item count 4 doesn't fit in the 152 remaining bytes"
        },
        ChunkCorruptionTestBundle{
            .testName = "BlobSizeMax",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    writeLittleEndianAt(
                        data,
                        emptyBlobEntryOffset(0) + kKeySize + 4,
                        std::numeric_limits<std::uint32_t>::max()
                    );
                    return withRecomputedHash(std::move(data));
                },
            .expectedError = "Failed to read blob of entry 0: Not enough data"
        },
        ChunkCorruptionTestBundle{
            .testName = "BlobSizeOneMoreThanRemaining",
            .makeData =
                [] {
                    // The last blob claims the hash and one byte more
                    auto data = makeChunkWithEmptyBlobs();
                    writeLittleEndianAt(
                        data,
                        emptyBlobEntryOffset(2) + kKeySize + 4,
                        static_cast<std::uint32_t>(kHashSize + 1)
                    );
                    return data;
                },
            .expectedError = "Failed to read blob of entry 2: Not enough data"
        },
        ChunkCorruptionTestBundle{
            .testName = "BlobSizeSwallowsHash",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    writeLittleEndianAt(
                        data,
                        emptyBlobEntryOffset(2) + kKeySize + 4,
                        static_cast<std::uint32_t>(kHashSize)
                    );
                    return data;
                },
            .expectedError = "Failed to read chunk hash: Not enough data"
        },
        ChunkCorruptionTestBundle{
            .testName = "KeysOutOfOrder",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    auto const key0 = data.substr(emptyBlobEntryOffset(0), kKeySize);
                    auto const key1 = data.substr(emptyBlobEntryOffset(1), kKeySize);
                    data.replace(emptyBlobEntryOffset(0), kKeySize, key1);
                    data.replace(emptyBlobEntryOffset(1), kKeySize, key0);
                    return withRecomputedHash(std::move(data));
                },
            .expectedError = "Keys are not strictly ascending at entry 1"
        },
        ChunkCorruptionTestBundle{
            .testName = "LastKeyOutOfOrder",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    auto const key0 = data.substr(emptyBlobEntryOffset(0), kKeySize);
                    data.replace(emptyBlobEntryOffset(2), kKeySize, key0);
                    return withRecomputedHash(std::move(data));
                },
            .expectedError = "Keys are not strictly ascending at entry 2"
        },
        ChunkCorruptionTestBundle{
            .testName = "DuplicateKeys",
            .makeData =
                [] {
                    auto data = makeChunkWithEmptyBlobs();
                    auto const key0 = data.substr(emptyBlobEntryOffset(0), kKeySize);
                    data.replace(emptyBlobEntryOffset(1), kKeySize, key0);
                    return withRecomputedHash(std::move(data));
                },
            .expectedError = "Keys are not strictly ascending at entry 1"
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(ChunkCorruptionTest, Fails)
{
    auto const data = GetParam().makeData();

    ByteReader reader{data};
    auto const result = Chunk::deserialize(reader);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), testing::StartsWith(GetParam().expectedError));
}

struct ChunkAssertTest : common::util::WithMockAssert {};

TEST_F(ChunkAssertTest, SerializeKeysOutOfOrder)
{
    std::vector const entries{makeEntry(2, 1), makeEntry(1, 1)};
    EXPECT_CLIO_ASSERT_FAIL_WITH_MESSAGE(
        { [[maybe_unused]] auto const unused = Chunk::serialize(entries); },
        "not strictly ascending at entry 1"
    );
}

TEST_F(ChunkAssertTest, SerializeDuplicateKeys)
{
    std::vector const entries{makeEntry(1, 1), makeEntry(2, 1), makeEntry(2, 2)};
    EXPECT_CLIO_ASSERT_FAIL_WITH_MESSAGE(
        { [[maybe_unused]] auto const unused = Chunk::serialize(entries); },
        "not strictly ascending at entry 2"
    );
}
