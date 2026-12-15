#include "data/cache/impl/ByteReader.hpp"
#include "data/cache/impl/ByteWriter.hpp"
#include "util/MockAssert.hpp"

#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

using namespace data::cache::impl;
using namespace std::string_view_literals;

namespace {

[[nodiscard]] std::string_view
asString(std::span<std::byte const> bytes)
{
    return {reinterpret_cast<char const*>(bytes.data()), bytes.size()};
}

}  // namespace

TEST(ByteReaderTest, SequentialReads)
{
    ByteReader reader{"abcdef"sv};
    EXPECT_EQ(reader.remaining(), 6);
    EXPECT_EQ(reader.position(), 0);

    auto const first = reader.readBytes(2);
    ASSERT_TRUE(first.has_value()) << first.error();
    EXPECT_EQ(asString(*first), "ab");
    EXPECT_EQ(reader.position(), 2);
    EXPECT_EQ(reader.remaining(), 4);

    auto const second = reader.readBytes(4);
    ASSERT_TRUE(second.has_value()) << second.error();
    EXPECT_EQ(asString(*second), "cdef");
    EXPECT_EQ(reader.position(), 6);
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadBytesReturnsViewIntoSource)
{
    std::array<std::byte, 8> const source{};
    ByteReader reader{std::span<std::byte const>{source}};

    ASSERT_TRUE(reader.readBytes(3).has_value());
    auto const bytes = reader.readBytes(4);
    ASSERT_TRUE(bytes.has_value()) << bytes.error();
    EXPECT_EQ(bytes->data(), source.data() + 3);
    EXPECT_EQ(bytes->size(), 4);
}

TEST(ByteReaderTest, ReadBytesShortReadFailsAndConsumesNothing)
{
    ByteReader reader{"abcd"sv};
    ASSERT_TRUE(reader.readBytes(1).has_value());

    auto const result = reader.readBytes(4);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Not enough data: requested 4 bytes at offset 1, but only 3 remain");
    EXPECT_EQ(reader.position(), 1);
    EXPECT_EQ(reader.remaining(), 3);

    auto const rest = reader.readBytes(3);
    ASSERT_TRUE(rest.has_value()) << rest.error();
    EXPECT_EQ(asString(*rest), "bcd");
}

TEST(ByteReaderTest, ReadBytesZeroSize)
{
    ByteReader reader{"ab"sv};

    auto const result = reader.readBytes(0);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_TRUE(result->empty());
    EXPECT_EQ(reader.position(), 0);
    EXPECT_EQ(reader.remaining(), 2);
}

TEST(ByteReaderTest, EmptySource)
{
    ByteReader reader{std::span<std::byte const>{}};
    EXPECT_EQ(reader.remaining(), 0);
    EXPECT_EQ(reader.position(), 0);

    EXPECT_TRUE(reader.readBytes(0).has_value());
    EXPECT_FALSE(reader.readBytes(1).has_value());
    EXPECT_FALSE(reader.read<std::uint32_t>().has_value());
    EXPECT_FALSE(reader.read<xrpl::uint256>().has_value());
}

TEST(ByteReaderTest, StringViewConstructorKeepsBinaryZeros)
{
    auto const source = "a\0b"sv;
    ByteReader reader{source};
    EXPECT_EQ(reader.remaining(), 3);

    auto const bytes = reader.readBytes(3);
    ASSERT_TRUE(bytes.has_value()) << bytes.error();
    EXPECT_EQ(reinterpret_cast<char const*>(bytes->data()), source.data());
    EXPECT_EQ(asString(*bytes), source);
}

