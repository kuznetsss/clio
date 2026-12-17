#include "cluster/impl/AdvertisedIp.hpp"

#include "cluster/impl/ShellCommand.hpp"

#include <boost/algorithm/string/trim.hpp>
#include <boost/asio/ip/address.hpp>
#include <fmt/format.h>

#include <chrono>
#include <expected>
#include <optional>
#include <string>

namespace cluster::impl {

namespace {

std::optional<boost::asio::ip::address>
parseIp(std::string const& str)
{
    boost::system::error_code ec;
    auto address = boost::asio::ip::make_address(str, ec);
    if (ec)
        return std::nullopt;
    return address;
}

}  // namespace

std::expected<boost::asio::ip::address, std::string>
resolveAdvertisedIp(
    std::optional<std::string> const& ipAddress,
    std::optional<std::string> const& ipCommand,
    std::chrono::steady_clock::duration timeout
)
{
    if (ipAddress.has_value() and ipCommand.has_value()) {
        return std::unexpected{
            "Only one of cache.share.ip_address and cache.share.ip_command can be set"
        };
    }

    if (ipAddress.has_value()) {
        if (auto const address = parseIp(*ipAddress); address.has_value())
            return *address;
        return std::unexpected{fmt::format(
            "cache.share.ip_address '{}' is not a valid IPv4 or IPv6 address", *ipAddress
        )};
    }

    if (ipCommand.has_value()) {
        auto const output = runShellCommand(*ipCommand, timeout);
        if (not output.has_value()) {
            return std::unexpected{
                fmt::format("cache.share.ip_command failed: {}", output.error())
            };
        }

        auto const trimmed = boost::algorithm::trim_copy(*output);
        if (auto const address = parseIp(trimmed); address.has_value())
            return *address;
        return std::unexpected{fmt::format(
            "Output of cache.share.ip_command '{}' is not a valid IPv4 or IPv6 address", trimmed
        )};
    }

    return std::unexpected{"One of cache.share.ip_address or cache.share.ip_command must be set"};
}

}  // namespace cluster::impl
