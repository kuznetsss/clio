#include "web/ng/CacheSharingServerHandler.hpp"

#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "rpc/WorkQueue.hpp"
#include "util/Assert.hpp"
#include "util/CoroutineGroup.hpp"
#include "web/CacheSharingRequest.hpp"
#include "web/SubscriptionContextInterface.hpp"
#include "web/ng/Connection.hpp"
#include "web/ng/Request.hpp"
#include "web/ng/Response.hpp"

#include <boost/asio/spawn.hpp>
#include <boost/beast/http/field.hpp>
#include <boost/beast/http/message.hpp>
#include <boost/beast/http/status.hpp>

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace http = boost::beast::http;

namespace web::ng {

namespace {

using CacheSharingError = data::cache::CacheSharingHandlerInterface::Error;

constexpr std::string_view kTextPlain = "text/plain";
constexpr std::string_view kOctetStream = "application/octet-stream";

[[nodiscard]] http::response<http::string_body>
makeHttpResponse(
    http::status status,
    std::string body,
    std::string_view contentType,
    Request const& request
)
{
    auto const maybeHttpRequest = request.asHttpRequest();
    ASSERT(maybeHttpRequest.has_value(), "Got not a http request in Get");

    http::response<http::string_body> response{
        status,
        maybeHttpRequest->get().version(),  // NOLINT(bugprone-unchecked-optional-access)
        std::move(body)
    };
    response.set(http::field::content_type, contentType);
    return response;
}

/**
 * @brief Make a plain-text error response; a 401 also gets @c WWW-Authenticate: @c Bearer.
 *
 * @param status The status of the response
 * @param request The request to respond to
 * @param message The body; the reason phrase of @p status if empty
 * @return The response
 */
[[nodiscard]] Response
makeErrorResponse(http::status status, Request const& request, std::string_view message = {})
{
    auto const reason = http::obsolete_reason(status);
    auto body = message.empty() ? std::string{reason.data(), reason.size()} : std::string{message};
    auto response = makeHttpResponse(status, std::move(body), kTextPlain, request);
    if (status == http::status::unauthorized)
        response.set(http::field::www_authenticate, "Bearer");
    return Response{std::move(response), request};
}

[[nodiscard]] Response
makeErrorResponse(CacheSharingError error, Request const& request)
{
    switch (error) {
        case CacheSharingError::BadToken:
            return makeErrorResponse(http::status::unauthorized, request);
        case CacheSharingError::Unavailable:
            return makeErrorResponse(
                http::status::service_unavailable, request, "Cache is not available"
            );
    }
    std::unreachable();
}

}  // namespace

CacheSharingServerHandler::CacheSharingServerHandler(
    std::shared_ptr<data::cache::CacheSharingHandlerInterface const> handler,
    rpc::WorkQueue& workQueue
)
    : handler_{std::move(handler)}, workQueue_{std::ref(workQueue)}
{
    ASSERT(handler_ != nullptr, "Cache sharing handler must not be null");
}

Response
CacheSharingServerHandler::operator()(
    Request const& request,
    ConnectionMetadata&,
    SubscriptionContextPtr,
    boost::asio::yield_context yield
)
{
    auto const authorization = request.headerValue(http::field::authorization);
    if (not authorization.has_value())
        return makeErrorResponse(http::status::unauthorized, request);

    auto const token = parseAuthorizationHeader(*authorization);
    if (not token.has_value())
        return makeErrorResponse(token.error(), request);

    if (auto const authorized = handler_->authorize(*token); not authorized.has_value())
        return makeErrorResponse(authorized.error(), request);

    auto const target = request.target();
    ASSERT(target.has_value(), "Got not a http request in Get");
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    auto const parsedTarget = parseCacheRequestTarget(*target);
    if (not parsedTarget.has_value())
        return makeErrorResponse(parsedTarget.error(), request);
    auto const& after = *parsedTarget;

    std::optional<std::expected<std::string, CacheSharingError>> chunk;
    util::CoroutineGroup coroutineGroup{yield, 1};
    auto const onTaskComplete = coroutineGroup.registerForeign(yield);
    ASSERT(onTaskComplete.has_value(), "Coroutine group can't be full");

    bool const postSuccessful = workQueue_.get().postCoro(
        [this, &after, &chunk, &onTaskComplete = *onTaskComplete](  // NOLINT(bugprone-unchecked-optional-access)
            boost::asio::yield_context
        ) mutable {
            chunk = handler_->makeChunk(after);
            // notify the coroutine group that the foreign task is done
            onTaskComplete();
        },
        /* isWhiteListed= */ false
    );

    if (not postSuccessful) {
        // The task will never run: complete it here, otherwise the group asserts when destroyed
        (*onTaskComplete)();  // NOLINT(bugprone-unchecked-optional-access)
        coroutineGroup.asyncWait(yield);
        return makeErrorResponse(http::status::service_unavailable, request, "Server is too busy");
    }

    // Put the coroutine to sleep until the foreign task is done
    coroutineGroup.asyncWait(yield);
    ASSERT(chunk.has_value(), "Woke up coroutine without setting chunk");
    auto result = *std::move(chunk);  // NOLINT(bugprone-unchecked-optional-access)

    if (not result.has_value())
        return makeErrorResponse(result.error(), request);

    return Response{
        makeHttpResponse(http::status::ok, *std::move(result), kOctetStream, request), request
    };
}

}  // namespace web::ng
