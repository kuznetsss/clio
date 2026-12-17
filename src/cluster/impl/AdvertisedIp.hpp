#pragma once

#include <boost/asio/ip/address.hpp>

#include <chrono>
#include <expected>
#include <optional>
#include <string>

namespace cluster::impl {

/**
 * @brief The default timeout for the command from `cache.share.ip_command`.
 */
static constexpr std::chrono::steady_clock::duration kIpCommandTimeout = std::chrono::seconds{5};

/**
 * @brief Resolve the IP address a node advertises to other nodes as its cache source address.
 *
 * Exactly one of the arguments must be set. A static address is parsed directly. A command is run
 * with `/bin/sh -c`; its output, with surrounding whitespace trimmed, must be an IPv4 or IPv6
 * address. Hostnames are not accepted in either case.
 *
 * @param ipAddress The value of `cache.share.ip_address`
 * @param ipCommand The value of `cache.share.ip_command`
 * @param timeout The maximum time to wait for the command
 * @return The resolved address, or an error message
 */
[[nodiscard]] std::expected<boost::asio::ip::address, std::string>
resolveAdvertisedIp(
    std::optional<std::string> const& ipAddress,
    std::optional<std::string> const& ipCommand,
    std::chrono::steady_clock::duration timeout = kIpCommandTimeout
);

}  // namespace cluster::impl
