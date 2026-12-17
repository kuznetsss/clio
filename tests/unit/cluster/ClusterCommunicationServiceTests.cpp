#include "cluster/CacheDonors.hpp"
#include "cluster/CacheSharingState.hpp"
#include "cluster/CacheSource.hpp"
#include "cluster/ClioNode.hpp"
#include "cluster/ClusterCommunicationService.hpp"
#include "data/BackendInterface.hpp"
#include "etl/SystemState.hpp"
#include "util/MockBackendTestFixture.hpp"
#include "util/MockLedgerCacheLoadingState.hpp"
#include "util/MockPrometheus.hpp"
#include "util/MockWriterState.hpp"
#include "util/NameGenerator.hpp"
#include "util/config/ConfigDefinition.hpp"
#include "util/config/ConfigFileJson.hpp"
#include "util/prometheus/Prometheus.hpp"

#include <boost/asio/ip/address.hpp>
#include <boost/json/object.hpp>
#include <boost/json/parse.hpp>
#include <boost/json/serialize.hpp>
#include <boost/json/value_from.hpp>
#include <boost/uuid/uuid.hpp>
#include <fmt/format.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <semaphore>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace cluster;

struct ClusterCommunicationServiceTest : util::prometheus::WithPrometheus, MockBackendTest {
    std::unique_ptr<NiceMockWriterState> writerState = std::make_unique<NiceMockWriterState>();
    NiceMockWriterState& writerStateRef = *writerState;
    std::unique_ptr<NiceMockLedgerCacheLoadingState> cacheLoadingState =
        std::make_unique<NiceMockLedgerCacheLoadingState>();
    std::shared_ptr<CacheSharingState const> cacheSharingState =
        std::make_shared<CacheSharingState const>(
            CacheSharingState::Mode::Never,
            std::nullopt,
            std::make_unique<MockWriterState>()
        );
    std::shared_ptr<CacheDonors> cacheDonors = std::make_shared<CacheDonors>();

    static constexpr std::chrono::milliseconds kShortInterval{1};

    static boost::uuids::uuid
    makeUuid(uint8_t value)
    {
        boost::uuids::uuid uuid{};
        std::ranges::fill(uuid, value);
        return uuid;
    }

    static ClioNode
    makeNode(boost::uuids::uuid const& uuid, ClioNode::DbRole role)
    {
        return ClioNode{
            .uuid = std::make_shared<boost::uuids::uuid>(uuid),
            .updateTime = std::chrono::system_clock::now(),
            .dbRole = role,
            .etlStarted = true,
            .cacheIsFull = true,
            .cacheIsCurrentlyLoading = false,
        };
    }

    static std::string
    nodeToJson(ClioNode const& node)
    {
        boost::json::value const v = boost::json::value_from(node);
        return boost::json::serialize(v);
    }

    ClusterCommunicationServiceTest()
    {
        ON_CALL(writerStateRef, clone()).WillByDefault(testing::Invoke([] {
            auto state = std::make_unique<NiceMockWriterState>();
            ON_CALL(*state, isReadOnly()).WillByDefault(testing::Return(false));
            ON_CALL(*state, isWriting()).WillByDefault(testing::Return(true));
            return state;
        }));
        ON_CALL(writerStateRef, isReadOnly()).WillByDefault(testing::Return(false));
        ON_CALL(writerStateRef, isWriting()).WillByDefault(testing::Return(true));
        ON_CALL(*cacheLoadingState, clone()).WillByDefault(testing::Invoke([] {
            return std::make_unique<NiceMockLedgerCacheLoadingState>();
        }));
    }

    static bool
    waitForSignal(
        std::binary_semaphore& sem,
        std::chrono::milliseconds timeout = std::chrono::milliseconds{1000}
    )
    {
        return sem.try_acquire_for(timeout);
    }
};

