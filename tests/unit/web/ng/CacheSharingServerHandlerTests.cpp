#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "rpc/WorkQueue.hpp"
#include "util/AsioContextTestFixture.hpp"
#include "util/MockAssert.hpp"
#include "util/MockCacheSharingHandler.hpp"
#include "util/MockPrometheus.hpp"
#include "util/Taggable.hpp"
#include "util/config/ConfigDefinition.hpp"
#include "util/config/ConfigValue.hpp"
#include "util/config/Types.hpp"
#include "web/ng/CacheSharingServerHandler.hpp"
#include "web/ng/MockConnection.hpp"
#include "web/ng/Request.hpp"

#include <boost/asio/spawn.hpp>
#include <boost/beast/core/flat_buffer.hpp>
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

using namespace web::ng;
using namespace util::config;
namespace http = boost::beast::http;
using CacheSharingError = data::cache::CacheSharingHandlerInterface::Error;
using testing::Return;

namespace {

constexpr auto kToken = "SOMETOKEN";
constexpr auto kAuthorization = "Bearer SOMETOKEN";
constexpr auto kKeyHex = "00000000000000000000000000000000000000000000000000000000000000FF";

[[nodiscard]] Request
makeRequest(std::string const& target, std::optional<std::string> const& authorization)
{
    http::request<http::string_body> request{http::verb::get, target, 11};
    if (authorization.has_value())
        request.set(http::field::authorization, *authorization);
    return Request{std::move(request)};
}

}  // namespace

struct CacheSharingServerHandlerTestBase : util::prometheus::WithPrometheus, SyncAsioContextTest {
    util::TagDecoratorFactory const tagFactory{ClioConfigDefinition{
        {"log.tag_style", ConfigValue{ConfigType::String}.defaultValue("uint")},
    }};
    StrictMockConnection connection{"some ip", boost::beast::flat_buffer{}, tagFactory};
    std::shared_ptr<MockCacheSharingHandler> handler = std::make_shared<MockCacheSharingHandler>();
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

    [[nodiscard]] http::response<http::string_body>
    call(CacheSharingServerHandler& serverHandler, Request const& request)
    {
        std::optional<http::response<http::string_body>> response;
        runSpawn([&](boost::asio::yield_context yield) {
            response = serverHandler(request, connection, nullptr, yield).intoHttpResponse();
        });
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

struct CacheSharingServerHandlerTest : CacheSharingServerHandlerTestBase {
    rpc::WorkQueue workQueue{1};
    CacheSharingServerHandler serverHandler{handler, workQueue};

    [[nodiscard]] http::response<http::string_body>
    call(Request const& request)
    {
        return CacheSharingServerHandlerTestBase::call(serverHandler, request);
    }
};

TEST_F(CacheSharingServerHandlerTest, MissingAuthorizationHeaderIsUnauthorized)
{
    auto const response = call(makeRequest("/v2/cache", std::nullopt));

    expectError(response, http::status::unauthorized);
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST_F(CacheSharingServerHandlerTest, MalformedAuthorizationHeaderIsUnauthorized)
{
    auto const response = call(makeRequest("/v2/cache", "Basic SOMETOKEN"));

    expectError(response, http::status::unauthorized);
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST_F(CacheSharingServerHandlerTest, InvalidTokenIsUnauthorized)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::unexpected{CacheSharingError::BadToken}));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    expectError(response, http::status::unauthorized);
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST_F(CacheSharingServerHandlerTest, TokenIsCheckedBeforeQuery)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::unexpected{CacheSharingError::BadToken}));

    auto const response = call(makeRequest("/v2/cache?foo=bar", kAuthorization));

    expectError(response, http::status::unauthorized);
}

TEST_F(CacheSharingServerHandlerTest, MalformedQueryIsBadRequest)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::expected<void, CacheSharingError>{}));

    auto const response = call(makeRequest("/v2/cache?foo=bar", kAuthorization));

    expectError(response, http::status::bad_request);
}

TEST_F(CacheSharingServerHandlerTest, AllSlotsTakenIsServiceUnavailable)
{
    EXPECT_CALL(*handler, authorize(kToken))
        .WillOnce(Return(std::expected<void, CacheSharingError>{}));
    EXPECT_CALL(*handler, tryAcquireSlot())
        .WillOnce(Return(std::unexpected{CacheSharingError::Busy}));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    expectError(response, http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Server is too busy");
}

TEST_F(CacheSharingServerHandlerTest, SlotIsHeldUntilJobEnds)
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

TEST_F(CacheSharingServerHandlerTest, UnavailableIsServiceUnavailable)
{
    expectAuthorizedWithSlot();
    EXPECT_CALL(*handler, makeChunk(testing::_, std::optional<xrpl::uint256>{}))
        .WillOnce(Return(std::unexpected{CacheSharingError::Unavailable}));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    expectError(response, http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Cache is not available");
    EXPECT_EQ(*takenSlots, 0);
}

TEST_F(CacheSharingServerHandlerTest, ChunkFromBeginning)
{
    std::string const chunk{"\x00\x01\xFF binary\r\n", 12};
    expectAuthorizedWithSlot();
    EXPECT_CALL(*handler, makeChunk(testing::_, std::optional<xrpl::uint256>{}))
        .WillOnce(Return(chunk));

    auto const response = call(makeRequest("/v2/cache", kAuthorization));

    EXPECT_EQ(response.result(), http::status::ok);
    EXPECT_EQ(response[http::field::content_type], "application/octet-stream");
    EXPECT_EQ(response.body(), chunk);
    EXPECT_EQ(response.version(), 11);
    EXPECT_TRUE(response.keep_alive());
}

TEST_F(CacheSharingServerHandlerTest, ChunkAfterKey)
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

struct CacheSharingServerHandlerQueueFullTest : CacheSharingServerHandlerTestBase {
    rpc::WorkQueue workQueue{
        rpc::WorkQueue::kDontStartProcessingTag,
        /* numWorkers = */ 1,
        /* maxSize = */ 1
    };
    CacheSharingServerHandler serverHandler{handler, workQueue};
};

TEST_F(CacheSharingServerHandlerQueueFullTest, QueueFullIsServiceUnavailable)
{
    // The queue doesn't process tasks, so this one keeps it full
    ASSERT_TRUE(workQueue.postCoro([](auto /* yield */) {}, /* isWhiteListed = */ true));
    expectAuthorizedWithSlot();

    auto const response = call(serverHandler, makeRequest("/v2/cache", kAuthorization));

    expectError(response, http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Server is too busy");
    EXPECT_EQ(*takenSlots, 0);
}

struct CacheSharingServerHandlerAssertTest : common::util::WithMockAssert,
                                             util::prometheus::WithPrometheus {
    rpc::WorkQueue workQueue{1};
};

TEST_F(CacheSharingServerHandlerAssertTest, NullHandler)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingServerHandler(nullptr, workQueue));
}
