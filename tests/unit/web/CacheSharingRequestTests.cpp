#include "data/cache/CacheSharingHandlerInterface.hpp"
#include "util/NameGenerator.hpp"
#include "web/CacheSharingRequest.hpp"

#include <boost/beast/http/field.hpp>
#include <boost/beast/http/status.hpp>
#include <gtest/gtest.h>
#include <xrpl/basics/base_uint.h>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

using namespace web;
namespace http = boost::beast::http;
using CacheSharingError = data::cache::CacheSharingHandlerInterface::Error;

struct CacheSharingRequestParseAuthorizationHeaderTestBundle {
    std::string testName;
    std::string headerValue;
    std::optional<std::string> expectedToken;  ///< nullopt if the value must be rejected
};

struct CacheSharingRequestParseAuthorizationHeaderTest
    : testing::TestWithParam<CacheSharingRequestParseAuthorizationHeaderTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    AllCases,
    CacheSharingRequestParseAuthorizationHeaderTest,
    testing::Values(
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "Valid",
            .headerValue = "Bearer ABC123",
            .expectedToken = "ABC123",
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "LowercaseScheme",
            .headerValue = "bearer ABC123",
            .expectedToken = "ABC123",
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "UppercaseScheme",
            .headerValue = "BEARER ABC123",
            .expectedToken = "ABC123",
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "MixedCaseScheme",
            .headerValue = "bEaReR ABC123",
            .expectedToken = "ABC123",
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "SeveralSpacesAfterScheme",
            .headerValue = "Bearer   ABC123",
            .expectedToken = "ABC123",
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "TokenIsNotLowercased",
            .headerValue = "Bearer AbC",
            .expectedToken = "AbC",
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "Empty",
            .headerValue = "",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "SchemeOnly",
            .headerValue = "Bearer",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "SchemeAndSpaceOnly",
            .headerValue = "Bearer ",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "SchemeAndSpacesOnly",
            .headerValue = "Bearer   ",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "NoSpaceAfterScheme",
            .headerValue = "BearerABC123",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "TabAfterScheme",
            .headerValue = "Bearer\tABC123",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "WrongScheme",
            .headerValue = "Basic ABC123",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "TokenWithoutScheme",
            .headerValue = "ABC123",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "LeadingSpace",
            .headerValue = " Bearer ABC123",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "TrailingSpace",
            .headerValue = "Bearer ABC123 ",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "SpaceInToken",
            .headerValue = "Bearer ABC 123",
            .expectedToken = std::nullopt,
        },
        CacheSharingRequestParseAuthorizationHeaderTestBundle{
            .testName = "TabInToken",
            .headerValue = "Bearer ABC\t123",
            .expectedToken = std::nullopt,
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(CacheSharingRequestParseAuthorizationHeaderTest, Parse)
{
    auto const result = parseAuthorizationHeader(GetParam().headerValue);

    if (GetParam().expectedToken.has_value()) {
        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(std::optional<std::string>{*result}, GetParam().expectedToken);
    } else {
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), http::status::unauthorized);
    }
}

namespace {

constexpr std::string_view kKeyHexUpper =
    "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
constexpr std::string_view kKeyHexLower =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

/// The key kKeyHexUpper and kKeyHexLower stand for, built without parsing hex
[[nodiscard]] xrpl::uint256
expectedKey()
{
    static constexpr std::array<unsigned char, 8> kPattern{
        0x01,
        0x23,
        0x45,
        0x67,
        0x89,
        0xAB,
        0xCD,
        0xEF,
    };
    std::array<unsigned char, xrpl::uint256::size()> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = kPattern[i % kPattern.size()];
    return xrpl::uint256::fromVoid(bytes.data());
}

[[nodiscard]] std::string
withFrom(std::string_view value)
{
    return "/v2/cache?from=" + std::string{value};
}

}  // namespace

struct CacheSharingRequestParseCacheRequestTargetTestBundle {
    std::string testName;
    std::string target;
    bool expectedValid;
    std::optional<xrpl::uint256> expectedAfter;  ///< Only checked if expectedValid is true
};

struct CacheSharingRequestParseCacheRequestTargetTest
    : testing::TestWithParam<CacheSharingRequestParseCacheRequestTargetTestBundle> {};

INSTANTIATE_TEST_SUITE_P(
    AllCases,
    CacheSharingRequestParseCacheRequestTargetTest,
    testing::Values(
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "NoQuery",
            .target = "/v2/cache",
            .expectedValid = true,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "EmptyQuery",
            .target = "/v2/cache?",
            .expectedValid = true,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "UppercaseHex",
            .target = withFrom(kKeyHexUpper),
            .expectedValid = true,
            .expectedAfter = expectedKey(),
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "LowercaseHex",
            .target = withFrom(kKeyHexLower),
            .expectedValid = true,
            .expectedAfter = expectedKey(),
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "ZeroKey",
            .target = withFrom(std::string(64, '0')),
            .expectedValid = true,
            .expectedAfter = xrpl::uint256{0},
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "QueryOnly",
            .target = "?from=" + std::string{kKeyHexUpper},
            .expectedValid = true,
            .expectedAfter = expectedKey(),
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "EmptyValue",
            .target = withFrom(""),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "SingleZero",
            .target = withFrom("0"),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "TooShort",
            .target = withFrom(kKeyHexUpper.substr(1)),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "TooLong",
            .target = withFrom(std::string{kKeyHexUpper} + "0"),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "NotHex",
            .target = withFrom("G" + std::string{kKeyHexUpper.substr(1)}),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "PercentEncoded",
            .target = withFrom("%30" + std::string{kKeyHexUpper.substr(3)}),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "NoValue",
            .target = "/v2/cache?from",
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "UnknownParameter",
            .target = "/v2/cache?foo=bar",
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "UnknownParameterBeforeFrom",
            .target = "/v2/cache?foo=bar&from=" + std::string{kKeyHexUpper},
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "UnknownParameterAfterFrom",
            .target = withFrom(std::string{kKeyHexUpper} + "&foo=bar"),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "RepeatedFrom",
            .target = withFrom(std::string{kKeyHexUpper} + "&from=" + std::string{kKeyHexUpper}),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "TrailingAmpersand",
            .target = withFrom(std::string{kKeyHexUpper} + "&"),
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "LeadingAmpersand",
            .target = "/v2/cache?&from=" + std::string{kKeyHexUpper},
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        },
        CacheSharingRequestParseCacheRequestTargetTestBundle{
            .testName = "UppercaseParameterName",
            .target = "/v2/cache?FROM=" + std::string{kKeyHexUpper},
            .expectedValid = false,
            .expectedAfter = std::nullopt,
        }
    ),
    tests::util::kNameGenerator
);