TEST_F(ClusterCommunicationServiceTest, BackendReadsAndWritesData)
{
    auto const otherUuid = makeUuid(0x02);
    std::binary_semaphore fetchSemaphore{0};
    std::binary_semaphore writeSemaphore{0};

    BackendInterface::ClioNodesDataFetchResult fetchResult{
        std::vector<std::pair<boost::uuids::uuid, std::string>>{
            {otherUuid, nodeToJson(makeNode(otherUuid, ClioNode::DbRole::Writer))},
        }
    };

    ON_CALL(*backend_, fetchClioNodesData).WillByDefault(testing::Invoke([&](auto) {
        fetchSemaphore.release();
        return fetchResult;
    }));

    ON_CALL(*backend_, writeNodeMessage).WillByDefault(testing::Invoke([&](auto, auto) {
        writeSemaphore.release();
    }));

    ClusterCommunicationService service{
        backend_,
        std::move(writerState),
        std::move(cacheLoadingState),
        cacheSharingState,
        cacheDonors,
        kShortInterval,
        kShortInterval
    };

    service.run();

    EXPECT_TRUE(waitForSignal(fetchSemaphore));
    EXPECT_TRUE(waitForSignal(writeSemaphore));

    service.stop();
}

TEST_F(ClusterCommunicationServiceTest, MetricsGetsNewStateFromBackend)
{
    auto const otherUuid = makeUuid(0x02);
    std::binary_semaphore writerActionSemaphore{0};

    BackendInterface::ClioNodesDataFetchResult fetchResult{
        std::vector<std::pair<boost::uuids::uuid, std::string>>{
            {otherUuid, nodeToJson(makeNode(otherUuid, ClioNode::DbRole::Writer))},
        }
    };

    ON_CALL(*backend_, fetchClioNodesData).WillByDefault(testing::Invoke([&](auto) {
        return fetchResult;
    }));

    ON_CALL(writerStateRef, clone()).WillByDefault(testing::Invoke([&] mutable {
        auto state = std::make_unique<NiceMockWriterState>();
        ON_CALL(*state, startWriting()).WillByDefault(testing::Invoke([&] {
            writerActionSemaphore.release();
        }));
        ON_CALL(*state, giveUpWriting()).WillByDefault(testing::Invoke([&] {
            writerActionSemaphore.release();
        }));
        return state;
    }));

    // const& triggers a GCC -Wdangling-reference false positive
    // NOLINTNEXTLINE(misc-const-correctness)
    auto& nodesInClusterMetric = PrometheusService::gaugeInt("cluster_nodes_total_number", {});
    auto const isHealthyMetric =
        PrometheusService::boolMetric("cluster_communication_is_healthy", {});

    ClusterCommunicationService service{
        backend_,
        std::move(writerState),
        std::move(cacheLoadingState),
        cacheSharingState,
        cacheDonors,
        kShortInterval,
        kShortInterval
    };

    service.run();

    // WriterDecider is called after metrics are updated so we could use it as a signal to stop
    EXPECT_TRUE(waitForSignal(writerActionSemaphore));

    service.stop();

    EXPECT_EQ(nodesInClusterMetric.value(), 2);
    EXPECT_TRUE(static_cast<bool>(isHealthyMetric));
}

TEST_F(ClusterCommunicationServiceTest, WriterDeciderCallsWriterStateMethodsAccordingly)
{
    auto const smallerUuid = makeUuid(0x00);
    std::binary_semaphore fetchSemaphore{0};
    std::binary_semaphore writerActionSemaphore{0};

    BackendInterface::ClioNodesDataFetchResult fetchResult{
        std::vector<std::pair<boost::uuids::uuid, std::string>>{
            {smallerUuid, nodeToJson(makeNode(smallerUuid, ClioNode::DbRole::Writer))},
        }
    };

    ON_CALL(*backend_, fetchClioNodesData).WillByDefault(testing::Invoke([&](auto) {
        fetchSemaphore.release();
        return fetchResult;
    }));

    ON_CALL(*backend_, writeNodeMessage).WillByDefault(testing::Return());

    ON_CALL(writerStateRef, clone()).WillByDefault(testing::Invoke([&] mutable {
        auto state = std::make_unique<NiceMockWriterState>();
        ON_CALL(*state, startWriting()).WillByDefault(testing::Invoke([&] {
            writerActionSemaphore.release();
        }));
        ON_CALL(*state, giveUpWriting()).WillByDefault(testing::Invoke([&] {
            writerActionSemaphore.release();
        }));
        return state;
    }));

    ClusterCommunicationService service{
        backend_,
        std::move(writerState),
        std::move(cacheLoadingState),
        cacheSharingState,
        cacheDonors,
        kShortInterval,
        kShortInterval
    };

    service.run();

    EXPECT_TRUE(waitForSignal(fetchSemaphore));
    EXPECT_TRUE(waitForSignal(writerActionSemaphore));

    service.stop();
}

