#pragma once

#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "rpc/WorkQueue.hpp"
#include "web/SubscriptionContextInterface.hpp"
#include "web/ng/Connection.hpp"
#include "web/ng/Request.hpp"
#include "web/ng/Response.hpp"

#include <boost/asio/spawn.hpp>

#include <functional>
#include <memory>

namespace web::ng {

/**
 * @brief A function object that serves the ledger cache to other Clio nodes (GET /v2/cache).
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
 * The chunk is made on the work queue because copying it out of the cache and encoding it is
 * expensive.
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
     * @brief Handle a request for a chunk of the cache.
     *
     * @param request The request to handle; must be an HTTP request
     * @param yield The yield context
     * @return The response to the request
     */
    Response
    operator()(
        Request const& request,
        ConnectionMetadata&,
        SubscriptionContextPtr,
        boost::asio::yield_context yield
    );
};

}  // namespace web::ng
