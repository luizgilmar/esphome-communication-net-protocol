#pragma once
#include <cstdio>
#include "../communication_net_protocol/verified_session_codec.h"
#include "../communication_net_protocol/mqtt_envelope_decoder.h"
#include "../communication_net_protocol/outbound_mqtt_json_codec.h"
#if defined(USE_COMMUNICATION_NET_OUTBOUND_ESPNOW) || defined(USE_COMMUNICATION_NET_ESPNOW_OBSERVER)
#include "esphome/components/espnow_net_protocol/command_codec.h"
#include "esphome/components/espnow_net_protocol/result_codec.h"
#endif
namespace esphome::session_capacity_test {
template<typename Check> void run_session_codec_cases(Check check) {
  using namespace communication_net_protocol;
  SessionChallenge proof{UINT64_MAX, UINT64_MAX - 1}, decoded;
  char action[42]{};
  check("confirmation_codec_full_width", encode_session_confirmation(proof, action, sizeof(action)) &&
        std::strlen(action) == 41 && decode_session_confirmation(action, decoded) &&
        decoded.receiver_boot_id == proof.receiver_boot_id && decoded.challenge_id == proof.challenge_id);
  check("confirmation_output_bounded", !encode_session_confirmation(proof, action, 41));
  check("zero_proof_not_encoded", !encode_session_confirmation({0, 1}, action, sizeof(action)));
  check("malformed_confirmation_rejected", !decode_session_confirmation("confirm/0000000000000001/000000000000000z", decoded));
  check("zero_nonce_not_decoded", !decode_session_confirmation("confirm/0000000000000001/0000000000000000", decoded));
  uint8_t bytes[17]{}; bool ready = false;
  check("challenge_reply_roundtrip", encode_session_reply(false, proof, bytes, sizeof(bytes)) &&
        decode_session_reply(bytes, sizeof(bytes), ready, decoded) && !ready && decoded.challenge_id == proof.challenge_id);
  check("reply_exact_length", !decode_session_reply(bytes, sizeof(bytes) - 1, ready, decoded));
  check("ready_reply_roundtrip", encode_session_reply(true, {123, 0}, bytes, sizeof(bytes)) &&
        decode_session_reply(bytes, sizeof(bytes), ready, decoded) && ready && decoded.receiver_boot_id == 123);
  check("ready_with_nonce_rejected", !encode_session_reply(true, proof, bytes, sizeof(bytes)));
  bytes[0] = 2;
  check("unknown_reply_flag_rejected", !decode_session_reply(bytes, sizeof(bytes), ready, decoded));
  static outbound::CommandRequest request;
  request.transaction_id = 1234; request.timeout_ms = 3000;
  request.target.device_id.assign("virtual-receiver"); request.target.resource.assign(SESSION_RESOURCE);
  encode_session_confirmation(proof, action, sizeof(action)); request.command.name.assign(action);
  static outbound::CommunicationMqttJsonCodec codec; static outbound::MqttJsonPayload envelope;
  uint8_t canonical[192]{}; size_t written = 0; static MqttCommandFields fields;
  check("mqtt_confirm_uses_existing_envelope", codec.encode_request(request, "bench/results", envelope, "virtual-source", 987) &&
        decode_mqtt_command_envelope(envelope.data.data(), envelope.data.size(), "virtual-receiver", canonical,
          sizeof(canonical), written, nullptr, "virtual-source", "bench/results", &fields) &&
        std::strcmp(fields.action, action) == 0 && fields.source_boot_id == 987 && is_session_resource(fields.resource));
  encode_session_reply(false, proof, bytes, sizeof(bytes));
  char hex[35]{}; static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < sizeof(bytes); ++i) { hex[2*i] = digits[bytes[i] >> 4]; hex[2*i+1] = digits[bytes[i] & 15]; }
  char json[320]{};
  int size = std::snprintf(json, sizeof(json), "{\"transaction_id\":\"1234\",\"result\":\"succeeded\",\"execution\":{\"started\":true},\"remote_state\":{\"complete\":true,\"schema\":\"session/v1\",\"data_hex\":\"%s\"}}", hex);
  static outbound::CommandResult result;
  check("mqtt_reply_preserves_session_bytes", size > 0 && codec.decode_response(1234, reinterpret_cast<const uint8_t *>(json), size, 0, result) &&
        result.remote_state.data.size() == 17 && std::strcmp(result.remote_state.schema.c_str(), SESSION_SCHEMA) == 0 &&
        decode_session_reply(result.remote_state.data.data(), result.remote_state.data.size(), ready, decoded) &&
        !ready && decoded.receiver_boot_id == proof.receiver_boot_id && decoded.challenge_id == proof.challenge_id);
#if defined(USE_COMMUNICATION_NET_OUTBOUND_ESPNOW) || defined(USE_COMMUNICATION_NET_ESPNOW_OBSERVER)
  VerifiedSessionFence<1> cross(777, 1000);
  cross.add_source("virtual-source");
  SessionChallenge cross_proof;
  cross.challenge("virtual-source", 987, 1, cross_proof);
  encode_session_confirmation(cross_proof, action, sizeof(action));
  static espnow_net_protocol::NetCommand net, from_wire;
  net.transaction_id = 9876; net.timeout_ms = 3000;
  net.source_device_id.assign("virtual-source"); net.source_boot_id = 987;
  net.device_id.assign("virtual-receiver"); net.resource.assign(SESSION_RESOURCE); net.name.assign(action);
  static espnow_net_protocol::EspNowCommandPayload radio_bytes;
  espnow_net_protocol::EspNowCommandCodec radio_codec;
  bool command_ok = radio_codec.encode(net, radio_bytes) && radio_codec.decode(9876, radio_bytes.data.data(), radio_bytes.data.size(), from_wire);
  check("radio_confirm_preserves_identity", command_ok && from_wire.source_boot_id == 987 &&
        std::strcmp(from_wire.source_device_id.c_str(), "virtual-source") == 0 && decode_session_confirmation(from_wire.name.c_str(), decoded));
  uint64_t previous = 0;
  check("challenge_and_radio_confirmation_share_fence", command_ok && cross.confirm(from_wire.source_device_id.c_str(), from_wire.source_boot_id, decoded, 2, previous) == SessionConfirmation::CHANGED &&
        cross.accepts("virtual-source", 987));
  static espnow_net_protocol::NetResult net_result, radio_result;
  net_result.transaction_id = 9876; net_result.status = espnow_net_protocol::NetResultStatus::SUCCEEDED;
  net_result.execution.started = true; net_result.remote_state.completeness = espnow_net_protocol::NetStateCompleteness::COMPLETE;
  net_result.remote_state.schema.assign(SESSION_SCHEMA); encode_session_reply(true, {777, 0}, bytes, sizeof(bytes));
  net_result.remote_state.data.assign(bytes, sizeof(bytes));
  static espnow_net_protocol::EspNowResultPayload result_bytes;
  espnow_net_protocol::EspNowResultCodec result_codec;
  check("radio_reply_preserves_session_bytes", result_codec.encode(net_result, result_bytes) &&
        result_codec.decode(9876, result_bytes.data.data(), result_bytes.data.size(), 0, radio_result) &&
        decode_session_reply(radio_result.remote_state.data.data(), radio_result.remote_state.data.size(), ready, decoded) && ready && decoded.receiver_boot_id == 777);
#endif
}
}
