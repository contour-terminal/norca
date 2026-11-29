// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <norca/core/Uuid.hpp>

namespace norca::guest
{

/// @return The source of the agents' session UUIDs: WASI's `random_get`, the guest's only read of
///         randomness. WebAssembly only.
[[nodiscard]] IUuidSource& witEntropy();

} // namespace norca::guest
