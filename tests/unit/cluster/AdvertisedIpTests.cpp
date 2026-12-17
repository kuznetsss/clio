#include "cluster/impl/AdvertisedIp.hpp"
#include "util/NameGenerator.hpp"

#include <boost/asio/ip/address.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string>

using namespace cluster::impl;
using testing::HasSubstr;

namespace {

constexpr auto kShortTimeout = std::chrono::milliseconds{100};

}  // namespace

TEST(AdvertisedIpTests, StaticIpv4)
{
    auto const result = resolveAdvertisedIp("10.0.0.1", std::nullopt);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, boost::asio::ip::make_address("10.0.0.1"));
}

TEST(AdvertisedIpTests, StaticIpv6)
{
    auto const result = resolveAdvertisedIp("2001:db8::1", std::nullopt);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, boost::asio::ip::make_address("2001:db8::1"));
}

TEST(AdvertisedIpTests, StaticInvalid)
{
    auto const result = resolveAdvertisedIp("example.com", std::nullopt);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("cache.share.ip_address"));
    EXPECT_THAT(result.error(), HasSubstr("example.com"));
}

TEST(AdvertisedIpTests, BothSet)
{
    auto const result = resolveAdvertisedIp("10.0.0.1", "echo 10.0.0.2");
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("cache.share.ip_address"));
    EXPECT_THAT(result.error(), HasSubstr("cache.share.ip_command"));
}

TEST(AdvertisedIpTests, NeitherSet)
{
    auto const result = resolveAdvertisedIp(std::nullopt, std::nullopt);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("cache.share.ip_address"));
    EXPECT_THAT(result.error(), HasSubstr("cache.share.ip_command"));
}

struct AdvertisedIpCommandOkBundle {
    std::string testName;
    std::string command;
    std::string expectedIp;
};

struct AdvertisedIpCommandOkTest : testing::TestWithParam<AdvertisedIpCommandOkBundle> {};

INSTANTIATE_TEST_SUITE_P(
    AdvertisedIpCommandOk,
    AdvertisedIpCommandOkTest,
    testing::Values(
        AdvertisedIpCommandOkBundle{
            .testName = "Ipv4",
            .command = "printf 10.0.0.1",
            .expectedIp = "10.0.0.1"
        },
        AdvertisedIpCommandOkBundle{
            .testName = "Ipv4TrailingNewline",
            .command = "echo 10.0.0.1",
            .expectedIp = "10.0.0.1"
        },
        AdvertisedIpCommandOkBundle{
            .testName = "Ipv6SurroundingWhitespace",
            .command = R"(printf '  ::1 \r\n')",
            .expectedIp = "::1"
        },
        AdvertisedIpCommandOkBundle{
            .testName = "Ipv6Tabs",
            .command = R"(printf '\t2001:db8::1\t\n')",
            .expectedIp = "2001:db8::1"
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(AdvertisedIpCommandOkTest, ResolvesIp)
{
    auto const& param = GetParam();
    auto const result = resolveAdvertisedIp(std::nullopt, param.command);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, boost::asio::ip::make_address(param.expectedIp));
}

struct AdvertisedIpCommandErrorBundle {
    std::string testName;
    std::string command;
    std::string expectedErrorPart;
};

struct AdvertisedIpCommandErrorTest : testing::TestWithParam<AdvertisedIpCommandErrorBundle> {};

INSTANTIATE_TEST_SUITE_P(
    AdvertisedIpCommandError,
    AdvertisedIpCommandErrorTest,
    testing::Values(
        AdvertisedIpCommandErrorBundle{
            .testName = "NonZeroExit",
            .command = "echo 10.0.0.1; echo oops >&2; exit 1",
            .expectedErrorPart = "oops"
        },
        AdvertisedIpCommandErrorBundle{
            .testName = "Hostname",
            .command = "echo example.com",
            .expectedErrorPart = "'example.com'"
        },
        AdvertisedIpCommandErrorBundle{
            .testName = "EmptyOutput",
            .command = "true",
            .expectedErrorPart = "''"
        },
        AdvertisedIpCommandErrorBundle{
            .testName = "WhitespaceOnlyOutput",
            .command = R"(printf ' \n ')",
            .expectedErrorPart = "''"
        },
        AdvertisedIpCommandErrorBundle{
            .testName = "TwoLines",
            .command = R"(printf '10.0.0.1\n10.0.0.2\n')",
            .expectedErrorPart = "'10.0.0.1\n10.0.0.2'"
        },
        AdvertisedIpCommandErrorBundle{
            .testName = "Garbage",
            .command = "echo not an ip",
            .expectedErrorPart = "'not an ip'"
        },
        AdvertisedIpCommandErrorBundle{
            .testName = "IpWithPort",
            .command = "echo 10.0.0.1:8080",
            .expectedErrorPart = "'10.0.0.1:8080'"
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(AdvertisedIpCommandErrorTest, ReturnsError)
{
    auto const& param = GetParam();
    auto const result = resolveAdvertisedIp(std::nullopt, param.command);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("cache.share.ip_command"));
    EXPECT_THAT(result.error(), HasSubstr(param.expectedErrorPart));
}

TEST(AdvertisedIpTests, CommandTimeout)
{
    auto const result = resolveAdvertisedIp(std::nullopt, "sleep 10", kShortTimeout);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("cache.share.ip_command"));
    EXPECT_THAT(result.error(), HasSubstr("timed out"));
}
