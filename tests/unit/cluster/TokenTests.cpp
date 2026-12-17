#include "cluster/impl/Token.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

using namespace cluster::impl;

TEST(TokenTests, GeneratesUppercaseHexOfExpectedLength)
{
    auto const token = generateToken();

    ASSERT_TRUE(token.has_value()) << token.error();
    EXPECT_EQ(token->size(), kTokenBytes * 2);
    EXPECT_EQ(token->size(), 64);
    EXPECT_TRUE(std::ranges::all_of(*token, [](char c) {
        return (c >= '0' and c <= '9') or (c >= 'A' and c <= 'F');
    })) << *token;
}

TEST(TokenTests, GeneratesDifferentTokens)
{
    auto const first = generateToken();
    auto const second = generateToken();

    ASSERT_TRUE(first.has_value()) << first.error();
    ASSERT_TRUE(second.has_value()) << second.error();
    EXPECT_NE(*first, *second);
}

TEST(TokenTests, TokensEqual)
{
    EXPECT_TRUE(tokensEqual("ABCDEF", "ABCDEF"));
}

TEST(TokenTests, TokensDifferWithSameLength)
{
    EXPECT_FALSE(tokensEqual("ABCDEF", "ABCDEE"));
    EXPECT_FALSE(tokensEqual("ABCDEF", "BBCDEF"));
}

TEST(TokenTests, TokensDifferInLength)
{
    EXPECT_FALSE(tokensEqual("ABCDEF", "ABCDE"));
    EXPECT_FALSE(tokensEqual("ABCDEF", "ABCDEFA"));
}

TEST(TokenTests, EmptyTokenIsNeverEqual)
{
    EXPECT_FALSE(tokensEqual("ABCDEF", ""));
    EXPECT_FALSE(tokensEqual("", ""));
}