TEST(ByteReaderTest, ReadIntegerGolden)
{
    ByteReader reader{"\x04\x03\x02\x01\xFF\x00\x00\x80"sv};

    auto const first = reader.read<std::uint32_t>();
    ASSERT_TRUE(first.has_value()) << first.error();
    EXPECT_EQ(*first, 0x01020304u);

    auto const second = reader.read<std::uint32_t>();
    ASSERT_TRUE(second.has_value()) << second.error();
    EXPECT_EQ(*second, 0x800000FFu);
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadIntegerRoundTripWithByteWriter)
{
    ByteWriter writer;
    writer.write(std::uint8_t{0xAB});
    writer.write(std::uint16_t{0xBEEF});
    writer.write(std::uint32_t{0xDEADBEEFu});
    writer.write(std::uint64_t{std::numeric_limits<std::uint32_t>::max()});
    writer.write(std::uint64_t{0});
    std::string const buffer = std::move(writer).take();

    ByteReader reader{buffer};
    EXPECT_EQ(reader.read<std::uint32_t>(), std::uint32_t{0xAB});
    EXPECT_EQ(reader.read<std::uint32_t>(), std::uint32_t{0xBEEF});
    EXPECT_EQ(reader.read<std::uint32_t>(), std::uint32_t{0xDEADBEEFu});
    EXPECT_EQ(reader.read<std::uint32_t>(), std::numeric_limits<std::uint32_t>::max());
    EXPECT_EQ(reader.read<std::uint32_t>(), std::uint32_t{0});
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadIntegerShortReadConsumesNothing)
{
    ByteReader reader{"\x01\x02\x03"sv};

    auto const result = reader.read<std::uint32_t>();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Not enough data: requested 4 bytes at offset 0, but only 3 remain");
    EXPECT_EQ(reader.position(), 0);
    EXPECT_EQ(reader.remaining(), 3);
}

TEST(ByteReaderTest, ReadUint256Golden)
{
    auto const source =
        "\x00\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A\x0B\x0C\x0D\x0E\x0F"
        "\x10\x11\x12\x13\x14\x15\x16\x17\x18\x19\x1A\x1B\x1C\x1D\x1E\x1F"
        "tail"sv;
    ByteReader reader{source};

    auto const result = reader.read<xrpl::uint256>();
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(
        *result, xrpl::uint256{"000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F"}
    );
    EXPECT_EQ(reader.position(), xrpl::uint256::kBytes);
    EXPECT_EQ(reader.remaining(), 4);
}

TEST(ByteReaderTest, ReadUint256RoundTripWithByteWriter)
{
    xrpl::uint256 const first{"E0E1E2E3E4E5E6E7E8E9EAEBECEDEEEFF0F1F2F3F4F5F6F7F8F9FAFBFCFDFEFF"};
    xrpl::uint256 const second{42};

    ByteWriter writer;
    writer.write(first);
    writer.write(second);
    std::string const buffer = std::move(writer).take();

    ByteReader reader{buffer};
    EXPECT_EQ(reader.read<xrpl::uint256>(), first);
    EXPECT_EQ(reader.read<xrpl::uint256>(), second);
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadUint256ShortReadConsumesNothing)
{
    std::string const source(xrpl::uint256::kBytes - 1, '\x01');
    ByteReader reader{source};

    auto const result = reader.read<xrpl::uint256>();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(
        result.error(), "Not enough data: requested 32 bytes at offset 0, but only 31 remain"
    );
    EXPECT_EQ(reader.position(), 0);
    EXPECT_EQ(reader.remaining(), 31);
}

TEST(ByteReaderTest, BytesSince)
{
    auto const source = "headerbodytail"sv;
    ByteReader reader{source};
    ASSERT_TRUE(reader.readBytes(6).has_value());

    auto const start = reader.position();
    EXPECT_TRUE(reader.bytesSince(start).empty());

    ASSERT_TRUE(reader.readBytes(4).has_value());
    auto const body = reader.bytesSince(start);
    EXPECT_EQ(asString(body), "body");
    EXPECT_EQ(reinterpret_cast<char const*>(body.data()), source.data() + start);

    EXPECT_EQ(asString(reader.bytesSince(0)), "headerbody");
}

struct ByteReaderAssertTest : common::util::WithMockAssert {};

TEST_F(ByteReaderAssertTest, BytesSinceStartPastPosition)
{
    ByteReader reader{"abc"sv};
    ASSERT_TRUE(reader.readBytes(1).has_value());

    EXPECT_CLIO_ASSERT_FAIL({ [[maybe_unused]] auto const unused = reader.bytesSince(2); });
}
