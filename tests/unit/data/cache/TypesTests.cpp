#include "data/cache/Types.hpp"

#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

using namespace data::cache;

TEST(CacheEntryTest, Equality)
{
    CacheEntry const entry{.seq = 1, .blob = {1, 2, 3}};

    EXPECT_EQ(entry, (CacheEntry{.seq = 1, .blob = {1, 2, 3}}));
    EXPECT_NE(entry, (CacheEntry{.seq = 2, .blob = {1, 2, 3}}));
    EXPECT_NE(entry, (CacheEntry{.seq = 1, .blob = {1, 2}}));
    EXPECT_EQ(CacheEntry{}, (CacheEntry{.seq = 0, .blob = {}}));
}

TEST(KeyValueTest, Equality)
{
    xrpl::uint256 const key1{1};
    xrpl::uint256 const key2{2};
    KeyValue const kv{.key = key1, .entry = {.seq = 1, .blob = {1}}};

    EXPECT_EQ(kv, (KeyValue{.key = key1, .entry = {.seq = 1, .blob = {1}}}));
    EXPECT_NE(kv, (KeyValue{.key = key2, .entry = {.seq = 1, .blob = {1}}}));
    EXPECT_NE(kv, (KeyValue{.key = key1, .entry = {.seq = 2, .blob = {1}}}));
    EXPECT_NE(kv, (KeyValue{.key = key1, .entry = {.seq = 1, .blob = {2}}}));
}
