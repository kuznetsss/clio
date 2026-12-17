#include "cluster/Backend.hpp"
#include "cluster/CacheDonors.hpp"
#include "cluster/CacheSource.hpp"
#include "cluster/ClioNode.hpp"

#include <boost/asio/ip/address.hpp>
#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace cluster;

namespace {

CacheSource
makeSource(std::string const& ip, std::uint16_t port)
{
    return CacheSource{
        .ipAddress = boost::asio::ip::make_address(ip),
        .port = port,
        .sslRequired = false,
        .token = "token-" + ip,
    };
}

}  // namespace

struct CacheDonorsTest : testing::Test {
    ClioNode::Uuid selfUuid =
        std::make_shared<boost::uuids::uuid>(boost::uuids::random_generator()());
    ClioNode::Uuid uuid1 = std::make_shared<boost::uuids::uuid>(boost::uuids::random_generator()());
    ClioNode::Uuid uuid2 = std::make_shared<boost::uuids::uuid>(boost::uuids::random_generator()());
    ClioNode::Uuid uuid3 = std::make_shared<boost::uuids::uuid>(boost::uuids::random_generator()());

    CacheSource source1 = makeSource("10.0.0.1", 1001);
    CacheSource source2 = makeSource("10.0.0.2", 1002);
    CacheSource source3 = makeSource("10.0.0.3", 1003);
    CacheSource selfSource = makeSource("10.0.0.100", 1100);

    CacheDonors donors;

    static ClioNode
    makeNode(ClioNode::Uuid uuid, std::optional<CacheSource> cacheSource = std::nullopt)
    {
        return ClioNode{
            .uuid = std::move(uuid),
            .updateTime = std::chrono::system_clock::now(),
            .dbRole = ClioNode::DbRole::NotWriter,
            .etlStarted = true,
            .cacheIsFull = true,
            .cacheIsCurrentlyLoading = false,
            .cacheSource = std::move(cacheSource),
        };
    }

    static std::shared_ptr<Backend::ClusterData const>
    makeClusterData(std::vector<ClioNode> nodes)
    {
        return std::make_shared<Backend::ClusterData const>(std::move(nodes));
    }

    static std::shared_ptr<Backend::ClusterData const>
    makeFailedClusterData()
    {
        return std::make_shared<Backend::ClusterData const>(std::unexpected{"Connection failed"});
    }
};

TEST_F(CacheDonorsTest, EmptyBeforeAnyState)
{
    EXPECT_TRUE(donors.get().empty());
}

TEST_F(CacheDonorsTest, ExcludesSelf)
{
    donors.onNewState(
        selfUuid, makeClusterData({makeNode(uuid1, source1), makeNode(selfUuid, selfSource)})
    );

    EXPECT_THAT(donors.get(), testing::ElementsAre(CacheDonor{.uuid = *uuid1, .source = source1}));
}

TEST_F(CacheDonorsTest, ExcludesNodesNotAdvertisingCacheSource)
{
    donors.onNewState(
        selfUuid,
        makeClusterData(
            {makeNode(uuid1), makeNode(uuid2, source2), makeNode(uuid3), makeNode(selfUuid)}
        )
    );

    EXPECT_THAT(donors.get(), testing::ElementsAre(CacheDonor{.uuid = *uuid2, .source = source2}));
}

TEST_F(CacheDonorsTest, KeepsInputOrder)
{
    donors.onNewState(
        selfUuid,
        makeClusterData({
            makeNode(uuid3, source3),
            makeNode(uuid1, source1),
            makeNode(uuid2, source2),
            makeNode(selfUuid),
        })
    );

    EXPECT_THAT(
        donors.get(),
        testing::ElementsAre(
            CacheDonor{.uuid = *uuid3, .source = source3},
            CacheDonor{.uuid = *uuid1, .source = source1},
            CacheDonor{.uuid = *uuid2, .source = source2}
        )
    );
}

TEST_F(CacheDonorsTest, NewStateReplacesPreviousOne)
{
    donors.onNewState(
        selfUuid,
        makeClusterData({makeNode(uuid1, source1), makeNode(uuid2, source2), makeNode(selfUuid)})
    );
    ASSERT_EQ(donors.get().size(), 2);

    donors.onNewState(
        selfUuid,
        makeClusterData({
            makeNode(uuid1),
            makeNode(uuid2, source2),
            makeNode(uuid3, source3),
            makeNode(selfUuid),
        })
    );

    EXPECT_THAT(
        donors.get(),
        testing::ElementsAre(
            CacheDonor{.uuid = *uuid2, .source = source2},
            CacheDonor{.uuid = *uuid3, .source = source3}
        )
    );
}

TEST_F(CacheDonorsTest, FailedReadClearsList)
{
    donors.onNewState(selfUuid, makeClusterData({makeNode(uuid1, source1), makeNode(selfUuid)}));
    ASSERT_EQ(donors.get().size(), 1);

    donors.onNewState(selfUuid, makeFailedClusterData());

    EXPECT_TRUE(donors.get().empty());
}

TEST_F(CacheDonorsTest, FailedReadOnEmptyListKeepsItEmpty)
{
    donors.onNewState(selfUuid, makeFailedClusterData());

    EXPECT_TRUE(donors.get().empty());
}
