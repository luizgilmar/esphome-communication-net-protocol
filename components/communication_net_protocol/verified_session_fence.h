#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace esphome::communication_net_protocol {
enum class SessionChallengeResult : uint8_t { ISSUED, REUSED, CURRENT, REJECTED };
enum class SessionConfirmation : uint8_t { CHANGED, UNCHANGED, REJECTED };
struct SessionChallenge {
  uint64_t receiver_boot_id{0};
  uint64_t challenge_id{0};
};

// Freshness model, NOT sender authentication. The adapter must authenticate the
// configured source on BOTH challenge and confirmation, on every transport.
// No wire handlers are enabled by constructing this model.
template<size_t Capacity, size_t MaxSource = 63> class VerifiedSessionFence {
 public:
  static_assert(Capacity > 0 && Capacity <= 16, "bounded session source capacity required");
  static_assert(MaxSource > 0 && MaxSource <= 63, "bounded source id required");
  VerifiedSessionFence(uint64_t receiver_boot, uint32_t challenge_ttl)
      : receiver_boot_(receiver_boot), ttl_(challenge_ttl) {}
  VerifiedSessionFence(const VerifiedSessionFence &) = delete;
  VerifiedSessionFence &operator=(const VerifiedSessionFence &) = delete;
  bool add_source(const char *source) {
    if (!valid_() || source == nullptr || *source == '\0' || find_(source) != nullptr) return false;
    size_t length = 0;
    while (length <= MaxSource && source[length] != '\0') ++length;
    if (length > MaxSource) return false;
    for (auto &entry : entries_) if (!entry.occupied) {
      std::memcpy(entry.source, source, length + 1); entry.occupied = true; return true;
    }
    return false;
  }
  bool has_current_session(const char *source) const {
    const auto *entry = find_(source); return valid_() && entry != nullptr && entry->active_boot != 0;
  }
  bool accepts(const char *source, uint64_t boot) const {
    const auto *entry = find_(source);
    return valid_() && boot != 0 && entry != nullptr && entry->active_boot == boot;
  }
  SessionChallengeResult challenge(const char *source, uint64_t boot, uint32_t now,
                                    SessionChallenge &out) {
    out = {};
    auto *entry = find_(source);
    if (!valid_() || entry == nullptr || boot == 0) return SessionChallengeResult::REJECTED;
    if (entry->active_boot == boot) return SessionChallengeResult::CURRENT;
    if (entry->pending_boot == boot && entry->pending_id != 0 &&
        uint32_t(now - entry->issued_ms) < ttl_) {
      out = {receiver_boot_, entry->pending_id}; return SessionChallengeResult::REUSED;
    }
    // Never wrap/reuse a challenge within a receiver boot. A new receiver boot
    // must receive a fresh, nonzero boot identity from its authenticated adapter.
    if (serial_ == UINT64_MAX) return SessionChallengeResult::REJECTED;
    entry->pending_id = ++serial_; entry->pending_boot = boot; entry->issued_ms = now;
    out = {receiver_boot_, entry->pending_id}; return SessionChallengeResult::ISSUED;
  }
  SessionConfirmation confirm(const char *source, uint64_t boot, const SessionChallenge &proof,
                              uint32_t now, uint64_t &previous_boot) {
    previous_boot = 0;
    auto *entry = find_(source);
    if (!valid_() || entry == nullptr || boot == 0 || proof.receiver_boot_id != receiver_boot_ ||
        proof.challenge_id == 0) return SessionConfirmation::REJECTED;
    if (entry->active_boot == boot && entry->confirmed_id == proof.challenge_id)
      return SessionConfirmation::UNCHANGED;
    if (entry->pending_boot != boot || entry->pending_id != proof.challenge_id ||
        uint32_t(now - entry->issued_ms) >= ttl_) return SessionConfirmation::REJECTED;
    previous_boot = entry->active_boot;
    entry->active_boot = boot; entry->confirmed_id = proof.challenge_id;
    entry->pending_boot = 0; entry->pending_id = 0;
    return SessionConfirmation::CHANGED;
  }
 private:
  struct Entry {
    char source[MaxSource + 1]{};
    uint64_t active_boot{0}, pending_boot{0}, pending_id{0}, confirmed_id{0};
    uint32_t issued_ms{0}; bool occupied{false};
  };
  bool valid_() const { return receiver_boot_ != 0 && ttl_ > 0 && ttl_ < 0x80000000U; }
  Entry *find_(const char *source) {
    if (source == nullptr) return nullptr;
    for (auto &entry : entries_) if (entry.occupied && std::strcmp(source, entry.source) == 0) return &entry;
    return nullptr;
  }
  const Entry *find_(const char *source) const {
    if (source == nullptr) return nullptr;
    for (const auto &entry : entries_) if (entry.occupied && std::strcmp(source, entry.source) == 0) return &entry;
    return nullptr;
  }
  Entry entries_[Capacity]{};
  uint64_t receiver_boot_{0}, serial_{0}; uint32_t ttl_{0};
};
}
