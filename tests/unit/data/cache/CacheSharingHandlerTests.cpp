#include "data/cache/CacheSharingHandler.hpp"
#include "data/cache/CacheSharingSlot.hpp"
#include "data/cache/LedgerCacheInterface.hpp"
#include "data/cache/Types.hpp"
#include "data/cache/impl/NetworkMessage.hpp"
#include "util/MockAssert.hpp"
#include "util/MockCacheSharingPolicy.hpp"
#include "util/MockLedgerCache.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace data::cache;
using namespace data::cache::impl;
using testing::Return;

namespace {

constexpr std::uint32_t kLatestSeq = 12345;
constexpr std::string_view kToken = "some token";
constexpr std::size_t kMaxConcurrentRequests = 3;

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
    CacheSharingHandler handler{policy, cache, kMaxConcurrentRequests};

    [[nodiscard]] std::vector<CacheSharingSlot>
    acquireAll() const
    {
        std::vector<CacheSharingSlot> slots;
        for (std::size_t i = 0; i < kMaxConcurrentRequests; ++i) {
            auto slot = handler.tryAcquireSlot();
            [&] { ASSERT_TRUE(slot.has_value()) << i; }();
            if (slot.has_value())
                slots.push_back(*std::move(slot));
        }
        return slots;
    }

    void
    expectBusy() const
    {
        auto const slot = handler.tryAcquireSlot();
        ASSERT_FALSE(slot.has_value());
        EXPECT_EQ(slot.error(), CacheSharingHandler::Error::Busy);
    }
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

    auto const slot = handler.tryAcquireSlot();
    ASSERT_TRUE(slot.has_value());
    auto const result = handler.makeChunk(*slot, std::nullopt);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), CacheSharingHandler::Error::Unavailable);
}

TEST_F(CacheSharingHandlerTest, MakeChunkCacheCantBeServed)
{
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional<xrpl::uint256>{})).WillOnce(Return(std::nullopt));

    auto const slot = handler.tryAcquireSlot();
    ASSERT_TRUE(slot.has_value());
    auto const result = handler.makeChunk(*slot, std::nullopt);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), CacheSharingHandler::Error::Unavailable);
}

TEST_F(CacheSharingHandlerTest, MakeChunkPassesKeyToCache)
{
    auto const after = xrpl::uint256{42};
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional{after}))
        .WillOnce(Return(CacheChunk{.latestSeq = kLatestSeq, .entries = {}}));

    auto const slot = handler.tryAcquireSlot();
    ASSERT_TRUE(slot.has_value());
    EXPECT_TRUE(handler.makeChunk(*slot, after).has_value());
}

TEST_F(CacheSharingHandlerTest, MakeChunkEmpty)
{
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(true));
    EXPECT_CALL(cache, getChunk(std::optional<xrpl::uint256>{}))
        .WillOnce(Return(CacheChunk{.latestSeq = kLatestSeq, .entries = {}}));

    auto const slot = handler.tryAcquireSlot();
    ASSERT_TRUE(slot.has_value());
    auto const result = handler.makeChunk(*slot, std::nullopt);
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

    auto const slot = handler.tryAcquireSlot();
    ASSERT_TRUE(slot.has_value());
    auto const result = handler.makeChunk(*slot, std::nullopt);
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

    auto const slot = handler.tryAcquireSlot();
    ASSERT_TRUE(slot.has_value());
    auto const result = handler.makeChunk(*slot, after);
    ASSERT_TRUE(result.has_value());

    auto const message = NetworkMessage::deserialize(*result);
    ASSERT_TRUE(message.has_value()) << message.error();
    EXPECT_EQ(message->currentSeq, kLatestSeq);
    EXPECT_EQ(message->entries, entries);
    EXPECT_EQ(message->continuation, Continuation::More);
}

TEST_F(CacheSharingHandlerTest, AcquireSlotsUpToLimit)
{
    auto const slots = acquireAll();
    EXPECT_EQ(slots.size(), kMaxConcurrentRequests);

    expectBusy();
    // A failed attempt doesn't take a slot
    expectBusy();
}

TEST_F(CacheSharingHandlerTest, DestroyingSlotFreesIt)
{
    auto slots = acquireAll();
    expectBusy();

    slots.pop_back();
    {
        auto const slot = handler.tryAcquireSlot();
        EXPECT_TRUE(slot.has_value());
        expectBusy();
    }

    slots.clear();
    EXPECT_EQ(acquireAll().size(), kMaxConcurrentRequests);
}

TEST_F(CacheSharingHandlerTest, MakeChunkDoesNotFreeSlot)
{
    EXPECT_CALL(*policy, canShare()).WillOnce(Return(false));
    auto const slots = acquireAll();

    EXPECT_FALSE(handler.makeChunk(slots.front(), std::nullopt).has_value());
    expectBusy();
}

TEST(CacheSharingHandlerSlotsTest, LimitOfOne)
{
    auto const policy = std::make_shared<MockCacheSharingPolicy>();
    testing::StrictMock<MockLedgerCache> const cache;
    CacheSharingHandler const handler{policy, cache, 1};

    {
        auto const slot = handler.tryAcquireSlot();
        ASSERT_TRUE(slot.has_value());
        auto const other = handler.tryAcquireSlot();
        ASSERT_FALSE(other.has_value());
        EXPECT_EQ(other.error(), CacheSharingHandler::Error::Busy);
    }

    EXPECT_TRUE(handler.tryAcquireSlot().has_value());
}

