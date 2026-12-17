#include "cluster/CacheSharingState.hpp"
#include "cluster/CacheSource.hpp"
#include "util/MockAssert.hpp"
#include "util/MockWriterState.hpp"
#include "util/NameGenerator.hpp"
#include "util/config/ConfigDefinition.hpp"
#include "util/config/ConfigFileJson.hpp"

#include <boost/asio/ip/address.hpp>
#include <boost/json/object.hpp>
#include <boost/json/parse.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

using namespace cluster;
using Mode = CacheSharingState::Mode;

namespace {

std::string const kToken(64, 'a');

CacheSource
makeSource()
{
    return CacheSource{
        .ipAddress = boost::asio::ip::make_address("10.0.0.1"),
        .port = 51233,
        .sslRequired = false,
        .token = kToken,
    };
}

}  // namespace

struct CacheSharingStateTest : testing::Test {
    std::unique_ptr<MockWriterState> writerState = std::make_unique<MockWriterState>();
};

TEST_F(CacheSharingStateTest, NeverDoesNotQueryWriterState)
{
    CacheSharingState const state{Mode::Never, std::nullopt, std::move(writerState)};

    EXPECT_FALSE(state.isServing());
    EXPECT_EQ(state.dump(), std::nullopt);
}

struct CacheSharingStateEligibilityTestBundle {
    std::string testName;
    Mode mode;
    bool isWriting;
    bool isCacheFull;
    bool isCacheDisabled;
    bool expectedServing;
};

struct CacheSharingStateEligibilityTest
    : testing::TestWithParam<CacheSharingStateEligibilityTestBundle> {
    std::unique_ptr<NiceMockWriterState> writerState = std::make_unique<NiceMockWriterState>();
    NiceMockWriterState& writerStateRef = *writerState;
};

INSTANTIATE_TEST_SUITE_P(
    AllStates,
    CacheSharingStateEligibilityTest,
    testing::Values(
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_NotWriting_Full_Enabled",
            .mode = Mode::Always,
            .isWriting = false,
            .isCacheFull = true,
            .isCacheDisabled = false,
            .expectedServing = true
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_Writing_Full_Enabled",
            .mode = Mode::Always,
            .isWriting = true,
            .isCacheFull = true,
            .isCacheDisabled = false,
            .expectedServing = true
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_NotWriting_NotFull_Enabled",
            .mode = Mode::Always,
            .isWriting = false,
            .isCacheFull = false,
            .isCacheDisabled = false,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_Writing_NotFull_Enabled",
            .mode = Mode::Always,
            .isWriting = true,
            .isCacheFull = false,
            .isCacheDisabled = false,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_NotWriting_Full_Disabled",
            .mode = Mode::Always,
            .isWriting = false,
            .isCacheFull = true,
            .isCacheDisabled = true,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_Writing_Full_Disabled",
            .mode = Mode::Always,
            .isWriting = true,
            .isCacheFull = true,
            .isCacheDisabled = true,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_NotWriting_NotFull_Disabled",
            .mode = Mode::Always,
            .isWriting = false,
            .isCacheFull = false,
            .isCacheDisabled = true,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "Always_Writing_NotFull_Disabled",
            .mode = Mode::Always,
            .isWriting = true,
            .isCacheFull = false,
            .isCacheDisabled = true,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_NotWriting_Full_Enabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = false,
            .isCacheFull = true,
            .isCacheDisabled = false,
            .expectedServing = true
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_Writing_Full_Enabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = true,
            .isCacheFull = true,
            .isCacheDisabled = false,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_NotWriting_NotFull_Enabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = false,
            .isCacheFull = false,
            .isCacheDisabled = false,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_Writing_NotFull_Enabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = true,
            .isCacheFull = false,
            .isCacheDisabled = false,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_NotWriting_Full_Disabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = false,
            .isCacheFull = true,
            .isCacheDisabled = true,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_Writing_Full_Disabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = true,
            .isCacheFull = true,
            .isCacheDisabled = true,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_NotWriting_NotFull_Disabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = false,
            .isCacheFull = false,
            .isCacheDisabled = true,
            .expectedServing = false
        },
        CacheSharingStateEligibilityTestBundle{
            .testName = "WhenNotWriting_Writing_NotFull_Disabled",
            .mode = Mode::WhenNotWriting,
            .isWriting = true,
            .isCacheFull = false,
            .isCacheDisabled = true,
            .expectedServing = false
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(CacheSharingStateEligibilityTest, IsServingAndDump)
{
    auto const& param = GetParam();
    ON_CALL(writerStateRef, isWriting()).WillByDefault(testing::Return(param.isWriting));
    ON_CALL(writerStateRef, isCacheFull()).WillByDefault(testing::Return(param.isCacheFull));
    ON_CALL(writerStateRef, isCacheDisabled())
        .WillByDefault(testing::Return(param.isCacheDisabled));

    CacheSharingState const state{param.mode, makeSource(), std::move(writerState)};

    EXPECT_EQ(state.isServing(), param.expectedServing);
    if (param.expectedServing) {
        EXPECT_EQ(state.dump(), makeSource());
    } else {
        EXPECT_EQ(state.dump(), std::nullopt);
    }
}

TEST_F(CacheSharingStateTest, TokenValid)
{
    CacheSharingState const state{Mode::Always, makeSource(), std::move(writerState)};
    EXPECT_TRUE(state.isTokenValid(kToken));
}

TEST_F(CacheSharingStateTest, TokenWrongSameLength)
{
    CacheSharingState const state{Mode::Always, makeSource(), std::move(writerState)};
    EXPECT_FALSE(state.isTokenValid(std::string(64, 'b')));
}

TEST_F(CacheSharingStateTest, TokenDifferentLength)
{
    CacheSharingState const state{Mode::Always, makeSource(), std::move(writerState)};
    EXPECT_FALSE(state.isTokenValid(std::string(63, 'a')));
    EXPECT_FALSE(state.isTokenValid(std::string(65, 'a')));
}

TEST_F(CacheSharingStateTest, TokenEmpty)
{
    CacheSharingState const state{Mode::Always, makeSource(), std::move(writerState)};
    EXPECT_FALSE(state.isTokenValid(""));
}

TEST_F(CacheSharingStateTest, TokenWithModeNever)
{
    CacheSharingState const state{Mode::Never, std::nullopt, std::move(writerState)};
    EXPECT_FALSE(state.isTokenValid(kToken));
    EXPECT_FALSE(state.isTokenValid(""));
}

struct CacheSharingStateAssertTest : common::util::WithMockAssert {
    std::unique_ptr<MockWriterState> writerState = std::make_unique<MockWriterState>();
};

TEST_F(CacheSharingStateAssertTest, NeverWithAdvertisedSource)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingState(Mode::Never, makeSource(), std::move(writerState)));
}

