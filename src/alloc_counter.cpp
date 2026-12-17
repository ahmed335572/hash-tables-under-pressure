#include "hp/common.hpp"

namespace hp::mem {
static Stats g{0, 0, 0, 0};
Stats snapshot() noexcept { return g; }
void reset_peak() noexcept { g.peak_bytes = g.live_bytes; }
}  // namespace hp::mem
