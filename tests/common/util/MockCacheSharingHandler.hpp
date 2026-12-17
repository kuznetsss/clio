#pragma once

#include "data/cache/CacheSharingHandlerInterface.hpp"

#include <gmock/gmock.h>
#include <xrpl/basics/base_uint.h>

#include <expected>
#include <optional>
#include <string>
#include <string_view>

struct MockCacheSharingHandlerBase : data::cache::CacheSharingHandlerInterface {
    MOCK_METHOD(
        (std::expected<void, Error>),
        authorize,
        (std::string_view token),
        (const, override)
    );
    MOCK_METHOD(
        (std::expected<std::string, Error>),
        makeChunk,
        (std::optional<xrpl::uint256> const& after),
        (const, override)
    );
};

using MockCacheSharingHandler = testing::StrictMock<MockCacheSharingHandlerBase>;
using NiceMockCacheSharingHandler = testing::NiceMock<MockCacheSharingHandlerBase>;
