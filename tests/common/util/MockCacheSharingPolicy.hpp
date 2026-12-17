#pragma once

#include "data/cache/CacheSharingPolicyInterface.hpp"

#include <gmock/gmock.h>

#include <string_view>

struct MockCacheSharingPolicyBase : data::cache::CacheSharingPolicyInterface {
    MOCK_METHOD(bool, canShare, (), (const, override));
    MOCK_METHOD(bool, isTokenValid, (std::string_view token), (const, override));
};

using MockCacheSharingPolicy = testing::StrictMock<MockCacheSharingPolicyBase>;
using NiceMockCacheSharingPolicy = testing::NiceMock<MockCacheSharingPolicyBase>;