TEST_F(ClusterCommunicationServiceTest, StopHaltsBackendOperations)
{
    std::atomic<int> backendOperationsCount{0};
    std::binary_semaphore fetchSemaphore{0};

    BackendInterface::ClioNodesDataFetchResult fetchResult{
        std::vector<std::pair<boost::uuids::uuid, std::string>>{}
    };

    ON_CALL(*backend_, fetchClioNodesData).WillByDefault(testing::Invoke([&](auto) {
        backendOperationsCount++;
        fetchSemaphore.release();
        return fetchResult;
    }));
    ON_CALL(*backend_, writeNodeMessage).WillByDefault(testing::Invoke([&](auto&&, auto&&) {
        backendOperationsCount++;
    }));

    ClusterCommunicationService service{
        backend_,
        std::move(writerState),
        std::move(cacheLoadingState),
        cacheSharingState,
        cacheDonors,
        kShortInterval,
        kShortInterval
    };

    service.run();
    EXPECT_TRUE(waitForSignal(fetchSemaphore));
    service.stop();

    auto const countAfterStop = backendOperationsCount.load();
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    EXPECT_EQ(backendOperationsCount.load(), countAfterStop);
}

TEST_F(ClusterCommunicationServiceTest, CacheDonorsGetAdvertisingNodeFromBackend)
{
    auto const otherUuid = makeUuid(0x02);
    auto otherNode = makeNode(otherUuid, ClioNode::DbRole::Writer);
    otherNode.cacheSource = CacheSource{
        .ipAddress = boost::asio::ip::make_address("10.0.0.2"),
        .port = 1234,
        .sslRequired = true,
        .token = "token",
    };

    BackendInterface::ClioNodesDataFetchResult const fetchResult{
        std::vector<std::pair<boost::uuids::uuid, std::string>>{
            {otherUuid, nodeToJson(otherNode)},
        }
    };
    ON_CALL(*backend_, fetchClioNodesData).WillByDefault(testing::Return(fetchResult));

    ClusterCommunicationService service{
        backend_,
        std::move(writerState),
        std::move(cacheLoadingState),
        cacheSharingState,
        cacheDonors,
        kShortInterval,
        kShortInterval
    };

    service.run();

    auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds{1};
    while (cacheDonors->get().empty() and std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});

    service.stop();

    EXPECT_THAT(
        cacheDonors->get(),
        testing::ElementsAre(CacheDonor{.uuid = otherUuid, .source = *otherNode.cacheSource})
    );
}

namespace {

util::config::ClioConfigDefinition
makeServiceConfig(std::string const& jsonString)
{
    auto json = boost::json::parse(jsonString).as_object();
    // server.ip and server.port are required by the Clio config; tests may override them
    auto& server = json["server"];
    if (not server.is_object())
        server = boost::json::object{};
    server.as_object().emplace("ip", "0.0.0.0");
    server.as_object().emplace("port", 51233);

    auto config = util::config::getClioConfig();
    auto const errors = config.parse(util::config::ConfigFileJson{std::move(json)});
    if (errors.has_value()) {
        for (auto const& e : *errors)
            ADD_FAILURE() << e.error;
    }
    return config;
}

}  // namespace

