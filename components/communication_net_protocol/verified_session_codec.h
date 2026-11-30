#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "verified_session_fence.h"

namespace esphome::communication_net_protocol {
// Protocol control resource, independent of application resources and YAML IDs.
inline constexpr char SESSION_RESOURCE[] = "protocol/session/v1";
inline constexpr char SESSION_SCHEMA[] = "session/v1";
inline bool is_session_resource(const char *resource) {
  return resource != nullptr && std::strcmp(resource, SESSION_RESOURCE) == 0;
}
inline bool encode_session_confirmation(const SessionChallenge &proof, char *out, size_t capacity) {
  if (out == nullptr || capacity < 42 || proof.receiver_boot_id == 0 || proof.challenge_id == 0) return false;
  static constexpr char hex_digits[] = "0123456789abcdef";
  std::memcpy(out, "confirm/", 8);
  const uint64_t values[]{proof.receiver_boot_id, proof.challenge_id};
  for (size_t part = 0; part < 2; ++part)
    for (size_t n = 0; n < 16; ++n) out[8 + part * 17 + n] = hex_digits[(values[part] >> ((15 - n) * 4)) & 15];
  out[24] = '/'; out[41] = '\0'; return true;
}
inline bool decode_session_confirmation(const char *action, SessionChallenge &out) {
  out = {};
  if (action == nullptr || std::strlen(action) != 41 || std::strncmp(action, "confirm/", 8) != 0 || action[24] != '/') return false;
  uint64_t values[2]{};
  for (size_t part = 0; part < 2; ++part) for (size_t n = 0; n < 16; ++n) {
    const char c = action[8 + part * 17 + n];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    values[part] = (values[part] << 4) | uint64_t(c <= '9' ? c - '0' : c - 'a' + 10);
  }
  if (values[0] == 0 || values[1] == 0) return false;
  out = {values[0], values[1]}; return true;
}
inline bool encode_session_reply(bool ready, const SessionChallenge &proof, uint8_t *out, size_t capacity) {
  if (out == nullptr || capacity < 17 || proof.receiver_boot_id == 0 || (ready ? proof.challenge_id != 0 : proof.challenge_id == 0)) return false;
  out[0] = ready ? 1 : 0;
  const uint64_t values[]{proof.receiver_boot_id, proof.challenge_id};
  for (size_t part = 0; part < 2; ++part) for (size_t n = 0; n < 8; ++n)
    out[1 + part * 8 + n] = uint8_t(values[part] >> ((7 - n) * 8));
  return true;
}
inline bool decode_session_reply(const uint8_t *data, size_t length, bool &ready, SessionChallenge &proof) {
  ready = false; proof = {};
  if (data == nullptr || length != 17 || data[0] > 1) return false;
  uint64_t values[2]{};
  for (size_t part = 0; part < 2; ++part) for (size_t n = 0; n < 8; ++n) values[part] = (values[part] << 8) | data[1 + part * 8 + n];
  if (values[0] == 0 || (data[0] == 1 ? values[1] != 0 : values[1] == 0)) return false;
  ready = data[0] == 1; proof = {values[0], values[1]}; return true;
}
}
