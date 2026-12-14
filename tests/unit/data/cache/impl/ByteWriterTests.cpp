#include "data/cache/impl/ByteWriter.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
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

TEST(ByteWriterTest, WriteLittleEndian)
{
    ByteWriter writer;
    writer.writeLittleEndian(std::uint8_t{0xAB});
    writer.writeLittleEndian(std::uint16_t{0x0102});
    writer.writeLittleEndian(std::uint32_t{0x01020304u});
    writer.writeLittleEndian(std::uint64_t{0x0102030405060708ull});

    EXPECT_EQ(writer.size(), 1 + 2 + 4 + 8);
    EXPECT_EQ(
        writer.view(),
        "\xAB"
        "\x02\x01"
        "\x04\x03\x02\x01"
        "\x08\x07\x06\x05\x04\x03\x02\x01"sv
    );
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
