#include "util/config/ConfigConstraints.hpp"
#include "util/config/Types.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

using namespace util::config;

struct RpcNameConstraintTest : testing::Test {};

TEST_F(RpcNameConstraintTest, WrongType)
{
    Value const value{1};
    auto const maybeError = gRpcNameConstraint.checkConstraint(value);
    ASSERT_TRUE(maybeError.has_value());
    EXPECT_EQ(maybeError->error, "RPC command name must be a string");
}

TEST_F(RpcNameConstraintTest, WrongValue)
{
    Value const value{"non_existing_rpc"};
    auto const maybeError = gRpcNameConstraint.checkConstraint(value);
    ASSERT_TRUE(maybeError.has_value());
    EXPECT_EQ(maybeError->error, "Invalid RPC command name");
}

TEST_F(RpcNameConstraintTest, CorrectValue)
{
    Value const value{"server_info"};
    auto const maybeError = gRpcNameConstraint.checkConstraint(value);
    ASSERT_FALSE(maybeError.has_value());
}

struct IpAddressOnlyConstraintTest : testing::Test {};

TEST_F(IpAddressOnlyConstraintTest, WrongType)
{
    Value const value{1};
    auto const maybeError = gValidateIpAddressOnly.checkConstraint(value);
    ASSERT_TRUE(maybeError.has_value());
    EXPECT_EQ(maybeError->error, "IP address value must be a string");
}

TEST_F(IpAddressOnlyConstraintTest, AcceptsIpAddresses)
{
    for (auto const* ip : {"127.0.0.1", "10.0.0.1", "0.0.0.0", "::1", "2001:db8::1", "::"}) {
        EXPECT_FALSE(gValidateIpAddressOnly.checkConstraint(Value{ip}).has_value()) << ip;
    }
}

TEST_F(IpAddressOnlyConstraintTest, RejectsHostnamesAndGarbage)
{
    for (auto const* value : {
             "",
             "localhost",
             "example.com",
             "10.0.0.256",
             "10.0.0",
             "10.0.0.1:8080",
             " 10.0.0.1",
             "http://127.0.0.1",
             "2001:db8::1::2",
         }) {
        auto const maybeError = gValidateIpAddressOnly.checkConstraint(Value{value});
        ASSERT_TRUE(maybeError.has_value()) << value;
        EXPECT_EQ(maybeError->error, "Value is not a valid IPv4 or IPv6 address");
    }
}

struct CacheShareModeConstraintTest : testing::Test {};

TEST_F(CacheShareModeConstraintTest, AcceptsValidModes)
{
    for (auto const* mode : {"never", "always", "when_not_writing"}) {
        EXPECT_FALSE(gValidateCacheShareMode.checkConstraint(Value{mode}).has_value()) << mode;
    }
}

TEST_F(CacheShareModeConstraintTest, RejectsOtherValues)
{
    for (auto const* mode : {"", "Never", "sometimes", "when_writing"}) {
        auto const maybeError = gValidateCacheShareMode.checkConstraint(Value{mode});
        ASSERT_TRUE(maybeError.has_value()) << mode;
        EXPECT_THAT(maybeError->error, testing::HasSubstr("cache.share.mode"));
    }
}
