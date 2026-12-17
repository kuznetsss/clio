#pragma once

#include <boost/asio/ip/address.hpp>
#include <boost/json/conversion.hpp>
#include <boost/json/value.hpp>

#include <cstdint>
#include <string>

namespace cluster {

/**
 * @brief Where and how other nodes can load the ledger cache from a node.
 */
struct CacheSource {
    boost::asio::ip::address ipAddress;  ///< The IP address other nodes connect to
    std::uint16_t port;                  ///< The port other nodes connect to
    bool sslRequired;                    ///< Whether other nodes must connect over SSL/TLS
    /// The bearer token other nodes send in the `Authorization` header; generated per node start
    std::string token;

    bool
    operator==(CacheSource const&) const = default;
};

/**
 * @brief Convert a CacheSource to a JSON object.
 *
 * @param jv The JSON value to populate
 * @param source The cache source to convert
 */
void
tag_invoke(boost::json::value_from_tag, boost::json::value& jv, CacheSource const& source);

/**
 * @brief Convert a JSON object to a CacheSource.
 *
 * All fields are required.
 *
 * @param jv The JSON value to convert
 * @return The converted CacheSource
 * @throws std::runtime_error or boost::system::system_error if a field is missing or mistyped, the
 * IP address is invalid, the port is outside of [1, 65535] or the token is empty
 */
CacheSource
tag_invoke(boost::json::value_to_tag<CacheSource>, boost::json::value const& jv);

}  // namespace cluster
