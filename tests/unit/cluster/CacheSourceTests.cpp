#include "cluster/CacheSource.hpp"
#include "cluster/ClioNode.hpp"
#include "util/NameGenerator.hpp"
#include "util/TimeUtils.hpp"

#include <boost/asio/ip/address.hpp>
#include <boost/json/array.hpp>
#include <boost/json/object.hpp>
#include <boost/json/parse.hpp>
#include <boost/json/serialize.hpp>
#include <boost/json/string_view.hpp>
#include <boost/json/value.hpp>
#include <boost/json/value_from.hpp>
#include <boost/json/value_to.hpp>
#include <boost/uuid/uuid.hpp>
#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>

using namespace cluster;

namespace {

boost::json::object
validCacheSourceJson()
{
    return {
        {"ip_address", "10.0.0.1"},
        {"port", 51233},
        {"ssl_required", true},
        {"token", "secret"},
    };
}

boost::json::value
withField(boost::json::string_view key, boost::json::value value)
{
    auto obj = validCacheSourceJson();
    obj[key] = std::move(value);
    return obj;
}

boost::json::value
withoutField(boost::json::string_view key)
{
    auto obj = validCacheSourceJson();
    obj.erase(key);
    return obj;
}

}  // namespace

struct CacheSourceRoundTripBundle {
    std::string testName;
    CacheSource source;
};

struct CacheSourceRoundTripTest : testing::TestWithParam<CacheSourceRoundTripBundle> {};

