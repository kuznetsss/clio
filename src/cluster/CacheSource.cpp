#include "cluster/CacheSource.hpp"

#include <boost/asio/ip/address.hpp>
#include <boost/json/conversion.hpp>
#include <boost/json/object.hpp>
#include <boost/json/value.hpp>

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cluster {

namespace {

struct JsonFields {
    static constexpr std::string_view const kIpAddress = "ip_address";
    static constexpr std::string_view const kPort = "port";
    static constexpr std::string_view const kSslRequired = "ssl_required";
    static constexpr std::string_view const kToken = "token";
};

}  // namespace

void
tag_invoke(boost::json::value_from_tag, boost::json::value& jv, CacheSource const& source)
{
    jv = {
        {JsonFields::kIpAddress, source.ipAddress.to_string()},
        {JsonFields::kPort, static_cast<std::int64_t>(source.port)},
        {JsonFields::kSslRequired, source.sslRequired},
        {JsonFields::kToken, source.token},
    };
}

CacheSource
tag_invoke(boost::json::value_to_tag<CacheSource>, boost::json::value const& jv)
{
    auto const& obj = jv.as_object();

    boost::system::error_code ec;
    auto const ipAddress = boost::asio::ip::make_address(
        std::string_view{obj.at(JsonFields::kIpAddress).as_string()}, ec
    );
    if (ec)
        throw std::runtime_error("Invalid cache source ip_address");

    auto const& portValue = obj.at(JsonFields::kPort);
    if (not portValue.is_int64() and not portValue.is_uint64())
        throw std::runtime_error("Cache source port must be an integer");
    auto const port = portValue.to_number<std::int64_t>();
    if (port < 1 or port > std::numeric_limits<std::uint16_t>::max())
        throw std::runtime_error("Invalid cache source port");

    auto const sslRequired = obj.at(JsonFields::kSslRequired).as_bool();

    auto const& token = obj.at(JsonFields::kToken).as_string();
    if (token.empty())
        throw std::runtime_error("Cache source token must not be empty");

    return CacheSource{
        .ipAddress = ipAddress,
        .port = static_cast<std::uint16_t>(port),
        .sslRequired = sslRequired,
        .token = std::string{token},
    };
}

}  // namespace cluster
