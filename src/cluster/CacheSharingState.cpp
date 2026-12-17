#include "cluster/CacheSharingState.hpp"

#include "cluster/CacheSource.hpp"
#include "cluster/impl/AdvertisedIp.hpp"
#include "cluster/impl/Token.hpp"
#include "etl/WriterState.hpp"
#include "util/Assert.hpp"
#include "util/config/ConfigDefinition.hpp"
#include "util/log/Logger.hpp"

#include <fmt/format.h>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace cluster {

CacheSharingState::CacheSharingState(
    Mode mode,
    std::optional<CacheSource> advertised,
    std::unique_ptr<etl::WriterStateViewInterface const> writerState
)
    : mode_(mode), advertised_(std::move(advertised)), writerState_(std::move(writerState))
{
    ASSERT(writerState_ != nullptr, "Writer state must not be null");
    ASSERT(
        (mode_ == Mode::Never) == (not advertised_.has_value()),
        "Advertised cache source must be set if and only if cache sharing mode is not Never"
    );
}

bool
CacheSharingState::isServing() const
{
    auto const modeAllows = [this] {
        switch (mode_) {
            case Mode::Never:
                return false;
            case Mode::Always:
                return true;
            case Mode::WhenNotWriting:
                return not writerState_->isWriting();
        }
        return false;
    }();

    return modeAllows and writerState_->isCacheFull() and not writerState_->isCacheDisabled();
}

std::optional<CacheSource>
CacheSharingState::dump() const
{
    if (isServing())
        return advertised_;
    return std::nullopt;
}

bool
CacheSharingState::isTokenValid(std::string_view token) const
{
    if (not advertised_.has_value())
        return false;

    return impl::tokensEqual(advertised_->token, token);
}

std::expected<CacheSharingState, std::string>
CacheSharingState::make(
    util::config::ClioConfigDefinition const& config,
    std::unique_ptr<etl::WriterStateViewInterface const> writerState
)
{
    auto const mode = parseMode(config.get<std::string>("cache.share.mode"));
    if (not mode.has_value())
        return std::unexpected{mode.error()};

    auto advertised = makeAdvertisedSource(config, *mode);
    if (not advertised.has_value())
        return std::unexpected{std::move(advertised).error()};

    if (auto const& source = advertised.value(); source.has_value()) {
        util::Logger const log{"ClusterCommunication"};
        LOG(log.info()) << "Cache sharing is enabled, advertised cache source: "
                        << source->ipAddress.to_string() << ":" << source->port
                        << ", SSL required: " << (source->sslRequired ? "true" : "false");
    }

    return CacheSharingState{*mode, std::move(advertised).value(), std::move(writerState)};
}

std::expected<CacheSharingState::Mode, std::string>
CacheSharingState::parseMode(std::string_view mode)
{
    if (mode == "never")
        return Mode::Never;
    if (mode == "always")
        return Mode::Always;
    if (mode == "when_not_writing")
        return Mode::WhenNotWriting;
    return std::unexpected{fmt::format("Invalid cache.share.mode '{}'", mode)};
}

std::expected<std::optional<CacheSource>, std::string>
CacheSharingState::makeAdvertisedSource(util::config::ClioConfigDefinition const& config, Mode mode)
{
    if (mode == Mode::Never)
        return std::nullopt;

    auto const sslRequired = config.get<bool>("cache.share.require_ssl");
    if (sslRequired and
        (not config.getValueView("ssl_cert_file").hasValue() or
         not config.getValueView("ssl_key_file").hasValue())) {
        return std::unexpected{
            "cache.share.require_ssl is true but ssl_cert_file or ssl_key_file is not set"
        };
    }

    auto ipAddress = impl::resolveAdvertisedIp(
        config.maybeValue<std::string>("cache.share.ip_address"),
        config.maybeValue<std::string>("cache.share.ip_command")
    );
    if (not ipAddress.has_value()) {
        return std::unexpected{
            fmt::format("Failed to resolve cache sharing address: {}", ipAddress.error())
        };
    }

    auto token = impl::generateToken();
    if (not token.has_value())
        return std::unexpected{std::move(token).error()};

    return CacheSource{
        .ipAddress = *ipAddress,
        .port = config.get<std::uint16_t>("server.port"),
        .sslRequired = sslRequired,
        .token = std::move(token).value(),
    };
}

}  // namespace cluster
