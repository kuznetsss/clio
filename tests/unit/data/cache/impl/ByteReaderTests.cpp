#include "data/cache/impl/ByteReader.hpp"
#include "data/cache/impl/ByteWriter.hpp"
#include "util/MockAssert.hpp"

#include <gtest/gtest.h>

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

    auto const first = reader.read(2);
    ASSERT_TRUE(first.has_value()) << first.error();
    EXPECT_EQ(asString(*first), "ab");
    EXPECT_EQ(reader.position(), 2);
    EXPECT_EQ(reader.remaining(), 4);

    auto const second = reader.read(4);
    ASSERT_TRUE(second.has_value()) << second.error();
    EXPECT_EQ(asString(*second), "cdef");
    EXPECT_EQ(reader.position(), 6);
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadReturnsViewIntoSource)
{
    std::array<std::byte, 8> const source{};
    ByteReader reader{std::span<std::byte const>{source}};

    ASSERT_TRUE(reader.read(3).has_value());
    auto const bytes = reader.read(4);
    ASSERT_TRUE(bytes.has_value()) << bytes.error();
    EXPECT_EQ(bytes->data(), source.data() + 3);
    EXPECT_EQ(bytes->size(), 4);
}

TEST(ByteReaderTest, ShortReadFailsAndConsumesNothing)
{
    ByteReader reader{"abcd"sv};
    ASSERT_TRUE(reader.read(1).has_value());

    auto const result = reader.read(4);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Not enough data: requested 4 bytes at offset 1, but only 3 remain");
    EXPECT_EQ(reader.position(), 1);
    EXPECT_EQ(reader.remaining(), 3);

    auto const rest = reader.read(3);
    ASSERT_TRUE(rest.has_value()) << rest.error();
    EXPECT_EQ(asString(*rest), "bcd");
}

TEST(ByteReaderTest, ZeroSizeRead)
{
    ByteReader reader{"ab"sv};

    auto const result = reader.read(0);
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

    EXPECT_TRUE(reader.read(0).has_value());
    EXPECT_FALSE(reader.read(1).has_value());
    EXPECT_FALSE(reader.readLittleEndian<std::uint8_t>().has_value());
}

TEST(ByteReaderTest, StringViewConstructorKeepsBinaryZeros)
{
    auto const source = "a\0b"sv;
    ByteReader reader{source};
    EXPECT_EQ(reader.remaining(), 3);

    auto const bytes = reader.read(3);
    ASSERT_TRUE(bytes.has_value()) << bytes.error();
    EXPECT_EQ(reinterpret_cast<char const*>(bytes->data()), source.data());
    EXPECT_EQ(asString(*bytes), source);
}

TEST(ByteReaderTest, ReadLittleEndianGolden)
{
    ByteReader reader{"\x04\x03\x02\x01\x02\x01"sv};

    auto const u32 = reader.readLittleEndian<std::uint32_t>();
    ASSERT_TRUE(u32.has_value()) << u32.error();
    EXPECT_EQ(*u32, 0x01020304u);

    auto const u16 = reader.readLittleEndian<std::uint16_t>();
    ASSERT_TRUE(u16.has_value()) << u16.error();
    EXPECT_EQ(*u16, 0x0102);
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadLittleEndianRoundTripWithByteWriter)
{
    ByteWriter writer;
    writer.writeLittleEndian(std::uint8_t{0xAB});
    writer.writeLittleEndian(std::uint16_t{0xBEEF});
    writer.writeLittleEndian(std::uint32_t{0xDEADBEEFu});
    writer.writeLittleEndian(std::numeric_limits<std::uint64_t>::max());
    writer.writeLittleEndian(std::uint64_t{0});
    std::string const buffer = std::move(writer).take();

    ByteReader reader{buffer};
    EXPECT_EQ(reader.readLittleEndian<std::uint8_t>(), std::uint8_t{0xAB});
    EXPECT_EQ(reader.readLittleEndian<std::uint16_t>(), std::uint16_t{0xBEEF});
    EXPECT_EQ(reader.readLittleEndian<std::uint32_t>(), std::uint32_t{0xDEADBEEFu});
    EXPECT_EQ(reader.readLittleEndian<std::uint64_t>(), std::numeric_limits<std::uint64_t>::max());
    EXPECT_EQ(reader.readLittleEndian<std::uint64_t>(), std::uint64_t{0});
    EXPECT_EQ(reader.remaining(), 0);
}

TEST(ByteReaderTest, ReadLittleEndianShortReadConsumesNothing)
{
    ByteReader reader{"\x01\x02\x03"sv};

    auto const result = reader.readLittleEndian<std::uint32_t>();
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), "Not enough data: requested 4 bytes at offset 0, but only 3 remain");
    EXPECT_EQ(reader.position(), 0);
    EXPECT_EQ(reader.remaining(), 3);
}

TEST(ByteReaderTest, BytesSince)
{
    auto const source = "headerbodytail"sv;
    ByteReader reader{source};
    ASSERT_TRUE(reader.read(6).has_value());

    auto const start = reader.position();
    EXPECT_TRUE(reader.bytesSince(start).empty());

    ASSERT_TRUE(reader.read(4).has_value());
    auto const body = reader.bytesSince(start);
    EXPECT_EQ(asString(body), "body");
    EXPECT_EQ(reinterpret_cast<char const*>(body.data()), source.data() + start);

    EXPECT_EQ(asString(reader.bytesSince(0)), "headerbody");
}

struct ByteReaderAssertTest : common::util::WithMockAssert {};

TEST_F(ByteReaderAssertTest, BytesSinceStartPastPosition)
{
    ByteReader reader{"abc"sv};
    ASSERT_TRUE(reader.read(1).has_value());

    EXPECT_CLIO_ASSERT_FAIL({ [[maybe_unused]] auto const unused = reader.bytesSince(2); });
}
