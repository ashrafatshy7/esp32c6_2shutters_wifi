#pragma once
// Small hex helpers (no Arduino dependency, also used by the host tests).

#include <stddef.h>
#include <stdint.h>

namespace sc {

// Parses up to maxDigits hex digits, optional "0x" prefix, spaces ignored.
// Returns false on any other character, on too many digits or on an empty string.
bool parseHex(const char* s, uint64_t& out, uint8_t maxDigits);

// Writes exactly `digits` upper-case hex digits plus a terminating NUL into out.
void toHex(uint64_t value, uint8_t digits, char* out);

}  // namespace sc