struct ClusterCommunicationServiceMakeTestBundle {
    std::string testName;
    bool limitLoadInCluster;
};

struct ClusterCommunicationServiceMakeTest
    : util::prometheus::WithPrometheus,
      MockBackendTest,
      testing::WithParamInterface<ClusterCommunicationServiceMakeTestBundle> {
    std::shared_ptr<etl::SystemState> systemState = std::make_shared<etl::SystemState>();
};

INSTANTIATE_TEST_SUITE_P(
    LimitLoadInCluster,
    ClusterCommunicationServiceMakeTest,
    testing::Values(
        ClusterCommunicationServiceMakeTestBundle{
            .testName = "AllowsLoadingWhenTrue",
            .limitLoadInCluster = true
        },
        ClusterCommunicationServiceMakeTestBundle{
            .testName = "DoesNotAllowLoadingWhenFalse",
            .limitLoadInCluster = false
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(ClusterCommunicationServiceMakeTest, LoadingAllowedMatchesConfig)
{
    auto const& param = GetParam();
    auto const config = makeServiceConfig(
        fmt::format(R"({{"cache": {{"limit_load_in_cluster": {}}}}})", param.limitLoadInCluster)
    );

    auto const result = ClusterCommunicationService::make(config, backend_, systemState);

    ASSERT_TRUE(result.has_value()) << result.error();
    ASSERT_NE(result->cacheLoadingState, nullptr);
    EXPECT_EQ(result->cacheLoadingState->isLoadingAllowed(), not param.limitLoadInCluster);
}

struct ClusterCommunicationServiceMakeCacheShareTest : util::prometheus::WithPrometheus,
                                                       MockBackendTest {
    std::shared_ptr<etl::SystemState> systemState = std::make_shared<etl::SystemState>();
};

TEST_F(ClusterCommunicationServiceMakeCacheShareTest, ModeNever)
{
    backend_->cache().setFull();
    auto const config = makeServiceConfig(R"({"cache": {"share": {"mode": "never"}}})");

    auto const result = ClusterCommunicationService::make(config, backend_, systemState);

    ASSERT_TRUE(result.has_value()) << result.error();
    ASSERT_NE(result->cacheSharingState, nullptr);
    EXPECT_FALSE(result->cacheSharingState->isServing());
    EXPECT_EQ(result->cacheSharingState->dump(), std::nullopt);
    ASSERT_NE(result->cacheDonors, nullptr);
    EXPECT_TRUE(result->cacheDonors->get().empty());
}

TEST_F(ClusterCommunicationServiceMakeCacheShareTest, ModeAlwaysWithIpAddress)
{
    backend_->cache().setFull();
    auto const config = makeServiceConfig(
        R"({"cache": {"share": {"mode": "always", "ip_address": "10.0.0.1"}}, "server": {"port": 1234}})"
    );

    auto const result = ClusterCommunicationService::make(config, backend_, systemState);

    ASSERT_TRUE(result.has_value()) << result.error();
    ASSERT_NE(result->cacheSharingState, nullptr);
    auto const source = result->cacheSharingState->dump();
    ASSERT_TRUE(source.has_value());
    EXPECT_EQ(source->ipAddress, boost::asio::ip::make_address("10.0.0.1"));
    EXPECT_EQ(source->port, 1234);
    EXPECT_FALSE(source->sslRequired);
    EXPECT_EQ(source->token.size(), 64);
    EXPECT_TRUE(result->cacheSharingState->isTokenValid(source->token));
    ASSERT_NE(result->cacheDonors, nullptr);
    EXPECT_TRUE(result->cacheDonors->get().empty());
}

TEST_F(ClusterCommunicationServiceMakeCacheShareTest, ModeAlwaysWithoutIp)
{
    auto const config = makeServiceConfig(R"({"cache": {"share": {"mode": "always"}}})");

    auto const result = ClusterCommunicationService::make(config, backend_, systemState);

    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), testing::HasSubstr("cache.share.ip_address"));
}
