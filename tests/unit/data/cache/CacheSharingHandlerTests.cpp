#include "data/cache/CacheSharingHandler.hpp"
#include "data/cache/LedgerCacheInterface.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/NetworkMessage.hpp"
#include "util/MockAssert.hpp"
#include "util/MockCacheSharingPolicy.hpp"
#include "util/MockLedgerCache.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

using namespace data::cache;
using namespace data::cache::impl;
using testing::Return;

namespace {

constexpr std::uint32_t kLatestSeq = 12345;
constexpr std::string_view kToken = "some token";

[[nodiscard]] std::vector<KeyValue>
makeEntries(std::size_t count)
{
    std::vector<KeyValue> entries;
    entries.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        entries.push_back(
            KeyValue{
                .key = xrpl::uint256{i + 1},
                .entry = CacheEntry{
                    .seq = static_cast<std::uint32_t>(kLatestSeq - (i % 10)),
                    .blob = {static_cast<unsigned char>(i), 0xAB},
                },
            }
        );
    }
    return entries;
}

}  // namespace

struct CacheSharingHandlerTest : testing::Test {
    std::shared_ptr<MockCacheSharingPolicy> policy = std::make_shared<MockCacheSharingPolicy>();
    testing::StrictMock<MockLedgerCache> cache;
    CacheSharingHandler handler{policy, cache};
};

TEST_F(CacheSharingHandlerTest, AuthorizeValidToken)
{
    EXPECT_CALL(*policy, isTokenValid(kToken)).WillOnce(Return(true));

    EXPECT_TRUE(handler.authorize(kToken).has_value());
}

TEST_F(CacheSharingHandlerTest, AuthorizeInvalidToken)
{
    EXPECT_CALL(*policy, isTokenValid(kToken)).WillOnce(Return(false));

    auto const result = handler.authorize(kToken);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), CacheSharingHandler::Error::BadToken);
}

TEST_F(CacheSharingHandlerTest, AuthorizeEmptyTokenIsPassedThrough)
{
    EXPECT_CALL(*policy, isTokenValid(std::string_view{})).WillOnce(Return(false));

    auto const result = handler.authorize("");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), CacheSharingHandler::Error::BadToken);
}

TEST_F(CacheSharingHandlerTest, MakeChunkCantShareDoesNotTouchCache)
{
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(false));

    auto const result = handler.makeChunk(std::nullopt);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), CacheSharingHandler::Error::Unavailable);
}

TEST_F(CacheSharingHandlerTest, MakeChunkCacheCantBeServed)
{
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional<xrpl::uint256>{})).WillOnce(Return(std::nullopt));

    auto const result = handler.makeChunk(std::nullopt);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), CacheSharingHandler::Error::Unavailable);
}

TEST_F(CacheSharingHandlerTest, MakeChunkPassesKeyToCache)
{
    auto const after = xrpl::uint256{42};
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional{after}))
        .WillOnce(Return(CacheChunk{.latestSeq = kLatestSeq, .entries = {}}));

    EXPECT_TRUE(handler.makeChunk(after).has_value());
}

TEST_F(CacheSharingHandlerTest, MakeChunkEmpty)
{
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional<xrpl::uint256>{}))
        .WillOnce(Return(CacheChunk{.latestSeq = kLatestSeq, .entries = {}}));

    auto const result = handler.makeChunk(std::nullopt);
    ASSERT_TRUE(result.has_value());

    auto const message = NetworkMessage::deserialize(*result);
    ASSERT_TRUE(message.has_value()) << message.error();
    EXPECT_EQ(message->currentSeq, kLatestSeq);
    EXPECT_TRUE(message->entries.empty());
    EXPECT_EQ(message->continuation, Continuation::Last);
}

TEST_F(CacheSharingHandlerTest, MakeChunkPartial)
{
    auto const entries = makeEntries(3);
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional<xrpl::uint256>{}))
        .WillOnce(Return(CacheChunk{.latestSeq = kLatestSeq, .entries = entries}));

    auto const result = handler.makeChunk(std::nullopt);
    ASSERT_TRUE(result.has_value());

    auto const message = NetworkMessage::deserialize(*result);
    ASSERT_TRUE(message.has_value()) << message.error();
    EXPECT_EQ(message->currentSeq, kLatestSeq);
    EXPECT_EQ(message->entries, entries);
    EXPECT_EQ(message->continuation, Continuation::Last);
}

TEST_F(CacheSharingHandlerTest, MakeChunkFull)
{
    auto const entries = makeEntries(LedgerCacheInterface::kChunkSize);
    auto const after = xrpl::uint256{0};
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional{after}))
        .WillOnce(Return(CacheChunk{.latestSeq = kLatestSeq, .entries = entries}));

    auto const result = handler.makeChunk(after);
    ASSERT_TRUE(result.has_value());

    auto const message = NetworkMessage::deserialize(*result);
    ASSERT_TRUE(message.has_value()) << message.error();
    EXPECT_EQ(message->currentSeq, kLatestSeq);
    EXPECT_EQ(message->entries, entries);
    EXPECT_EQ(message->continuation, Continuation::More);
}

struct CacheSharingHandlerAssertTest : common::util::WithMockAssert {
    testing::StrictMock<MockLedgerCache> cache;
};

TEST_F(CacheSharingHandlerAssertTest, NullPolicy)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingHandler(nullptr, cache));
}
