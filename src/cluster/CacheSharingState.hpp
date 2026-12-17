#pragma once

#include "cluster/CacheSource.hpp"
#include "etl/WriterState.hpp"

#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace util::config {
class ClioConfigDefinition;
}  // namespace util::config

namespace cluster {

/**
 * @brief Whether this node is eligible to share its ledger cache with other nodes.
 *
 * This is the single source of the "eligible to share the cache" decision. It is used both for
 * advertising this node as a cache source to the cluster (@ref dump) and for serving the cache to
 * other nodes (@ref isServing and @ref isTokenValid).
 *
 * The node is eligible when the configured mode allows it, the ledger cache is full and the cache
 * is not disabled.
 *
 * @note Thread safe: members are const after construction and the writer state view queries only
 * read atomic values, so the methods can be called from any thread without locking.
 */
class CacheSharingState {
public:
    /**
     * @brief When this node shares its ledger cache, from `cache.share.mode`.
     */
    enum class Mode {
        Never,           ///< Never share the cache
        Always,          ///< Share the cache whenever it is full
        WhenNotWriting,  ///< Share the cache whenever it is full and this node is not the writer
    };

private:
    Mode mode_;
    std::optional<CacheSource> advertised_;
    std::unique_ptr<etl::WriterStateViewInterface const> writerState_;

public:
    /**
     * @brief Construct a CacheSharingState.
     *
     * @note It is a programming error (checked with ASSERT) to pass an @p advertised source with
     * Mode::Never, to pass no @p advertised source with any other mode, or to pass a null
     * @p writerState.
     *
     * @param mode When this node shares its ledger cache
     * @param advertised The cache source to advertise; must be std::nullopt if and only if @p mode
     * is Mode::Never
     * @param writerState Read-only view of the writer state, used to check eligibility
     */
    CacheSharingState(
        Mode mode,
        std::optional<CacheSource> advertised,
        std::unique_ptr<etl::WriterStateViewInterface const> writerState
    );

    /**
     * @brief Create a CacheSharingState from the `cache.share` config section.
     *
     * Unless `cache.share.mode` is `never`, this also checks the SSL settings, resolves the
     * advertised address (which may run `cache.share.ip_command`), generates a new random token and
     * logs the advertised address; see makeAdvertisedSource().
     *
     * @param config The application configuration
     * @param writerState Read-only view of the writer state, used to check eligibility
     * @return The cache sharing state, or an error message if the config is invalid or the address
     * can't be resolved
     */
    [[nodiscard]] static std::expected<CacheSharingState, std::string>
    make(
        util::config::ClioConfigDefinition const& config,
        std::unique_ptr<etl::WriterStateViewInterface const> writerState
    );

    /**
     * @brief Parse the value of `cache.share.mode`.
     *
     * @param mode The config value: `never`, `always` or `when_not_writing`
     * @return The mode, or an error message for any other value
     */
    [[nodiscard]] static std::expected<Mode, std::string>
    parseMode(std::string_view mode);

    /**
     * @brief Whether this node currently shares its ledger cache.
     *
     * True if the mode allows sharing (Mode::Always, or Mode::WhenNotWriting while this node is not
     * writing), the cache is full and the cache is not disabled. With Mode::Never no writer state
     * query is made.
     *
     * @return true if this node shares its ledger cache, false otherwise
     */
    [[nodiscard]] bool
    isServing() const;

    /**
     * @brief Get the cache source to advertise to the cluster.
     *
     * @return The advertised cache source if @ref isServing is true, std::nullopt otherwise
     */
    [[nodiscard]] std::optional<CacheSource>
    dump() const;

    /**
     * @brief Check a token presented by another node against this node's token.
     *
     * The comparison takes constant time for tokens of the expected length.
     *
     * @param token The token to check
     * @return true if this node has an advertised cache source and @p token equals its token,
     * false otherwise (including an empty @p token)
     */
    [[nodiscard]] bool
    isTokenValid(std::string_view token) const;

private:
    /**
     * @brief Build the cache source this node advertises, from the config.
     *
     * With Mode::Never nothing is read and std::nullopt is returned. Otherwise:
     * - if `cache.share.require_ssl` is set, both `ssl_cert_file` and `ssl_key_file` must be set
     *   (only their presence is checked);
     * - the address is resolved from `cache.share.ip_address` or `cache.share.ip_command`;
     * - the port is `server.port`;
     * - a new random token is generated.
     *
     * @param config The application configuration
     * @param mode The cache sharing mode
     * @return The cache source to advertise (std::nullopt for Mode::Never), or an error message
     */
    [[nodiscard]] static std::expected<std::optional<CacheSource>, std::string>
    makeAdvertisedSource(util::config::ClioConfigDefinition const& config, Mode mode);
};

}  // namespace cluster
