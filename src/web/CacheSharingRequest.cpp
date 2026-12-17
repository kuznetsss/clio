#include "web/CacheSharingRequest.hpp"

#include <boost/beast/http/status.hpp>
#include <xrpl/basics/base_uint.h>

#include <algorithm>
#include <cctype>
#include <expected>
#include <optional>
#include <string_view>

namespace web {

namespace {

constexpr std::string_view kBearerScheme = "Bearer";
constexpr std::string_view kFromParameter = "from=";

[[nodiscard]] bool
equalsIgnoreCase(std::string_view lhs, std::string_view rhs)
{
    return std::ranges::equal(lhs, rhs, [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
            std::tolower(static_cast<unsigned char>(b));
    });
}

}  // namespace

std::expected<std::string_view, boost::beast::http::status>
parseAuthorizationHeader(std::string_view headerValue)
{
    if (headerValue.size() <= kBearerScheme.size() or
        not equalsIgnoreCase(headerValue.substr(0, kBearerScheme.size()), kBearerScheme))
        return std::unexpected{boost::beast::http::status::unauthorized};

    auto const rest = headerValue.substr(kBearerScheme.size());
    if (rest.front() != ' ')
        return std::unexpected{boost::beast::http::status::unauthorized};

    auto const tokenStart = rest.find_first_not_of(' ');
    if (tokenStart == std::string_view::npos)
        return std::unexpected{boost::beast::http::status::unauthorized};

    auto const token = rest.substr(tokenStart);
    if (token.find_first_of(" \t") != std::string_view::npos)
        return std::unexpected{boost::beast::http::status::unauthorized};

    return token;
}

std::expected<std::optional<xrpl::uint256>, boost::beast::http::status>
parseCacheRequestTarget(std::string_view target)
{
    auto const queryStart = target.find('?');
    if (queryStart == std::string_view::npos)
        return std::nullopt;

    auto const query = target.substr(queryStart + 1);
    if (query.empty())
        return std::nullopt;

    if (not query.starts_with(kFromParameter))
        return std::unexpected{boost::beast::http::status::bad_request};

    // parseHex accepts "0" as zero, so the length is checked separately. This also rejects a
    // repeated parameter or a trailing '&' after the value.
    auto const value = query.substr(kFromParameter.size());
    if (value.size() != xrpl::uint256::size() * 2)
        return std::unexpected{boost::beast::http::status::bad_request};

    xrpl::uint256 key;
    if (not key.parseHex(value))
        return std::unexpected{boost::beast::http::status::bad_request};

    return key;
}

}  // namespace web