TEST_P(CacheSharingRequestParseCacheRequestTargetTest, Parse)
{
    auto const result = parseCacheRequestTarget(GetParam().target);

    if (GetParam().expectedValid) {
        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(*result, GetParam().expectedAfter);
    } else {
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), http::status::bad_request);
    }
}

TEST(CacheSharingRequestMakeCacheErrorResponseTest, DefaultBodyIsReasonPhrase)
{
    auto const response =
        makeCacheErrorResponse(http::status::bad_request, 11, /* keepAlive = */ true);

    EXPECT_EQ(response.result(), http::status::bad_request);
    EXPECT_EQ(response.body(), "Bad Request");
    EXPECT_EQ(response[http::field::content_type], "text/plain");
    EXPECT_EQ(response[http::field::content_length], "11");
    EXPECT_TRUE(response[http::field::server].starts_with("clio-server-"));
    EXPECT_EQ(response.count(http::field::www_authenticate), 0);
    EXPECT_EQ(response.version(), 11);
    EXPECT_TRUE(response.keep_alive());
}

TEST(CacheSharingRequestMakeCacheErrorResponseTest, CustomBody)
{
    auto const response = makeCacheErrorResponse(
        http::status::service_unavailable, 11, /* keepAlive = */ true, "Some message"
    );

    EXPECT_EQ(response.result(), http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Some message");
    EXPECT_EQ(response[http::field::content_type], "text/plain");
}

TEST(CacheSharingRequestMakeCacheErrorResponseTest, UnauthorizedHasWwwAuthenticate)
{
    auto const response =
        makeCacheErrorResponse(http::status::unauthorized, 11, /* keepAlive = */ true);

    EXPECT_EQ(response.result(), http::status::unauthorized);
    EXPECT_EQ(response.body(), "Unauthorized");
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST(CacheSharingRequestMakeCacheErrorResponseTest, KeepsHttpVersionAndConnectionClose)
{
    auto const http10 = makeCacheErrorResponse(http::status::bad_request, 10, false);
    EXPECT_EQ(http10.version(), 10);
    EXPECT_FALSE(http10.keep_alive());

    auto const http11 = makeCacheErrorResponse(http::status::bad_request, 11, false);
    EXPECT_EQ(http11.version(), 11);
    EXPECT_FALSE(http11.keep_alive());
}

TEST(CacheSharingRequestMakeCacheErrorResponseTest, BadToken)
{
    auto const response = makeCacheErrorResponse(CacheSharingError::BadToken, 11, true);

    EXPECT_EQ(response.result(), http::status::unauthorized);
    EXPECT_EQ(response.body(), "Unauthorized");
    EXPECT_EQ(response[http::field::content_type], "text/plain");
    EXPECT_EQ(response[http::field::www_authenticate], "Bearer");
}

TEST(CacheSharingRequestMakeCacheErrorResponseTest, Unavailable)
{
    auto const response = makeCacheErrorResponse(CacheSharingError::Unavailable, 10, false);

    EXPECT_EQ(response.result(), http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Cache is not available");
    EXPECT_EQ(response[http::field::content_type], "text/plain");
    EXPECT_EQ(response.version(), 10);
    EXPECT_FALSE(response.keep_alive());
}

TEST(CacheSharingRequestMakeCacheBusyResponseTest, ServerIsTooBusy)
{
    auto const response = makeCacheBusyResponse(11, true);

    EXPECT_EQ(response.result(), http::status::service_unavailable);
    EXPECT_EQ(response.body(), "Server is too busy");
    EXPECT_EQ(response[http::field::content_type], "text/plain");
    EXPECT_EQ(response.version(), 11);
    EXPECT_TRUE(response.keep_alive());
}

TEST(CacheSharingRequestMakeCacheChunkResponseTest, Chunk)
{
    std::string const chunk{"\x00\x01\xFF binary\r\n", 12};

    auto const response = makeCacheChunkResponse(chunk, 11, true);

    EXPECT_EQ(response.result(), http::status::ok);
    EXPECT_EQ(response.body(), chunk);
    EXPECT_EQ(response[http::field::content_type], "application/octet-stream");
    EXPECT_EQ(response[http::field::content_length], "12");
    EXPECT_TRUE(response[http::field::server].starts_with("clio-server-"));
    EXPECT_EQ(response.version(), 11);
    EXPECT_TRUE(response.keep_alive());
}

TEST(CacheSharingRequestMakeCacheChunkResponseTest, KeepsHttpVersionAndConnectionClose)
{
    auto const response = makeCacheChunkResponse("chunk", 10, false);

    EXPECT_EQ(response.version(), 10);
    EXPECT_FALSE(response.keep_alive());
}