TEST(CacheSharingHandlerSlotsTest, SlotCanOutliveHandler)
{
    auto const policy = std::make_shared<MockCacheSharingPolicy>();
    testing::StrictMock<MockLedgerCache> const cache;
    auto handler = std::make_unique<CacheSharingHandler const>(policy, cache, 1);

    auto const slot = handler->tryAcquireSlot();
    ASSERT_TRUE(slot.has_value());
    handler.reset();
    // Destroying the slot must not touch the destroyed handler (checked by sanitizers)
}

struct CacheSharingSlotTest : testing::Test {
    std::shared_ptr<std::atomic<std::size_t>> counter =
        std::make_shared<std::atomic<std::size_t>>(0);
};

TEST_F(CacheSharingSlotTest, TryAcquireUpToLimit)
{
    static constexpr std::size_t kLimit = 3;

    std::vector<CacheSharingSlot> slots;
    for (std::size_t i = 0; i < kLimit; ++i) {
        auto slot = CacheSharingSlot::tryAcquire(counter, kLimit);
        ASSERT_TRUE(slot.has_value()) << i;
        slots.push_back(*std::move(slot));
        EXPECT_EQ(*counter, i + 1);
    }

    EXPECT_FALSE(CacheSharingSlot::tryAcquire(counter, kLimit).has_value());
    // A failed attempt doesn't take a slot
    EXPECT_EQ(*counter, kLimit);
}

TEST_F(CacheSharingSlotTest, LimitOfOne)
{
    {
        auto const slot = CacheSharingSlot::tryAcquire(counter, 1);
        ASSERT_TRUE(slot.has_value());
        EXPECT_FALSE(CacheSharingSlot::tryAcquire(counter, 1).has_value());
        EXPECT_EQ(*counter, 1);
    }
    EXPECT_EQ(*counter, 0);
    EXPECT_TRUE(CacheSharingSlot::tryAcquire(counter, 1).has_value());
}

TEST_F(CacheSharingSlotTest, CounterAboveLimitIsNotTouched)
{
    *counter = 5;
    EXPECT_FALSE(CacheSharingSlot::tryAcquire(counter, 3).has_value());
    EXPECT_EQ(*counter, 5);
}

TEST_F(CacheSharingSlotTest, DestroyingSlotFreesIt)
{
    {
        auto const slot = CacheSharingSlot::tryAcquire(counter, 2);
        ASSERT_TRUE(slot.has_value());
        EXPECT_EQ(*counter, 1);
    }
    EXPECT_EQ(*counter, 0);
}

TEST_F(CacheSharingSlotTest, MovedFromSlotFreesNothing)
{
    {
        auto slot = CacheSharingSlot::tryAcquire(counter, 2);
        ASSERT_TRUE(slot.has_value());
        {
            auto const moved = *std::move(slot);
            EXPECT_EQ(*counter, 1);
        }
        EXPECT_EQ(*counter, 0);
    }
    // Destroying the moved-from slot frees nothing
    EXPECT_EQ(*counter, 0);
}

TEST_F(CacheSharingSlotTest, MoveAssignmentFreesTargetSlot)
{
    {
        auto slot = CacheSharingSlot::tryAcquire(counter, 2);
        auto other = CacheSharingSlot::tryAcquire(counter, 2);
        ASSERT_TRUE(slot.has_value());
        ASSERT_TRUE(other.has_value());
        EXPECT_EQ(*counter, 2);

        *other = *std::move(slot);
        EXPECT_EQ(*counter, 1);
    }
    EXPECT_EQ(*counter, 0);
}

TEST_F(CacheSharingSlotTest, SlotCanOutliveCounterOwner)
{
    auto slot = CacheSharingSlot::tryAcquire(counter, 1);
    ASSERT_TRUE(slot.has_value());
    std::weak_ptr<std::atomic<std::size_t>> const weakCounter = counter;
    counter.reset();

    ASSERT_FALSE(weakCounter.expired());
    slot.reset();
    EXPECT_TRUE(weakCounter.expired());
}

TEST_F(CacheSharingSlotTest, ConcurrentTryAcquireNeverExceedsLimit)
{
    static constexpr std::size_t kLimit = 2;
    static constexpr std::size_t kThreads = 8;
    static constexpr std::size_t kAttemptsPerThread = 2000;

    std::atomic<std::size_t> acquired = 0;
    std::atomic<bool> exceeded = false;

    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (std::size_t t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            for (std::size_t i = 0; i < kAttemptsPerThread; ++i) {
                auto const slot = CacheSharingSlot::tryAcquire(counter, kLimit);
                if (not slot.has_value())
                    continue;

                ++acquired;
                if (*counter > kLimit)
                    exceeded = true;
                std::this_thread::yield();
            }
        });
    }
    for (auto& thread : threads)
        thread.join();

    EXPECT_GT(acquired.load(), 0u);
    EXPECT_FALSE(exceeded.load());
    // Every slot was freed
    EXPECT_EQ(*counter, 0);
}

struct CacheSharingHandlerAssertTest : common::util::WithMockAssert {
    std::shared_ptr<MockCacheSharingPolicy> policy = std::make_shared<MockCacheSharingPolicy>();
    testing::StrictMock<MockLedgerCache> cache;
};

TEST_F(CacheSharingHandlerAssertTest, NullPolicy)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingHandler(nullptr, cache, kMaxConcurrentRequests));
}

TEST_F(CacheSharingHandlerAssertTest, ZeroMaxConcurrentRequests)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingHandler(policy, cache, 0));
}

struct CacheSharingSlotAssertTest : common::util::WithMockAssert {};

TEST_F(CacheSharingSlotAssertTest, NullCounter)
{
    EXPECT_CLIO_ASSERT_FAIL(std::ignore = CacheSharingSlot::tryAcquire(nullptr, 1));
}
