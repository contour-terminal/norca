// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <norca/guest/HostCalls.hpp>

namespace norca::guest
{

/// @return The daemon world's imports, through the bindings `wit-bindgen c` generated (bindings/daemon.h).
///         WebAssembly only.
[[nodiscard]] IGuestHost& witHost();

} // namespace norca::guest
