#pragma once
// Which GPIOs may be used for what on this chip.

#include <stdint.h>

namespace sc {
namespace pins {

enum class Use : uint8_t { Input, Output, Led, ResetButton };

// Problem with a pin, or nullptr when it can be used for `use`.
const char* problem(int pin, Use use);
// Advice (e.g. strapping pin), or nullptr. Not a reason to reject the pin.
const char* caution(int pin, Use use);

}  // namespace pins
}  // namespace sc
