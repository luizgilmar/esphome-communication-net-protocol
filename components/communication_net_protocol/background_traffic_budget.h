#pragma once
#include <stddef.h>
#include <stdint.h>

namespace esphome::communication_net_protocol {

enum ForegroundDemand : uint8_t { COMMAND_PENDING = 1, REPLY_PENDING = 2, OPERATIONAL_STATE_PENDING = 4 };
struct BackgroundTrafficLimits {
  uint32_t node_ms, peer_ms;
  bool valid() const { return node_ms && peer_ms && node_ms < 0x80000000UL && peer_ms < 0x80000000UL; }
};

// One instance must be SHARED by background producers on a node. Not wired into
// existing runtime yet. The runtime supplies real foreground demand and releases
// a ticket only after transport completion/cancellation, not merely on timeout.
template<size_t Peers> class BackgroundTrafficBudget {
  static_assert(Peers > 0 && Peers <= 64, "bounded configured peer count required");
 public:
  static constexpr size_t peer_capacity = Peers;
  struct Ticket { uint64_t token{0}; size_t peer{0}; uint16_t owner{0}; };
  explicit BackgroundTrafficBudget(BackgroundTrafficLimits limits) : limits_(limits) {}
  bool set_foreground(uint8_t mask) {
    if (mask & ~uint8_t(7)) { foreground_ = 0xff; return false; }
    foreground_ = mask;
    return true;
  }
  bool foreground_pending() const { return foreground_ != 0; }
  bool active() const { return inflight_; }
  bool acquire(size_t peer, uint16_t owner, uint32_t now, Ticket &out) {
    if (!limits_.valid() || peer >= Peers || !owner || foreground_pending() || inflight_ || serial_ == UINT64_MAX ||
        (sent_ && uint32_t(now - last_) < limits_.node_ms) ||
        (peers_[peer].sent && uint32_t(now - peers_[peer].last) < limits_.peer_ms)) return false;
    active_ = {++serial_, peer, owner};
    out = active_;
    inflight_ = sent_ = peers_[peer].sent = true;
    last_ = peers_[peer].last = now;
    return true;
  }
  bool release(const Ticket &ticket) {
    if (!inflight_ || ticket.token != active_.token || ticket.peer != active_.peer || ticket.owner != active_.owner)
      return false;
    inflight_ = false;
    return true;  // Attempt already consumed node/peer quota, even on failure.
  }
 private:
  struct Peer { uint32_t last{0}; bool sent{false}; };
  BackgroundTrafficLimits limits_;
  Peer peers_[Peers]{};
  Ticket active_;
  uint64_t serial_{0};
  uint32_t last_{0};
  uint8_t foreground_{0xff};  // Fail closed until runtime reports demand.
  bool sent_{false}, inflight_{false};
};
}  // namespace esphome::communication_net_protocol
