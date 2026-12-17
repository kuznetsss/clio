#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "rpc/WorkQueue.hpp"
#include "util/MockAssert.hpp"
#include "util/MockCacheSharingHandler.hpp"
#include "util/MockHttpSession.hpp"
#include "util/MockPrometheus.hpp"
#include "util/NameGenerator.hpp"
#include "web/CacheSharingServerHandler.hpp"

#include <boost/beast/http/field.hpp>
#include <boost/beast/http/message.hpp>
#include <boost/beast/http/status.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/beast/http/verb.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <atomic>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>

using namespace web;
namespace http = boost::beast::http;
using CacheSharingError = data::cache::CacheSharingHandlerInterface::Error;
using testing::Return;

namespace {

constexpr auto kToken = "SOMETOKEN";
constexpr auto kAuthorization = "Bearer SOMETOKEN";
constexpr auto kKeyHex = "00000000000000000000000000000000000000000000000000000000000000FF";

[[nodiscard]] http::request<http::string_body>
makeRequest(
    std::string const& target,
    std::optional<std::string> const& authorization,
    unsigned int version = 11
)
{
    http::request<http::string_body> request{http::verb::get, target, version};
    if (authorization.has_value())
        request.set(http::field::authorization, *authorization);
    return request;
}

}  // namespace

struct LegacyCacheSharingServerHandlerShouldHandleTestBundle {
    std::string testName;
    http::verb method;
    std::string target;
    bool expected;
};

struct LegacyCacheSharingServerHandlerShouldHandleTest
    : testing::TestWithParam<LegacyCacheSharingServerHandlerShouldHandleTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    AllCases,
    LegacyCacheSharingServerHandlerShouldHandleTest,
    testing::Values(
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "GetExactPath",
            .method = http::verb::get,
            .target = "/v2/cache",
            .expected = true,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "GetWithQuery",
            .method = http::verb::get,
            .target = std::string{"/v2/cache?from="} + kKeyHex,
            .expected = true,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "GetWithMalformedQuery",
            .method = http::verb::get,
            .target = "/v2/cache?foo=bar",
            .expected = true,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "GetWithEmptyQuery",
            .method = http::verb::get,
            .target = "/v2/cache?",
            .expected = true,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "Post",
            .method = http::verb::post,
            .target = "/v2/cache",
            .expected = false,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "Head",
            .method = http::verb::head,
            .target = "/v2/cache",
            .expected = false,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "PathWithSuffix",
            .method = http::verb::get,
            .target = "/v2/cachex",
            .expected = false,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "PathWithTrailingSlash",
            .method = http::verb::get,
            .target = "/v2/cache/",
            .expected = false,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "PathPrefix",
            .method = http::verb::get,
            .target = "/v2/cach",
            .expected = false,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "Root",
            .method = http::verb::get,
            .target = "/",
            .expected = false,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "CacheState",
            .method = http::verb::get,
            .target = "/cache_state",
            .expected = false,
        },
        LegacyCacheSharingServerHandlerShouldHandleTestBundle{
            .testName = "PathInQuery",
            .method = http::verb::get,
            .target = "/?/v2/cache",
            .expected = false,
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(LegacyCacheSharingServerHandlerShouldHandleTest, ShouldHandle)
{
    http::request<http::string_body> const request{GetParam().method, GetParam().target, 11};
    EXPECT_EQ(CacheSharingServerHandler::shouldHandle(request), GetParam().expected);
}

struct LegacyCacheSharingServerHandlerTestBase : util::prometheus::WithPrometheus {
    std::shared_ptr<MockCacheSharingHandler> handler = std::make_shared<MockCacheSharingHandler>();
    std::shared_ptr<MockHttpSession> session = std::make_shared<MockHttpSession>();
    std::shared_ptr<std::atomic<std::size_t>> takenSlots =
        std::make_shared<std::atomic<std::size_t>>(0);

    void
    expectAuthorizedWithSlot()
    {
        EXPECT_CALL(*handler, authorize(kToken))
            .WillOnce(Return(std::expected<void, CacheSharingError>{}));
        EXPECT_CALL(*handler, tryAcquireSlot()).WillOnce([this] {
            return MockCacheSharingHandler::acquireTestSlot(takenSlots);
        });
    }

    /**
     * @brief Handle a request and wait for the work queue to finish the job, if any.
     *
     * @note The work queue is stopped, so it can be called only once in a test.
     */
    [[nodiscard]] http::response<http::string_body>
    call(
        CacheSharingServerHandler const& serverHandler,
        rpc::WorkQueue& workQueue,
        http::request<http::string_body> const& request
    ) const
    {
        std::optional<http::response<http::string_body>> response;
        EXPECT_CALL(*session, sendHttpResponse)
            .WillOnce([&response](http::response<http::string_body> sent) {
                response = std::move(sent);
            });

        serverHandler.handle(request, session);
        workQueue.stop();  // waits for the job to finish

        [&] { ASSERT_TRUE(response.has_value()); }();
        return *std::move(response);  // NOLINT(bugprone-unchecked-optional-access)
    }

    static void
    expectError(http::response<http::string_body> const& response, http::status status)
    {
        EXPECT_EQ(response.result(), status);
        EXPECT_EQ(response[http::field::content_type], "text/plain");
        EXPECT_FALSE(response.body().empty());
    }
};

struct LegacyCacheSharingServerHandlerTest : LegacyCacheSharingServerHandlerTestBase {
    rpc::WorkQueue workQueue{1};
    CacheSharingServerHandler serverHandler{handler, workQueue};

    [[nodiscard]] http::response<http::string_body>
    call(http::request<http::string_body> const& request)
    {
        return LegacyCacheSharingServerHandlerTestBase::call(serverHandler, workQueue, request);
    }
};

TEST_F(LegacyCacheSharingServerHandlerTest, MissingAuthorizationHeaderIsUnauthorized)
{
    auto const response = call(makeRequest("/v2/cache", std::nullopt));

    expectError(response, http::status::unauthorized);
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST_F(LegacyCacheSharingServerHandlerTest, MalformedAuthorizationHeaderIsUnauthorized)
{
    auto const response = call(makeRequest("/v2/cache", "Basic SOMETOKEN"));

    expectError(response, http::status::unauthorized);
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST_F(LegacyCacheSharingServerHandlerTest, InvalidTokenIsUnauthorized)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::unexpected{CacheSharingError::BadToken}));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    expectError(response, http::status::unauthorized);
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST_F(LegacyCacheSharingServerHandlerTest, TokenIsCheckedBeforeQuery)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::unexpected{CacheSharingError::BadToken}));

    auto const response = call(makeRequest("/v2/cache?foo=bar", kAuthorization));

    expectError(response, http::status::unauthorized);
}

