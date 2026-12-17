#pragma once

#include "data/cache/CacheSharingHandlerInterface.hpp"

#include <boost/beast/http/message.hpp>
#include <boost/beast/http/status.hpp>
#include <boost/beast/http/string_body.hpp>
#include <xrpl/basics/base_uint.h>

#include <expected>
#include <optional>
#include <string>
#include <string_view>

/**
 * @file
 * @brief Parsing of a request for a chunk of the ledger cache (GET /v2/cache) and making of the
 * responses to it.
 *
 * Shared by the web servers; these functions don't depend on any of them.
 *
 * The responses are complete: they have the @c Server header, the HTTP version and keep-alive
 * semantics of the request and a prepared payload.
 */

namespace web {

/**
 * @brief Extract the token from the value of the @c Authorization header of a request.
 *
 * The value must be @c Bearer, one or more spaces and the token (RFC 6750). The scheme is matched
 * case-insensitively (RFC 7235). The token must be non-empty and must not contain spaces or tabs;
 * the value is not trimmed, so leading or trailing whitespace is rejected.
 *
 * @param headerValue The value of the @c Authorization header
 * @return The token, a view into @p headerValue; status::unauthorized if the value is malformed
 */
[[nodiscard]] std::expected<std::string_view, boost::beast::http::status>
parseAuthorizationHeader(std::string_view headerValue);

/**
 * @brief Extract the key to start after from the target of a request.
 *
 * The query string is everything after the first @c ? of @p target; the path before it is
 * ignored. The rules are strict:
 * - no query string or an empty one: start from the beginning of the cache;
 * - exactly one parameter @c from whose value is a uint256 as 64 hex digits (lowercase or
 *   uppercase): start after that key;
 * - anything else (another parameter, @c from repeated or empty, a value of the wrong length or
 *   with characters that are not hex digits, a trailing @c &): the request is malformed.
 *
 * No percent-decoding is done: a hex key never needs it, so a @c % makes the value invalid.
 *
 * @param target The request target, e.g. @c /v2/cache?from=<64 hex digits>
 * @return The key to start after or nullopt to start from the beginning; status::bad_request if
 * the query string is malformed
 */
[[nodiscard]] std::expected<std::optional<xrpl::uint256>, boost::beast::http::status>
parseCacheRequestTarget(std::string_view target);

/**
 * @brief Check a request for the cache before any work is posted for it.
 *
 * The checks, in this order:
 * - the @c Authorization header is present and well-formed (@ref parseAuthorizationHeader), and
 *   @p handler accepts its token: 401 Unauthorized otherwise;
 * - the query string is well-formed (@ref parseCacheRequestTarget): 400 Bad Request otherwise.
 *
 * @param request The request
 * @param handler The transport-agnostic logic of serving the cache; checks the token
 * @return The key to start after or nullopt to start from the beginning; the error response, made
 * by
 * @ref makeCacheErrorResponse, if the request is rejected
 */
[[nodiscard]] std::expected<
    std::optional<xrpl::uint256>,
    boost::beast::http::response<boost::beast::http::string_body>>
checkCacheRequest(
    boost::beast::http::request<boost::beast::http::string_body> const& request,
    data::cache::CacheSharingHandlerInterface const& handler
);

/**
 * @brief Make a plain-text error response to a request for the cache.
 *
 * A 401 Unauthorized response also gets @c WWW-Authenticate: @c Bearer.
 *
 * @param status The status of the response
 * @param httpVersion The HTTP version of the request
 * @param keepAlive Whether the request asked to keep the connection alive
 * @param message The body; the reason phrase of @p status if empty
 * @return The response
 */
[[nodiscard]] boost::beast::http::response<boost::beast::http::string_body>
makeCacheErrorResponse(
    boost::beast::http::status status,
    unsigned int httpVersion,
    bool keepAlive,
    std::string_view message = {}
);

/**
 * @brief Make the error response for an error of the transport-agnostic cache sharing logic.
 *
 * - Error::BadToken: 401 Unauthorized;
 * - Error::Unavailable: 503 Service Unavailable with the body "Cache is not available";
 * - Error::Busy: 503 Service Unavailable with the body "Server is too busy", made by
 *   @ref makeCacheBusyResponse.
 *
 * @param error The error
 * @param httpVersion The HTTP version of the request
 * @param keepAlive Whether the request asked to keep the connection alive
 * @return The response, made by @ref makeCacheErrorResponse
 */
[[nodiscard]] boost::beast::http::response<boost::beast::http::string_body>
makeCacheErrorResponse(
    data::cache::CacheSharingHandlerInterface::Error error,
    unsigned int httpVersion,
    bool keepAlive
);

/**
 * @brief Make the response for a request for the cache that can't be served because the server is
 * busy: all slots for in-flight requests are taken or the work queue rejected the job.
 *
 * @param httpVersion The HTTP version of the request
 * @param keepAlive Whether the request asked to keep the connection alive
 * @return 503 Service Unavailable with the body "Server is too busy", made by
 * @ref makeCacheErrorResponse
 */
[[nodiscard]] boost::beast::http::response<boost::beast::http::string_body>
makeCacheBusyResponse(unsigned int httpVersion, bool keepAlive);

/**
 * @brief Make the successful response with a chunk of the cache.
 *
 * @param chunk The chunk encoded as a network message; binary data
 * @param httpVersion The HTTP version of the request
 * @param keepAlive Whether the request asked to keep the connection alive
 * @return 200 OK with @p chunk as the body and @c Content-Type: @c application/octet-stream
 */
[[nodiscard]] boost::beast::http::response<boost::beast::http::string_body>
makeCacheChunkResponse(std::string chunk, unsigned int httpVersion, bool keepAlive);

}  // namespace web
