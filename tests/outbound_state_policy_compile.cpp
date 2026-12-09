// Compile the complete service, with and without the optional feature.
#include "../components/communication_net_protocol/outbound_command_service.h"
using namespace esphome::communication_net_protocol::outbound;
void state_policy_compile_probe(CommunicationTransportRegistry &first,
                                CommunicationTransportRegistry &second,
                                CommunicationTransportRegistry &interrupt) {
  CommandSubmissionService service(first,second,interrupt);
  CommunicationPolicy radio;
  radio.add_transport(CommunicationTransport::ESP_NOW);
  service.add_policy("radio",radio);
  service.add_destination("source","source-device","radio");
#ifdef USE_COMMUNICATION_NET_STATE_POLICY_GRANTS
  service.allow_state_policy("source","state/sample/v2","radio");
#endif
}
