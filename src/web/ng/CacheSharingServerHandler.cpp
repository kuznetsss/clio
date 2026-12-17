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
#include <boost/beast/http/message.hpp>

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace http = boost::beast::http;

namespace web::ng {

namespace {

using CacheSharingError = data::cache::CacheSharingHandlerInterface::Error;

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
    auto const maybeHttpRequest = request.asHttpRequest();
    ASSERT(maybeHttpRequest.has_value(), "Got not a http request in Get");
    auto const& httpRequest =
        maybeHttpRequest->get();  // NOLINT(bugprone-unchecked-optional-access)
    auto const version = httpRequest.version();
    auto const keepAlive = httpRequest.keep_alive();
    auto const respond = [&request](http::response<http::string_body> response) {
        return Response{std::move(response), request};
    };

    auto const checked = checkCacheRequest(httpRequest, *handler_);
    if (not checked.has_value())
        return respond(checked.error());
    auto const& after = *checked;

    // Held until the job ends: the handler returns only after the job is done or rejected
    auto const slot = handler_->tryAcquireSlot();
    if (not slot.has_value())
        return respond(makeCacheErrorResponse(slot.error(), version, keepAlive));

    std::optional<std::expected<std::string, CacheSharingError>> chunk;
    util::CoroutineGroup coroutineGroup{yield, 1};
    auto const onTaskComplete = coroutineGroup.registerForeign(yield);
    ASSERT(onTaskComplete.has_value(), "Coroutine group can't be full");

    bool const postSuccessful = workQueue_.get().postCoro(
        [this, &slot = *slot, &after, &chunk, &onTaskComplete = *onTaskComplete](  // NOLINT(bugprone-unchecked-optional-access)
            boost::asio::yield_context
        ) mutable {
            chunk = handler_->makeChunk(slot, after);
            // notify the coroutine group that the foreign task is done
            onTaskComplete();
        },
        /* isWhiteListed= */ false
    );

    if (not postSuccessful) {
        // The task will never run: complete it here, otherwise the group asserts when destroyed
        (*onTaskComplete)();  // NOLINT(bugprone-unchecked-optional-access)
        coroutineGroup.asyncWait(yield);
        return respond(makeCacheBusyResponse(version, keepAlive));
    }

    // Put the coroutine to sleep until the foreign task is done
    coroutineGroup.asyncWait(yield);
    ASSERT(chunk.has_value(), "Woke up coroutine without setting chunk");
    auto result = *std::move(chunk);  // NOLINT(bugprone-unchecked-optional-access)

    if (not result.has_value())
        return respond(makeCacheErrorResponse(result.error(), version, keepAlive));

    return respond(makeCacheChunkResponse(*std::move(result), version, keepAlive));
}

}  // namespace web::ng
