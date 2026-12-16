#include "util/prometheus/Http.hpp"

#include "util/prometheus/Prometheus.hpp"

#include <boost/beast/http/field.hpp>
#include <boost/beast/http/message.hpp>
#include <boost/beast/http/status.hpp>
#include <boost/beast/http/string_body.hpp>
#include <boost/beast/http/verb.hpp>

#include <optional>
#include <string_view>

namespace util::prometheus {

namespace http = boost::beast::http;

namespace {

constexpr std::string_view kMetricsPath = "/metrics";

/**
 * @brief Whether the request targets the metrics path, with or without a query string.
 *
 * Matching on the path only keeps this consistent with web::ng routing, which strips the query
 * string before dispatching to the metrics handler.
 */
bool
isPrometheusRequest(http::request<http::string_body> const& req)
{
    auto const target = req.target();
    return req.method() == http::verb::get && target.substr(0, target.find('?')) == kMetricsPath;
}

}  // namespace

std::optional<http::response<http::string_body>>
handlePrometheusRequest(
    boost::beast::http::request<boost::beast::http::string_body> const& req,
    bool isAdmin
)
{
    bool const prometheusRequest = isPrometheusRequest(req);

    if (!prometheusRequest)
        return std::nullopt;

    if (req.target() != kMetricsPath) {
        return http::response<http::string_body>(
            http::status::bad_request, req.version(), "Invalid params: metrics take no parameters"
        );
    }

    if (!isAdmin) {
        return http::response<http::string_body>(
            http::status::unauthorized, req.version(), "Only admin is allowed to collect metrics"
        );
    }

    if (not PrometheusService::isEnabled()) {
        return http::response<http::string_body>(
            http::status::forbidden, req.version(), "Prometheus is disabled in clio config"
        );
    }

    auto response = http::response<http::string_body>(http::status::ok, req.version());

    response.set(http::field::content_type, "text/plain; version=0.0.4");

    response.body() = PrometheusService::collectMetrics();

    if (PrometheusService::compressReplyEnabled())
        response.set(http::field::content_encoding, "gzip");

    return response;
}

}  // namespace util::prometheus