TEST_F(CacheSharingStateAssertTest, AlwaysWithoutAdvertisedSource)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingState(Mode::Always, std::nullopt, std::move(writerState)));
}

TEST_F(CacheSharingStateAssertTest, WhenNotWritingWithoutAdvertisedSource)
{
    EXPECT_CLIO_ASSERT_FAIL(
        CacheSharingState(Mode::WhenNotWriting, std::nullopt, std::move(writerState))
    );
}

TEST_F(CacheSharingStateAssertTest, NullWriterState)
{
    EXPECT_CLIO_ASSERT_FAIL(CacheSharingState(Mode::Never, std::nullopt, nullptr));
}

TEST(CacheSharingStateParseModeTest, ValidValues)
{
    EXPECT_EQ(CacheSharingState::parseMode("never"), Mode::Never);
    EXPECT_EQ(CacheSharingState::parseMode("always"), Mode::Always);
    EXPECT_EQ(CacheSharingState::parseMode("when_not_writing"), Mode::WhenNotWriting);
}

TEST(CacheSharingStateParseModeTest, InvalidValue)
{
    auto const mode = CacheSharingState::parseMode("sometimes");

    ASSERT_FALSE(mode.has_value());
    EXPECT_THAT(mode.error(), testing::HasSubstr("sometimes"));
}

struct CacheSharingStateMakeTest : testing::Test {
    // An eligible node, so that dump() shows the advertised source whenever there is one
    std::unique_ptr<NiceMockWriterState> writerState = [] {
        auto state = std::make_unique<NiceMockWriterState>();
        ON_CALL(*state, isWriting()).WillByDefault(testing::Return(false));
        ON_CALL(*state, isCacheFull()).WillByDefault(testing::Return(true));
        ON_CALL(*state, isCacheDisabled()).WillByDefault(testing::Return(false));
        return state;
    }();

