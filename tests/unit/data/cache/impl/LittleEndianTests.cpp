#include "data/cache/impl/LittleEndian.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

using namespace data::cache::impl;

static_assert(EncodableInteger<std::uint8_t>);
static_assert(EncodableInteger<std::uint16_t>);
static_assert(EncodableInteger<std::uint32_t>);
static_assert(EncodableInteger<std::uint64_t>);
static_assert(not EncodableInteger<bool>);
static_assert(not EncodableInteger<std::int32_t>);

TEST(LittleEndianTest, EncodeUint8)
{
    EXPECT_EQ(toLittleEndian(std::uint8_t{0xAB}), (std::array{std::byte{0xAB}}));
}

TEST(LittleEndianTest, EncodeUint16)
{
    EXPECT_EQ(
        toLittleEndian(std::uint16_t{0x0102}), (std::array{std::byte{0x02}, std::byte{0x01}})
    );
}

TEST(LittleEndianTest, EncodeUint32)
{
    EXPECT_EQ(
        toLittleEndian(std::uint32_t{0x01020304u}),
        (std::array{std::byte{0x04}, std::byte{0x03}, std::byte{0x02}, std::byte{0x01}})
    );
}

TEST(LittleEndianTest, EncodeUint64)
{
    EXPECT_EQ(
        toLittleEndian(std::uint64_t{0x0102030405060708ull}),
        (std::array{
            std::byte{0x08},
            std::byte{0x07},
            std::byte{0x06},
            std::byte{0x05},
            std::byte{0x04},
            std::byte{0x03},
            std::byte{0x02},
            std::byte{0x01},
        })
    );
}

TEST(LittleEndianTest, EncodeZeroAndMax)
{
    std::array<std::byte, 8> const zeros{};
    std::array<std::byte, 8> ones{};
    ones.fill(std::byte{0xFF});

    EXPECT_EQ(toLittleEndian(std::uint64_t{0}), zeros);
    EXPECT_EQ(toLittleEndian(std::numeric_limits<std::uint64_t>::max()), ones);
}

TEST(LittleEndianTest, DecodeGolden)
{
    std::array const bytes{std::byte{0x04}, std::byte{0x03}, std::byte{0x02}, std::byte{0x01}};
    EXPECT_EQ(fromLittleEndian<std::uint32_t>(bytes), 0x01020304u);

    std::array const bytes64{
        std::byte{0x08},
        std::byte{0x07},
        std::byte{0x06},
        std::byte{0x05},
        std::byte{0x04},
        std::byte{0x03},
        std::byte{0x02},
        std::byte{0x01},
    };
    EXPECT_EQ(fromLittleEndian<std::uint64_t>(bytes64), 0x0102030405060708ull);
}

template <typename T>
struct LittleEndianRoundTripTest : ::testing::Test {};

using EncodableTypes = ::testing::Types<std::uint8_t, std::uint16_t, std::uint32_t, std::uint64_t>;
TYPED_TEST_SUITE(LittleEndianRoundTripTest, EncodableTypes);

TYPED_TEST(LittleEndianRoundTripTest, RoundTrip)
{
    using T = TypeParam;
    for (T const value : {T{0}, T{1}, T{0x5A}, std::numeric_limits<T>::max()}) {
        EXPECT_EQ(fromLittleEndian<T>(toLittleEndian(value)), value);
    }
}
