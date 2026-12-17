#pragma once

#include <boost/beast/http/status.hpp>
#include <xrpl/basics/base_uint.h>

#include <expected>
#include <optional>
#include <string_view>

/**
 * @file
 * @brief Parsing of a request for a chunk of the ledger cache (GET /v2/cache).
 *
 * Shared by the web servers; these functions don't depend on any of them.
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

}  // namespace web
