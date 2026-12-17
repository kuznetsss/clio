#pragma once

#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "data/cache/CacheSharingSlot.hpp"
#include "rpc/WorkQueue.hpp"
#include "web/CacheSharingRequest.hpp"

#include <boost/asio/spawn.hpp>
#include <boost/beast/http/message.hpp>
#include <boost/beast/http/string_body.hpp>
#include <xrpl/basics/base_uint.h>

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace web {

/**
 * @brief Serves the ledger cache to other Clio nodes (GET /v2/cache) in the legacy web server.
 *
 * Each request returns one chunk of the cache as a binary network message. The request must carry
 * the token of this node in the @c Authorization header as @c Bearer @c <token> and may carry the
 * key to start after in the query string as @c from=<64 hex digits>.
 *
 * Responses, checked in this order:
 * - 401 Unauthorized if the @c Authorization header is missing or malformed or the token is not
 *   valid;
 * - 400 Bad Request if the query string is malformed;
 * - 503 Service Unavailable if all slots for in-flight requests for the cache are taken, if the
 *   work queue rejects the job or if this node can't share its cache. A request takes a slot once
 *   the checks above pass and holds it until its job ends, including while the job is queued; the
 *   slots are shared by all clients, including whitelisted ones;
 * - 200 OK with the message as the body and @c Content-Type: @c application/octet-stream.
 *
 * The token and the query string are checked on the calling thread. The chunk is made on the work
 * queue because copying it out of the cache and encoding it is expensive; the response is sent
 * from the job.
 */
class CacheSharingServerHandler {
    std::shared_ptr<data::cache::CacheSharingHandlerInterface const> handler_;
    std::reference_wrapper<rpc::WorkQueue> workQueue_;

public:
    /**
     * @brief Construct a CacheSharingServerHandler.
     *
     * @note It is a programming error (checked with ASSERT) to pass a null @p handler.
     *
     * @param handler The transport-agnostic logic of serving the cache
     * @param workQueue The work queue to make the chunks on
     */
    CacheSharingServerHandler(
        std::shared_ptr<data::cache::CacheSharingHandlerInterface const> handler,
        rpc::WorkQueue& workQueue
    );

    /**
     * @brief Check whether a request is a request for the cache.
     *
     * @param request The request
     * @return true if the method is GET and the path (the target up to the first @c ?) is
     * @c /v2/cache; false otherwise
     */
    [[nodiscard]] static bool
    shouldHandle(boost::beast::http::request<boost::beast::http::string_body> const& request);

    /**
     * @brief Handle a request for a chunk of the cache.
     *
     * The response is sent with @c session->sendHttpResponse, either from the calling thread if
     * the request is rejected before any work is posted or from the job on the work queue.
     *
     * @tparam Session The type of the session; must have
     * @c sendHttpResponse(http::response<http::string_body>)
     * @param request The request to handle; @ref shouldHandle must be true for it
     * @param session The session to send the response to; kept alive until the response is sent
     */
    template <typename Session>
    void
    handle(
        boost::beast::http::request<boost::beast::http::string_body> const& request,
        std::shared_ptr<Session> session
    ) const
    {
        auto const version = request.version();
        auto const keepAlive = request.keep_alive();

        auto after = checkCacheRequest(request, *handler_);
        if (not after.has_value()) {
            session->sendHttpResponse(std::move(after).error());
            return;
        }

        auto slot = handler_->tryAcquireSlot();
        if (not slot.has_value()) {
            session->sendHttpResponse(makeCacheErrorResponse(slot.error(), version, keepAlive));
            return;
        }

        // The job owns the slot, so it is held until the job ends. The job must be copyable, hence
        // the shared_ptr. If the queue rejects the job, the job is destroyed by the end of the
        // postCoro statement and frees the slot before the busy response is sent.
        bool const postSuccessful = workQueue_.get().postCoro(
            [handler = handler_,
             session,
             after = *after,
             version,
             keepAlive,
             slot = std::make_shared<data::cache::CacheSharingSlot>(*std::move(slot))](
                boost::asio::yield_context
            ) {
                auto chunk = handler->makeChunk(*slot, after);
                if (not chunk.has_value()) {
                    session->sendHttpResponse(
                        makeCacheErrorResponse(chunk.error(), version, keepAlive)
                    );
                    return;
                }
                session->sendHttpResponse(
                    makeCacheChunkResponse(*std::move(chunk), version, keepAlive)
                );
            },
            /* isWhiteListed= */ false
        );

        if (not postSuccessful)
            session->sendHttpResponse(makeCacheBusyResponse(version, keepAlive));
    }
};

}  // namespace web
