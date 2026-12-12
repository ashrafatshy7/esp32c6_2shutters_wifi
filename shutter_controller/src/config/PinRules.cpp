#include "PinRules.h"

#include <sdkconfig.h>
#include <soc/soc_caps.h>

namespace sc {
namespace pins {

const char* problem(int pin, Use use) {
  if (pin < 0 || pin >= SOC_GPIO_PIN_COUNT) return "does not exist on this chip";
#if CONFIG_IDF_TARGET_ESP32C6
  if (pin >= 24 && pin <= 30) return "is used by the SPI flash";
  if (pin == 12 || pin == 13) return "is the native USB port";
#endif
  (void)use;
  return nullptr;
}

const char* caution(int pin, Use use) {
#if CONFIG_IDF_TARGET_ESP32C6
  if (use == Use::ResetButton || use == Use::Led) return nullptr;
  if (pin == 4 || pin == 5 || pin == 8 || pin == 9 || pin == 15) {
    return use == Use::Input ? "is a strapping pin: a button held at power-up can stop the board from booting"
                             : "is a strapping pin: it can change level while the board boots";
  }
  if (pin == 16 || pin == 17) return "is UART0 (TX/RX)";
  if (use == Use::Output && (pin == 6 || pin == 7)) return "is a JTAG pin with a pull-up at boot";
#else
  (void)pin;
  (void)use;
#endif
  return nullptr;
}

}  // namespace pins
}  // namespace sc
