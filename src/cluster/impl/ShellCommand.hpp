#pragma once

#include <chrono>
#include <expected>
#include <string>

namespace cluster::impl {

/**
 * @brief Run a command with `/bin/sh -c` and capture its standard output.
 *
 * The command inherits the environment of the current process; its standard input is connected to
 * `/dev/null`. The call blocks until the command exits and closes its output, or until the timeout
 * expires. On timeout the shell process is killed and reaped, and output that is still pending is
 * abandoned (a background child of the command may keep running).
 *
 * @param command The command to pass to the shell
 * @param timeout The maximum time to wait for the command
 * @return The standard output of the command if it exited with code 0; an error message if the
 * command couldn't be started, exited with a non-zero code or timed out
 */
[[nodiscard]] std::expected<std::string, std::string>
runShellCommand(std::string const& command, std::chrono::steady_clock::duration timeout);

}  // namespace cluster::impl