    static util::config::ClioConfigDefinition
    makeConfig(std::string const& jsonString)
    {
        auto json = boost::json::parse(jsonString).as_object();
        // server.ip and server.port are required by the Clio config; tests may override them
        auto& server = json["server"];
        if (not server.is_object())
            server = boost::json::object{};
        server.as_object().emplace("ip", "0.0.0.0");
        server.as_object().emplace("port", 51233);

        auto config = util::config::getClioConfig();
        auto const errors = config.parse(util::config::ConfigFileJson{std::move(json)});
        if (errors.has_value()) {
            for (auto const& e : *errors)
                ADD_FAILURE() << e.error;
        }
        return config;
    }
};

TEST_F(CacheSharingStateMakeTest, NeverReadsNothing)
{
    // require_ssl without cert and key and no IP would both be errors in any other mode
    auto const config = makeConfig(R"({"cache": {"share": {"require_ssl": true}}})");

    auto const state = CacheSharingState::make(config, std::move(writerState));

    ASSERT_TRUE(state.has_value()) << state.error();
    EXPECT_FALSE(state->isServing());
    EXPECT_EQ(state->dump(), std::nullopt);
}

TEST_F(CacheSharingStateMakeTest, IpAddress)
{
    auto const config = makeConfig(
        R"({"cache": {"share": {"mode": "always", "ip_address": "10.0.0.1"}}, "server": {"port": 1234}})"
    );

    auto const state = CacheSharingState::make(config, std::move(writerState));

    ASSERT_TRUE(state.has_value()) << state.error();
    auto const source = state->dump();
    ASSERT_TRUE(source.has_value());
    EXPECT_EQ(source->ipAddress, boost::asio::ip::make_address("10.0.0.1"));
    EXPECT_EQ(source->port, 1234);
    EXPECT_FALSE(source->sslRequired);
    EXPECT_EQ(source->token.size(), 64);
    EXPECT_TRUE(state->isTokenValid(source->token));
}

TEST_F(CacheSharingStateMakeTest, IpCommand)
{
    auto const config = makeConfig(
        R"({"cache": {"share": {"mode": "when_not_writing", "ip_command": "echo 10.0.0.2"}}})"
    );

    auto const state = CacheSharingState::make(config, std::move(writerState));

    ASSERT_TRUE(state.has_value()) << state.error();
    auto const source = state->dump();
    ASSERT_TRUE(source.has_value());
    EXPECT_EQ(source->ipAddress, boost::asio::ip::make_address("10.0.0.2"));
}

TEST_F(CacheSharingStateMakeTest, NoIp)
{
    auto const config = makeConfig(R"({"cache": {"share": {"mode": "always"}}})");

    auto const state = CacheSharingState::make(config, std::move(writerState));

    ASSERT_FALSE(state.has_value());
    EXPECT_THAT(state.error(), testing::HasSubstr("cache.share.ip_address"));
}

TEST_F(CacheSharingStateMakeTest, RequireSslWithoutCertAndKey)
{
    auto const config = makeConfig(
        R"({"cache": {"share": {"mode": "always", "ip_address": "10.0.0.1", "require_ssl": true}}})"
    );

    auto const state = CacheSharingState::make(config, std::move(writerState));

    ASSERT_FALSE(state.has_value());
    EXPECT_THAT(state.error(), testing::HasSubstr("require_ssl"));
}

TEST_F(CacheSharingStateMakeTest, RequireSslWithOnlyCert)
{
    auto const config = makeConfig(
        R"({"cache": {"share": {"mode": "always", "ip_address": "10.0.0.1", "require_ssl": true}},
            "ssl_cert_file": "/some/cert"})"
    );

    auto const state = CacheSharingState::make(config, std::move(writerState));

    ASSERT_FALSE(state.has_value());
    EXPECT_THAT(state.error(), testing::HasSubstr("require_ssl"));
}

TEST_F(CacheSharingStateMakeTest, RequireSslWithCertAndKey)
{
    auto const config = makeConfig(
        R"({"cache": {"share": {"mode": "always", "ip_address": "10.0.0.1", "require_ssl": true}},
            "ssl_cert_file": "/some/cert", "ssl_key_file": "/some/key"})"
    );

    auto const state = CacheSharingState::make(config, std::move(writerState));

    ASSERT_TRUE(state.has_value()) << state.error();
    auto const source = state->dump();
    ASSERT_TRUE(source.has_value());
    EXPECT_TRUE(source->sslRequired);
}
