#include "web/CacheSharingServerHandler.hpp"

#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "rpc/WorkQueue.hpp"
#include "util/Assert.hpp"

#include <boost/beast/http/verb.hpp>

#include <functional>
#include <memory>
#include <string_view>
#include <utility>

namespace http = boost::beast::http;

namespace web {

namespace {

constexpr std::string_view kCachePath = "/v2/cache";

}  // namespace

CacheSharingServerHandler::CacheSharingServerHandler(
    std::shared_ptr<data::cache::CacheSharingHandlerInterface const> handler,
    rpc::WorkQueue& workQueue
)
    : handler_{std::move(handler)}, workQueue_{std::ref(workQueue)}
{
    ASSERT(handler_ != nullptr, "Cache sharing handler must not be null");
}

bool
CacheSharingServerHandler::shouldHandle(http::request<http::string_body> const& request)
{
    if (request.method() != http::verb::get)
        return false;

    std::string_view const target = request.target();
    return target.substr(0, target.find('?')) == kCachePath;
}

}  // namespace web
