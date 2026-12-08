#pragma once
#ifdef USE_COMMUNICATION_NET_SHARED_BACKGROUND
#include "background_result_channel.h"
#include "esphome/components/espnow_net_protocol/espnow_net_protocol.h"
namespace esphome::communication_net_protocol {
// Main loop only. Sole consumer of the endpoint's background completion mailbox
// whenever enabled. Producers never call the raw background methods directly.
class SharedBackgroundResults : public BackgroundResultChannel<espnow_net_protocol::EspNowNetProtocolComponent,
    espnow_net_protocol::NetResult,espnow_net_protocol::PeerIndex,espnow_net_protocol::PeerRegistry::CAPACITY,2,1> {
 public:
  static constexpr uint16_t OPERATIONAL_STATES=1,PROVIDED_STATES=2;
};
}  // namespace esphome::communication_net_protocol
#endif