INSTANTIATE_TEST_SUITE_P(
    CacheSourceRoundTrip,
    CacheSourceRoundTripTest,
    testing::Values(
        CacheSourceRoundTripBundle{
            .testName = "Ipv4",
            .source =
                CacheSource{
                    .ipAddress = boost::asio::ip::make_address("10.0.0.1"),
                    .port = 51233,
                    .sslRequired = false,
                    .token = "token-v4",
                },
        },
        CacheSourceRoundTripBundle{
            .testName = "Ipv6",
            .source =
                CacheSource{
                    .ipAddress = boost::asio::ip::make_address("2001:db8::1"),
                    .port = 65535,
                    .sslRequired = true,
                    .token = "token-v6",
                },
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(CacheSourceRoundTripTest, SerializeAndParse)
{
    auto const& source = GetParam().source;
    auto const json = boost::json::value_from(source);

    ASSERT_TRUE(json.is_object()) << json;
    auto const& obj = json.as_object();
    EXPECT_EQ(obj.size(), 4);
    EXPECT_EQ(obj.at("ip_address").as_string(), source.ipAddress.to_string());
    EXPECT_EQ(obj.at("port").as_int64(), source.port);
    EXPECT_EQ(obj.at("ssl_required").as_bool(), source.sslRequired);
    EXPECT_EQ(obj.at("token").as_string(), source.token);

    auto const parsed = boost::json::value_to<CacheSource>(boost::json::parse(serialize(json)));
    EXPECT_EQ(parsed, source);
}

TEST(CacheSourceTest, ParsePortAsUnsigned)
{
    auto const parsed = boost::json::value_to<CacheSource>(withField("port", 8080u));
    EXPECT_EQ(parsed.port, 8080);
}

struct MalformedCacheSourceBundle {
    std::string testName;
    boost::json::value json;
};

struct MalformedCacheSourceTest : testing::TestWithParam<MalformedCacheSourceBundle> {
    std::string const updateTimeStr = "2015-05-15T12:00:00Z";
};

INSTANTIATE_TEST_SUITE_P(
    MalformedCacheSource,
    MalformedCacheSourceTest,
    testing::Values(
        MalformedCacheSourceBundle{.testName = "NotObject", .json = "10.0.0.1"},
        MalformedCacheSourceBundle{.testName = "Null", .json = nullptr},
        MalformedCacheSourceBundle{.testName = "Array", .json = boost::json::array{1, 2}},
        MalformedCacheSourceBundle{.testName = "EmptyObject", .json = boost::json::object{}},
        MalformedCacheSourceBundle{
            .testName = "MissingIpAddress",
            .json = withoutField("ip_address")
        },
        MalformedCacheSourceBundle{.testName = "MissingPort", .json = withoutField("port")},
        MalformedCacheSourceBundle{
            .testName = "MissingSslRequired",
            .json = withoutField("ssl_required")
        },
        MalformedCacheSourceBundle{.testName = "MissingToken", .json = withoutField("token")},
        MalformedCacheSourceBundle{
            .testName = "IpAddressWrongType",
            .json = withField("ip_address", 167772161)
        },
        MalformedCacheSourceBundle{
            .testName = "IpAddressHostname",
            .json = withField("ip_address", "example.com")
        },
        MalformedCacheSourceBundle{
            .testName = "IpAddressEmpty",
            .json = withField("ip_address", "")
        },
        MalformedCacheSourceBundle{
            .testName = "IpAddressGarbage",
            .json = withField("ip_address", "10.0.0.256")
        },
        MalformedCacheSourceBundle{.testName = "PortString", .json = withField("port", "51233")},
        MalformedCacheSourceBundle{.testName = "PortDouble", .json = withField("port", 51233.0)},
        MalformedCacheSourceBundle{.testName = "PortBool", .json = withField("port", true)},
        MalformedCacheSourceBundle{.testName = "PortZero", .json = withField("port", 0)},
        MalformedCacheSourceBundle{.testName = "PortTooBig", .json = withField("port", 70000)},
        MalformedCacheSourceBundle{.testName = "PortNegative", .json = withField("port", -1)},
        MalformedCacheSourceBundle{
            .testName = "PortHugeUnsigned",
            .json = withField("port", std::numeric_limits<std::uint64_t>::max())
        },
        MalformedCacheSourceBundle{
            .testName = "SslRequiredWrongType",
            .json = withField("ssl_required", 1)
        },
        MalformedCacheSourceBundle{.testName = "TokenWrongType", .json = withField("token", 42)},
        MalformedCacheSourceBundle{.testName = "TokenEmpty", .json = withField("token", "")}
    ),
    tests::util::kNameGenerator
);

TEST_P(MalformedCacheSourceTest, CacheSourceParsingFails)
{
    EXPECT_ANY_THROW(boost::json::value_to<CacheSource>(GetParam().json));
    EXPECT_FALSE(boost::json::try_value_to<CacheSource>(GetParam().json).has_value());
}

TEST_P(MalformedCacheSourceTest, ClioNodeParsesWithoutCacheSource)
{
    boost::json::value const jsonValue = {
        {"update_time", updateTimeStr},
        {"db_role", 1},
        {"etl_started", true},
        {"cache_is_full", true},
        {"cache_is_currently_loading", true},
        {"cache_source", GetParam().json},
    };

    auto const node = boost::json::try_value_to<ClioNode>(jsonValue);
    ASSERT_TRUE(node.has_value()) << node.error().message();
    EXPECT_FALSE(node->cacheSource.has_value());
    EXPECT_EQ(
        node->updateTime,
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        *util::systemTpFromUtcStr(updateTimeStr, ClioNode::kTimeFormat)
    );
    EXPECT_EQ(node->dbRole, ClioNode::DbRole::NotWriter);
    EXPECT_TRUE(node->etlStarted);
    EXPECT_TRUE(node->cacheIsFull);
    EXPECT_TRUE(node->cacheIsCurrentlyLoading);
}

struct ClioNodeCacheSourceTest : testing::Test {
    std::string const updateTimeStr = "2015-05-15T12:00:00Z";
    std::chrono::system_clock::time_point const updateTime =
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
        *util::systemTpFromUtcStr(updateTimeStr, ClioNode::kTimeFormat);

    CacheSource const cacheSource{
        .ipAddress = boost::asio::ip::make_address("::1"),
        .port = 51233,
        .sslRequired = true,
        .token = "secret",
    };

    [[nodiscard]] ClioNode
    makeNode(std::optional<CacheSource> source) const
    {
        return ClioNode{
            .uuid = std::make_shared<boost::uuids::uuid>(),
            .updateTime = updateTime,
            .dbRole = ClioNode::DbRole::Writer,
            .etlStarted = true,
            .cacheIsFull = true,
            .cacheIsCurrentlyLoading = false,
            .cacheSource = std::move(source),
        };
    }

    static ClioNode
    roundTrip(ClioNode const& node)
    {
        return boost::json::value_to<ClioNode>(
            boost::json::parse(serialize(boost::json::value_from(node)))
        );
    }
};

TEST_F(ClioNodeCacheSourceTest, SerializeWithCacheSource)
{
    auto const node = makeNode(cacheSource);
    auto const json = boost::json::value_from(node);

    ASSERT_TRUE(json.as_object().contains("cache_source")) << json;
    EXPECT_EQ(json.as_object().at("cache_source"), boost::json::value_from(cacheSource));
}

TEST_F(ClioNodeCacheSourceTest, SerializeWithoutCacheSource)
{
    auto const json = boost::json::value_from(makeNode(std::nullopt));
    EXPECT_FALSE(json.as_object().contains("cache_source")) << json;
}

TEST_F(ClioNodeCacheSourceTest, RoundTripWithCacheSource)
{
    auto const node = makeNode(cacheSource);
    auto const parsed = roundTrip(node);

    EXPECT_EQ(parsed.cacheSource, cacheSource);
    EXPECT_EQ(parsed.updateTime, node.updateTime);
    EXPECT_EQ(parsed.dbRole, node.dbRole);
    EXPECT_EQ(parsed.etlStarted, node.etlStarted);
    EXPECT_EQ(parsed.cacheIsFull, node.cacheIsFull);
    EXPECT_EQ(parsed.cacheIsCurrentlyLoading, node.cacheIsCurrentlyLoading);
}

TEST_F(ClioNodeCacheSourceTest, RoundTripWithoutCacheSource)
{
    auto const node = makeNode(std::nullopt);
    auto const parsed = roundTrip(node);

    EXPECT_FALSE(parsed.cacheSource.has_value());
    EXPECT_EQ(parsed.updateTime, node.updateTime);
    EXPECT_EQ(parsed.dbRole, node.dbRole);
    EXPECT_EQ(parsed.etlStarted, node.etlStarted);
    EXPECT_EQ(parsed.cacheIsFull, node.cacheIsFull);
    EXPECT_EQ(parsed.cacheIsCurrentlyLoading, node.cacheIsCurrentlyLoading);
}

TEST_F(ClioNodeCacheSourceTest, OldRecordWithoutCacheSource)
{
    boost::json::value const jsonValue = {
        {"update_time", updateTimeStr},
        {"db_role", 2},
        {"etl_started", true},
        {"cache_is_full", true},
        {"cache_is_currently_loading", false},
    };
    auto const node = boost::json::value_to<ClioNode>(jsonValue);
    EXPECT_FALSE(node.cacheSource.has_value());
}

TEST_F(ClioNodeCacheSourceTest, MalformedCacheSourceDoesNotHideOtherErrors)
{
    boost::json::value const jsonValue = {
        {"update_time", updateTimeStr},
        {"db_role", 10},
        {"cache_source", "garbage"},
    };
    EXPECT_FALSE(boost::json::try_value_to<ClioNode>(jsonValue).has_value());
}
