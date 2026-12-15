#include "data/Types.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/Chunk.hpp"
#include "data/cache/impl/LittleEndian.hpp"
#include "data/cache/impl/NetworkMessage.hpp"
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
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace data::cache;
using namespace data::cache::impl;

namespace {

constexpr std::uint32_t kVersion = 2;
constexpr std::uint32_t kMarkerLast = 0;
constexpr std::uint32_t kMarkerMore = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t kHashSize = xrpl::uint256::kBytes;
constexpr std::size_t kCurrentSeqOffset = sizeof(std::uint32_t);
constexpr std::size_t kChunkOffset = 2 * sizeof(std::uint32_t);

// The golden message: currentSeq = 0x11223344 and the chunk from ChunkTest.GoldenBytes
constexpr std::uint32_t kGoldenCurrentSeq = 0x11223344u;
constexpr std::string_view kGoldenPrefixHex =
    "02000000"   // version = 2
    "44332211";  // currentSeq = 0x11223344
constexpr std::string_view kGoldenChunkHex =
    "02000000"                                                          // numItems = 2
    "00000000000000000000000000000000"                                  // separator
    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"  // key 0
    "04030201"                                                          // seq 0 = 0x01020304
    "00000000"                                                          // blobSize 0 = 0
    "e0e1e2e3e4e5e6e7e8e9eaebecedeeeff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"  // key 1
    "efbeadde"                                                          // seq 1 = 0xDEADBEEF
    "03000000"                                                          // blobSize 1 = 3
    "aabbcc"                                                            // blob 1
    // shasum -a 256 over the chunk bytes above
    "c6f001630f2a4f06beff1ce5a204fbef42f2bb2845d99b775d923a6698c6eccc";

constexpr std::size_t kGoldenChunkSize = kGoldenChunkHex.size() / 2;
constexpr std::size_t kGoldenMarkerOffset = kChunkOffset + kGoldenChunkSize;
constexpr std::size_t kGoldenHashOffset = kGoldenMarkerOffset + sizeof(std::uint32_t);

[[nodiscard]] std::vector<KeyValue>
goldenEntries()
{
    return {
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
}

// The golden message with Continuation::More
[[nodiscard]] std::string
goldenMessage()
{
    return hexStringToBinaryString(
        std::string{kGoldenPrefixHex} + std::string{kGoldenChunkHex} +
        "ffffffff"  // continuation = More
        // shasum -a 256 over "02000000" "44332211" + the chunk hash + "ffffffff"
        "81232288c5381da61013285abf53369c83b959e87deb0c6363ca7920c66d9507"
    );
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
 * Builds a message from an already encoded chunk with a correct message hash, independently of
 * NetworkMessage, so any marker value can be used.
 */
[[nodiscard]] std::string
buildMessage(std::uint32_t currentSeq, std::string const& chunk, std::uint32_t marker)
{
    std::string hashInput;
    appendLittleEndian(hashInput, kVersion);
    appendLittleEndian(hashInput, currentSeq);
    hashInput += chunk.substr(chunk.size() - kHashSize);
    appendLittleEndian(hashInput, marker);

    std::string data;
    appendLittleEndian(data, kVersion);
    appendLittleEndian(data, currentSeq);
    data += chunk;
    appendLittleEndian(data, marker);
    auto const hash = util::sha256sum(hashInput);
    data.append(reinterpret_cast<char const*>(hash.data()), kHashSize);
    return data;
}

}  // namespace

TEST(NetworkMessageTest, GoldenBytesMore)
{
    auto const data =
        NetworkMessage::serialize(kGoldenCurrentSeq, goldenEntries(), Continuation::More);
    EXPECT_EQ(data, goldenMessage());

    auto const result = NetworkMessage::deserialize(data);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(
        *result,
        (DeserializedNetworkMessage{
            .currentSeq = kGoldenCurrentSeq,
            .entries = goldenEntries(),
            .continuation = Continuation::More,
        })
    );
}

TEST(NetworkMessageTest, GoldenBytesLast)
{
    auto const expected = hexStringToBinaryString(
        std::string{kGoldenPrefixHex} + std::string{kGoldenChunkHex} +
        "00000000"  // continuation = Last
        // shasum -a 256 over "02000000" "44332211" + the chunk hash + "00000000"
        "0a55ba28539f3558b75837362c2044a53e12510b2d831ab484b09b309090a932"
    );

    auto const data =
        NetworkMessage::serialize(kGoldenCurrentSeq, goldenEntries(), Continuation::Last);
    EXPECT_EQ(data, expected);
}

TEST(NetworkMessageTest, GoldenBytesEmptyLast)
{
    std::string const hex =
        "02000000"                          // version = 2
        "44332211"                          // currentSeq = 0x11223344
        "00000000"                          // numItems = 0
        "00000000000000000000000000000000"  // separator
        // shasum -a 256 over the chunk bytes above
        "de47c9b27eb8d300dbb5f2c353e632c393262cf06340c4fa7f1b40c4cbd36f90"
        "00000000"  // continuation = Last
        // shasum -a 256 over "02000000" "44332211" + the chunk hash + "00000000"
        "75aeedf8c1425ef8652a7b849d507a65280cdbedb0ba6497e550baae6e194a24";

    auto const data = NetworkMessage::serialize(kGoldenCurrentSeq, {}, Continuation::Last);
    EXPECT_EQ(data, hexStringToBinaryString(hex));

    auto const result = NetworkMessage::deserialize(data);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(result->currentSeq, kGoldenCurrentSeq);
    EXPECT_TRUE(result->entries.empty());
    EXPECT_EQ(result->continuation, Continuation::Last);
}

struct NetworkMessageRoundTripTestBundle {
    std::string testName;
    std::uint32_t currentSeq;
    std::vector<KeyValue> entries;
    Continuation continuation;
};

struct NetworkMessageRoundTripTest : testing::TestWithParam<NetworkMessageRoundTripTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    NetworkMessageRoundTripTestGroup,
    NetworkMessageRoundTripTest,
    testing::Values(
        NetworkMessageRoundTripTestBundle{
            .testName = "EmptyLast",
            .currentSeq = 1,
            .entries = {},
            .continuation = Continuation::Last
        },
        NetworkMessageRoundTripTestBundle{
            .testName = "OneEntryLast",
            .currentSeq = 2,
            .entries = {makeEntry(1, 1, makeBlob(10))},
            .continuation = Continuation::Last
        },
        NetworkMessageRoundTripTestBundle{
            .testName = "OneEntryMore",
            .currentSeq = 3,
            .entries = {makeEntry(1, 1)},
            .continuation = Continuation::More
        },
        NetworkMessageRoundTripTestBundle{
            .testName = "ManyEntriesMore",
            .currentSeq = std::numeric_limits<std::uint32_t>::max(),
            .entries =
                {makeEntry(1, 1, makeBlob(3)),
                 makeEntry(2, 2, makeBlob(1024, 5)),
                 makeEntry(3, std::numeric_limits<std::uint32_t>::max())},
            .continuation = Continuation::More
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(NetworkMessageRoundTripTest, RoundTrip)
{
    auto const& [testName, currentSeq, entries, continuation] = GetParam();
    auto const data = NetworkMessage::serialize(currentSeq, entries, continuation);

    auto const result = NetworkMessage::deserialize(data);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(
        *result,
        (DeserializedNetworkMessage{
            .currentSeq = currentSeq,
            .entries = entries,
            .continuation = continuation,
        })
    );
}

TEST(NetworkMessageTest, TruncatedMessageFails)
{
    auto const data = goldenMessage();
    for (std::size_t size = 0; size < data.size(); ++size) {
        SCOPED_TRACE(size);
        auto const result = NetworkMessage::deserialize(std::string_view{data}.substr(0, size));
        ASSERT_FALSE(result.has_value());
    }
}

struct NetworkMessageCorruptionTestBundle {
    std::string testName;
    std::function<std::string()> makeData;
    std::string expectedError;
};

struct NetworkMessageCorruptionTest : testing::TestWithParam<NetworkMessageCorruptionTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    NetworkMessageCorruptionTestGroup,
    NetworkMessageCorruptionTest,
    testing::Values(
        NetworkMessageCorruptionTestBundle{
            .testName = "Empty",
            .makeData = [] { return std::string{}; },
            .expectedError = "Failed to read network message version: Not enough data"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "VersionOne",
            .makeData =
                [] {
                    auto data = goldenMessage();
                    writeLittleEndianAt(data, 0, std::uint32_t{1});
                    return data;
                },
            .expectedError = "Unsupported network message version 1, expected 2"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "VersionThree",
            .makeData =
                [] {
                    auto data = goldenMessage();
                    writeLittleEndianAt(data, 0, std::uint32_t{3});
                    return data;
                },
            .expectedError = "Unsupported network message version 3, expected 2"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "MarkerOne",
            .makeData = [] { return buildMessage(1, Chunk::serialize(goldenEntries()).take(), 1); },
            .expectedError = "Invalid network message continuation 0x1, expected 0x0 or 0xffffffff"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "MarkerAlmostMax",
            .makeData =
                [] {
                    return buildMessage(
                        1, Chunk::serialize(goldenEntries()).take(), kMarkerMore - 1
                    );
                },
            .expectedError =
                "Invalid network message continuation 0xfffffffe, expected 0x0 or 0xffffffff"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "MarkerHighBitOnly",
            .makeData =
                [] {
                    return buildMessage(
                        1, Chunk::serialize(goldenEntries()).take(), std::uint32_t{0x80000000u}
                    );
                },
            .expectedError =
                "Invalid network message continuation 0x80000000, expected 0x0 or 0xffffffff"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "EmptyChunkWithMore",
            .makeData = [] { return buildMessage(1, Chunk::serialize({}).take(), kMarkerMore); },
            .expectedError = "Network message has an empty chunk but claims more data follows"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "CurrentSeqChanged",
            .makeData =
                [] {
                    auto data = goldenMessage();
                    writeLittleEndianAt(data, kCurrentSeqOffset, kGoldenCurrentSeq - 1);
                    return data;
                },
            .expectedError = "Network message hash mismatch"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "MarkerChangedToOtherValidValue",
            .makeData =
                [] {
                    auto data = goldenMessage();
                    writeLittleEndianAt(data, kGoldenMarkerOffset, kMarkerLast);
                    return data;
                },
            .expectedError = "Network message hash mismatch"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "ChunkByteChanged",
            .makeData =
                [] {
                    // The last blob byte of the chunk
                    return withFlippedBit(goldenMessage(), kGoldenMarkerOffset - kHashSize - 1);
                },
            .expectedError = "Failed to read network message chunk: Chunk hash mismatch"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "ChunkReplacedByValidChunk",
            .makeData =
                [] {
                    // A consistent chunk with a different hash is caught by the message hash only
                    auto data = goldenMessage();
                    auto entries = goldenEntries();
                    entries.back().entry.seq += 1;
                    auto const chunk = Chunk::serialize(entries).take();
                    data.replace(kChunkOffset, chunk.size(), chunk);
                    return data;
                },
            .expectedError = "Network message hash mismatch"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "MessageHashChanged",
            .makeData = [] { return withFlippedBit(goldenMessage(), kGoldenHashOffset); },
            .expectedError = "Network message hash mismatch"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "TrailingByte",
            .makeData = [] { return goldenMessage() + "x"; },
            .expectedError = "Expected only the 32-byte network message hash after the "
                             "continuation, but 33 bytes remain"
        },
        NetworkMessageCorruptionTestBundle{
            .testName = "TwoMessagesBackToBack",
            .makeData = [] { return goldenMessage() + goldenMessage(); },
            .expectedError = "Expected only the 32-byte network message hash after the "
                             "continuation, but 211 bytes remain"
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(NetworkMessageCorruptionTest, Fails)
{
    auto const data = GetParam().makeData();

    auto const result = NetworkMessage::deserialize(data);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), testing::StartsWith(GetParam().expectedError));
}

struct NetworkMessageAssertTest : common::util::WithMockAssert {};

TEST_F(NetworkMessageAssertTest, SerializeEmptyWithMore)
{
    EXPECT_CLIO_ASSERT_FAIL_WITH_MESSAGE(
        {
            [[maybe_unused]] auto const unused =
                NetworkMessage::serialize(1, {}, Continuation::More);
        },
        "empty network message must be the last one"
    );
}

TEST_F(NetworkMessageAssertTest, SerializeKeysOutOfOrder)
{
    std::vector const entries{makeEntry(2, 1), makeEntry(1, 1)};
    EXPECT_CLIO_ASSERT_FAIL_WITH_MESSAGE(
        {
            [[maybe_unused]] auto const unused =
                NetworkMessage::serialize(1, entries, Continuation::Last);
        },
        "not strictly ascending at entry 1"
    );
}
