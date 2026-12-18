#pragma once

namespace lcd {

/// Checks that this build computes with doubles as JavaScript does, which the physics port relies on: every
/// operation rounded to 64 bits, no fused multiply-add, no flushing of tiny numbers to zero on this thread.
///
/// @returns what is wrong, or nullptr when all is well
const char* strictFpProblem();

} // namespace lcd