TEST_F(LegacyCacheSharingServerHandlerTest, MalformedQueryIsBadRequest)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::expected<void, CacheSharingError>{}));

    auto const response = call(makeRequest("/v2/cache?foo=bar", kAuthorization));

    expectError(response, http::status::bad_request);
    EXPECT_FALSE(response.count(http::field::www_authenticate));
}

TEST_F(LegacyCacheSharingServerHandlerTest, AllSlotsTakenIsServiceUnavailable)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::expected<void, CacheSharingError>{}));
    EXPECT_CALL(*handler, tryAcquireSlot())
        .WillOnce(Return(std::unexpected{CacheSharingError::Busy}));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    expectError(response, http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Server is too busy");
}

TEST_F(LegacyCacheSharingServerHandlerTest, SlotIsHeldUntilJobEnds)
{
    expectAuthorizedWithSlot();
    EXPECT_CALL(*handler, makeChunk(testing::_, std::optional<xrpl::uint256>{})).WillOnce([this] {
        EXPECT_EQ(*takenSlots, 1);
        return std::string{"some chunk"};
    });

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    EXPECT_EQ(response.result(), http::status::ok);
    EXPECT_EQ(*takenSlots, 0);
}

TEST_F(LegacyCacheSharingServerHandlerTest, UnavailableIsServiceUnavailable)
{
    expectAuthorizedWithSlot();
    EXPECT_CALL(*handler, makeChunk(testing::_, std::optional<xrpl::uint256>{}))
        .WillOnce(Return(std::unexpected{CacheSharingError::Unavailable}));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    expectError(response, http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Cache is not available");
    EXPECT_EQ(*takenSlots, 0);
}

TEST_F(LegacyCacheSharingServerHandlerTest, ChunkFromBeginning)
{
    std::string const chunk{"\x00\x01\xFF binary\r\n", 12};
    expectAuthorizedWithSlot();
    EXPECT_CALL(*handler, makeChunk(testing::_, std::optional<xrpl::uint256>{}))
        .WillOnce(Return(chunk));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    EXPECT_EQ(response.result(), http::status::ok);
    EXPECT_EQ(response[http::field::content_type], "application/octet-stream");
    EXPECT_EQ(response.body(), chunk);
    EXPECT_EQ(response[http::field::content_length], "12");
    EXPECT_EQ(response.version(), 11);
    EXPECT_TRUE(response.keep_alive());
}

TEST_F(LegacyCacheSharingServerHandlerTest, ChunkAfterKey)
{
    std::string const chunk = "some chunk";
    expectAuthorizedWithSlot();
    EXPECT_CALL(*handler, makeChunk(testing::_, std::optional{xrpl::uint256{0xFF}}))
        .WillOnce(Return(chunk));

    auto const response =
        call(makeRequest(std::string{"/v2/cache?from="} + kKeyHex, kAuthorization));

    EXPECT_EQ(response.result(), http::status::ok);
    EXPECT_EQ(response[http::field::content_type], "application/octet-stream");
    EXPECT_EQ(response.body(), chunk);
}

TEST_F(LegacyCacheSharingServerHandlerTest, ChunkKeepsHttpVersionAndConnectionClose)
{
    expectAuthorizedWithSlot();
    EXPECT_CALL(*handler, makeChunk(testing::_, std::optional<xrpl::uint256>{}))
        .WillOnce(Return(std::string{"some chunk"}));

    // HTTP/1.0 without "Connection: keep-alive" closes the connection
    auto const response = call(makeRequest("/v2/cache", kAuthorization, 10));

    EXPECT_EQ(response.result(), http::status::ok);
    EXPECT_EQ(response.version(), 10);
    EXPECT_FALSE(response.keep_alive());
}

TEST_F(LegacyCacheSharingServerHandlerTest, ErrorKeepsHttpVersionAndConnectionClose)
{
    auto request = makeRequest("/v2/cache", std::nullopt);
    request.keep_alive(false);

    auto const response = call(request);

    expectError(response, http::status::unauthorized);
    EXPECT_EQ(response.version(), 11);
    EXPECT_FALSE(response.keep_alive());
}

struct LegacyCacheSharingServerHandlerQueueFullTest : LegacyCacheSharingServerHandlerTestBase {
    rpc::WorkQueue workQueue{
        rpc::WorkQueue::kDontStartProcessingTag,
        /* numWorkers = */ 1,
        /* maxSize = */ 1
    };
    CacheSharingServerHandler serverHandler{handler, workQueue};
};

TEST_F(LegacyCacheSharingServerHandlerQueueFullTest, QueueFullIsServiceUnavailable)
{
    // The queue doesn't process tasks, so this one keeps it full
    ASSERT_TRUE(workQueue.postCoro([](auto /* yield */) {}, /* isWhiteListed = */ true));
    expectAuthorizedWithSlot();

    // The slot must be freed before the busy response is sent
    std::optional<std::size_t> takenWhenSent;
    EXPECT_CALL(*session, sendHttpResponse)
        .WillOnce([this, &takenWhenSent](http::response<http::string_body> response) {
            takenWhenSent = takenSlots->load();
            expectError(response, http::status::service_unavailable);
            EXPECT_EQ(response.body(), "Server is too busy");
        });

    serverHandler.handle(makeRequest("/v2/cache", kAuthorization), session);

    EXPECT_EQ(takenWhenSent, 0u);
    EXPECT_EQ(*takenSlots, 0);
}

struct LegacyCacheSharingServerHandlerAssertTest : common::util::WithMockAssert,
                                                   util::prometheus::WithPrometheus {
    rpc::WorkQueue workQueue{1};
};

TEST_F(LegacyCacheSharingServerHandlerAssertTest, NullHandler)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingServerHandler(nullptr, workQueue));
}
