#pragma once

#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "data/cache/CacheSharingSlot.hpp"

#include <gmock/gmock.h>
#include <xrpl/basics/base_uint.h>

#include <atomic>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

struct MockCacheSharingHandlerBase : data::cache::CacheSharingHandlerInterface {
    MOCK_METHOD(
        (std::expected<void, Error>),
        authorize,
        (std::string_view token),
        (const, override)
    );
    MOCK_METHOD(
        (std::expected<data::cache::CacheSharingSlot, Error>),
        tryAcquireSlot,
        (),
        (const, override)
    );
    MOCK_METHOD(
        (std::expected<std::string, Error>),
        makeChunk,
        (data::cache::CacheSharingSlot const& slot, std::optional<xrpl::uint256> const& after),
        (const, override)
    );

    /**
     * @brief Take a slot over a counter owned by the test, to be returned by a mocked
     * tryAcquireSlot.
     *
     * The test sees whether the slot is held by reading the counter.
     *
     * @param counter The number of taken slots
     * @param limit The number of slots
     * @return The slot; Error::Busy if all slots are taken
     */
    [[nodiscard]] static std::expected<data::cache::CacheSharingSlot, Error>
    acquireTestSlot(std::shared_ptr<std::atomic<std::size_t>> counter, std::size_t limit = 1)
    {
        auto slot = data::cache::CacheSharingSlot::tryAcquire(std::move(counter), limit);
        if (not slot.has_value())
            return std::unexpected{Error::Busy};
        return *std::move(slot);
    }
};

using MockCacheSharingHandler = testing::StrictMock<MockCacheSharingHandlerBase>;
using NiceMockCacheSharingHandler = testing::NiceMock<MockCacheSharingHandlerBase>;
