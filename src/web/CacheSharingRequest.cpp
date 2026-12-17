#include "web/CacheSharingRequest.hpp"

#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "util/build/Build.hpp"

#include <boost/beast/http/field.hpp>
#include <boost/beast/http/message.hpp>
#include <boost/beast/http/status.hpp>
#include <xrpl/basics/base_uint.h>

#include <algorithm>
#include <cctype>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace http = boost::beast::http;

namespace web {

namespace {

using CacheSharingError = data::cache::CacheSharingHandlerInterface::Error;

constexpr std::string_view kBearerScheme = "Bearer";
constexpr std::string_view kFromParameter = "from=";
constexpr std::string_view kTextPlain = "text/plain";
constexpr std::string_view kOctetStream = "application/octet-stream";

[[nodiscard]] bool
equalsIgnoreCase(std::string_view lhs, std::string_view rhs)
{
    return std::ranges::equal(lhs, rhs, [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
            std::tolower(static_cast<unsigned char>(b));
    });
}

[[nodiscard]] http::response<http::string_body>
makeResponse(
    http::status status,
    std::string body,
    std::string_view contentType,
    unsigned int httpVersion,
    bool keepAlive
)
{
    http::response<http::string_body> response{status, httpVersion, std::move(body)};
    response.set(http::field::server, "clio-server-" + util::build::getClioVersionString());
    response.set(http::field::content_type, contentType);
    response.keep_alive(keepAlive);
    response.prepare_payload();
    return response;
}

}  // namespace

std::expected<std::string_view, http::status>
parseAuthorizationHeader(std::string_view headerValue)
{
    if (headerValue.size() <= kBearerScheme.size() or
        not equalsIgnoreCase(headerValue.substr(0, kBearerScheme.size()), kBearerScheme))
        return std::unexpected{http::status::unauthorized};

    auto const rest = headerValue.substr(kBearerScheme.size());
    if (rest.front() != ' ')
        return std::unexpected{http::status::unauthorized};

    auto const tokenStart = rest.find_first_not_of(' ');
    if (tokenStart == std::string_view::npos)
        return std::unexpected{http::status::unauthorized};

    auto const token = rest.substr(tokenStart);
    if (token.find_first_of(" \t") != std::string_view::npos)
        return std::unexpected{http::status::unauthorized};

    return token;
}

std::expected<std::optional<xrpl::uint256>, http::status>
parseCacheRequestTarget(std::string_view target)
{
    auto const queryStart = target.find('?');
    if (queryStart == std::string_view::npos)
        return std::nullopt;

    auto const query = target.substr(queryStart + 1);
    if (query.empty())
        return std::nullopt;

    if (not query.starts_with(kFromParameter))
        return std::unexpected{http::status::bad_request};

    // parseHex accepts "0" as zero, so the length is checked separately. This also rejects a
    // repeated parameter or a trailing '&' after the value.
    auto const value = query.substr(kFromParameter.size());
    if (value.size() != xrpl::uint256::size() * 2)
        return std::unexpected{http::status::bad_request};

    xrpl::uint256 key;
    if (not key.parseHex(value))
        return std::unexpected{http::status::bad_request};

    return key;
}

std::expected<std::optional<xrpl::uint256>, http::response<http::string_body>>
checkCacheRequest(
    http::request<http::string_body> const& request,
    data::cache::CacheSharingHandlerInterface const& handler
)
{
    auto const version = request.version();
    auto const keepAlive = request.keep_alive();

    auto const authorization = request.find(http::field::authorization);
    if (authorization == request.end()) {
        return std::unexpected{
            makeCacheErrorResponse(http::status::unauthorized, version, keepAlive)
        };
    }

    auto const token = parseAuthorizationHeader(authorization->value());
    if (not token.has_value())
        return std::unexpected{makeCacheErrorResponse(token.error(), version, keepAlive)};

    if (auto const authorized = handler.authorize(*token); not authorized.has_value())
        return std::unexpected{makeCacheErrorResponse(authorized.error(), version, keepAlive)};

    auto after = parseCacheRequestTarget(request.target());
    if (not after.has_value())
        return std::unexpected{makeCacheErrorResponse(after.error(), version, keepAlive)};

    return *std::move(after);
}

http::response<http::string_body>
makeCacheErrorResponse(
    http::status status,
    unsigned int httpVersion,
    bool keepAlive,
    std::string_view message
)
{
    auto const reason = http::obsolete_reason(status);
    auto body = message.empty() ? std::string{reason.data(), reason.size()} : std::string{message};
    auto response = makeResponse(status, std::move(body), kTextPlain, httpVersion, keepAlive);
    if (status == http::status::unauthorized)
        response.set(http::field::www_authenticate, "Bearer");
    return response;
}

http::response<http::string_body>
makeCacheErrorResponse(CacheSharingError error, unsigned int httpVersion, bool keepAlive)
{
    switch (error) {
        case CacheSharingError::BadToken:
            return makeCacheErrorResponse(http::status::unauthorized, httpVersion, keepAlive);
        case CacheSharingError::Unavailable:
            return makeCacheErrorResponse(
                http::status::service_unavailable, httpVersion, keepAlive, "Cache is not available"
            );
        case CacheSharingError::Busy:
            return makeCacheBusyResponse(httpVersion, keepAlive);
    }
    std::unreachable();
}

http::response<http::string_body>
makeCacheBusyResponse(unsigned int httpVersion, bool keepAlive)
{
    return makeCacheErrorResponse(
        http::status::service_unavailable, httpVersion, keepAlive, "Server is too busy"
    );
}

http::response<http::string_body>
makeCacheChunkResponse(std::string chunk, unsigned int httpVersion, bool keepAlive)
{
    return makeResponse(http::status::ok, std::move(chunk), kOctetStream, httpVersion, keepAlive);
}

}  // namespace web
