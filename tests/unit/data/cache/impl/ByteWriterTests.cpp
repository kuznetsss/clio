#include "data/Types.hpp"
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

[[nodiscard]] std::span<std::byte const>
asBytes(std::string_view s)
{
    return std::as_bytes(std::span{s});
}

}  // namespace

TEST(ByteWriterTest, DefaultIsEmpty)
{
    ByteWriter const writer;
    EXPECT_EQ(writer.size(), 0);
    EXPECT_TRUE(writer.view().empty());
}

TEST(ByteWriterTest, WritesAppendInOrder)
{
    ByteWriter writer;
    writer.write(asBytes("abc"));
    writer.write(asBytes(""));
    writer.write(asBytes("de"));

    EXPECT_EQ(writer.size(), 5);
    EXPECT_EQ(writer.view(), "abcde");
}

TEST(ByteWriterTest, WritesBinaryZeros)
{
    ByteWriter writer;
    writer.write(asBytes("a\0b"sv));

    EXPECT_EQ(writer.size(), 3);
    EXPECT_EQ(writer.view(), "a\0b"sv);
}

TEST(ByteWriterTest, WriteByteArrayWritesRawBytes)
{
    std::array<std::byte, 3> const bytes{std::byte{0x01}, std::byte{0x00}, std::byte{0xFF}};

    ByteWriter writer;
    writer.write(bytes);

    EXPECT_EQ(writer.view(), "\x01\x00\xFF"sv);
}

TEST(ByteWriterTest, WriteNarrowIntegersAsFourBytes)
{
    ByteWriter writer;
    writer.write(std::uint8_t{0xAB});
    writer.write(std::uint16_t{0x0102});
    writer.write(std::uint32_t{0x01020304u});

    EXPECT_EQ(writer.size(), 3 * 4);
    EXPECT_EQ(
        writer.view(),
        "\xAB\x00\x00\x00"
        "\x02\x01\x00\x00"
        "\x04\x03\x02\x01"sv
    );
}

TEST(ByteWriterTest, WriteWideIntegersWithinRangeAsFourBytes)
{
    ByteWriter writer;
    writer.write(std::uint64_t{0x01020304u});
    writer.write(std::size_t{0x0A0B0C0Du});
    writer.write(std::uint64_t{0});

    EXPECT_EQ(writer.size(), 3 * 4);
    EXPECT_EQ(
        writer.view(),
        "\x04\x03\x02\x01"
        "\x0D\x0C\x0B\x0A"
        "\x00\x00\x00\x00"sv
    );
}

TEST(ByteWriterTest, WriteU64MaxFittingValue)
{
    ByteWriter writer;
    writer.write(std::uint64_t{std::numeric_limits<std::uint32_t>::max()});

    EXPECT_EQ(writer.view(), "\xFF\xFF\xFF\xFF"sv);
}

TEST(ByteWriterTest, WriteUint256)
{
    auto const value =
        xrpl::uint256{"000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F"};

    ByteWriter writer;
    writer.write(value);

    EXPECT_EQ(writer.size(), xrpl::uint256::kBytes);
    EXPECT_EQ(
        writer.view(),
        std::string_view(reinterpret_cast<char const*>(value.data()), xrpl::uint256::kBytes)
    );
    EXPECT_EQ(
        writer.view(),
        "\x00\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A\x0B\x0C\x0D\x0E\x0F"
        "\x10\x11\x12\x13\x14\x15\x16\x17\x18\x19\x1A\x1B\x1C\x1D\x1E\x1F"sv
    );
}

TEST(ByteWriterTest, WriteBlobWritesRawBytes)
{
    ByteWriter writer;
    writer.write(data::Blob{0xAA, 0x00, 0xCC});

    EXPECT_EQ(writer.size(), 3);
    EXPECT_EQ(writer.view(), "\xAA\x00\xCC"sv);
}

TEST(ByteWriterTest, WriteEmptyBlobWritesNothing)
{
    ByteWriter writer;
    writer.write(data::Blob{});

    EXPECT_EQ(writer.size(), 0);
}

struct ByteWriterAssertTest : common::util::WithMockAssert {};

TEST_F(ByteWriterAssertTest, WriteValueNotFittingInU32)
{
    ByteWriter writer;
    EXPECT_CLIO_ASSERT_FAIL_WITH_MESSAGE(
        writer.write(std::uint64_t{std::numeric_limits<std::uint32_t>::max()} + 1),
        "Value 4294967296 doesn't fit in u32"
    );
    EXPECT_EQ(writer.size(), 0);
}

TEST(ByteWriterTest, Take)
{
    ByteWriter writer;
    writer.write(asBytes("hello"));

    std::string const result = std::move(writer).take();
    EXPECT_EQ(result, "hello");
}

TEST(ByteWriterTest, ReserveConstructor)
{
    ByteWriter writer{1024};
    EXPECT_EQ(writer.size(), 0);

    writer.write(asBytes("xyz"));
    EXPECT_EQ(writer.view(), "xyz");

    std::string const result = std::move(writer).take();
    EXPECT_EQ(result, "xyz");
    EXPECT_GE(result.capacity(), 1024);
}
