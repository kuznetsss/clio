#include "cluster/impl/ShellCommand.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>

using namespace cluster::impl;
using testing::HasSubstr;

namespace {

constexpr auto kTimeout = std::chrono::seconds{5};
constexpr auto kShortTimeout = std::chrono::milliseconds{100};
constexpr auto kMaxTimeoutDuration = std::chrono::seconds{3};

}  // namespace

TEST(ShellCommandTests, StdoutIsCaptured)
{
    auto const result = runShellCommand("echo 10.0.0.1", kTimeout);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, "10.0.0.1\n");
}

TEST(ShellCommandTests, StderrIsNotPartOfOutput)
{
    auto const result = runShellCommand("echo out; echo err >&2", kTimeout);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, "out\n");
}

TEST(ShellCommandTests, EmptyOutput)
{
    auto const result = runShellCommand("true", kTimeout);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, "");
}

TEST(ShellCommandTests, NonZeroExitCodeReportsCodeAndStderr)
{
    auto const result = runShellCommand("echo oops >&2; exit 3", kTimeout);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("exited with code 3"));
    EXPECT_THAT(result.error(), HasSubstr("oops"));
}

TEST(ShellCommandTests, CommandNotFound)
{
    auto const result = runShellCommand("this_command_does_not_exist_for_sure", kTimeout);
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("exited with code 127"));
}

TEST(ShellCommandTests, Timeout)
{
    auto const start = std::chrono::steady_clock::now();
    auto const result = runShellCommand("sleep 10", kShortTimeout);
    auto const elapsed = std::chrono::steady_clock::now() - start;

    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("timed out"));
    EXPECT_LT(elapsed, kMaxTimeoutDuration);
}

TEST(ShellCommandTests, TimeoutWhenBackgroundChildKeepsOutputOpen)
{
    // The shell exits immediately but the background sleep inherits stdout and keeps it open.
    // The sleep is orphaned after the timeout, so keep it short (but well above the timeout).
    auto const start = std::chrono::steady_clock::now();
    auto const result = runShellCommand("sleep 1 & echo 10.0.0.1", kShortTimeout);
    auto const elapsed = std::chrono::steady_clock::now() - start;

    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), HasSubstr("timed out"));
    EXPECT_LT(elapsed, kMaxTimeoutDuration);
}

TEST(ShellCommandTests, StdinIsNotInherited)
{
    // cat reads stdin until EOF; it must get EOF immediately instead of waiting for input
    auto const result = runShellCommand("cat", kTimeout);
    ASSERT_TRUE(result.has_value()) << result.error();
    EXPECT_EQ(*result, "");
}
