// Separate translation unit: the macro must exist BEFORE the production header.
// Models Arduino Print.h without adding Arduino to the ESP-IDF bench firmware.
#define HEX 16
#include "esphome/components/communication_net_protocol/verified_session_codec.h"
#if HEX != 16
#error "Session codec must not change Arduino's HEX macro"
#endif
namespace esphome::session_capacity_test {
void session_arduino_macro_compile_check() {
  communication_net_protocol::SessionChallenge proof{123, 456};
  char action[42]{};
  (void) communication_net_protocol::encode_session_confirmation(proof, action, sizeof(action));
}
}
