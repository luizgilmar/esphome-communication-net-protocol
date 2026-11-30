#pragma once
#include "esphome/core/component.h"
#include "esphome/core/log.h"
#include "../communication_net_protocol/inbound_replay_guard.h"
#include "verified_session_cases.h"
#include "session_codec_cases.h"

namespace esphome::session_capacity_test {
using communication_net_protocol::InboundReplayGuard;
using communication_net_protocol::InboundDecision;
using communication_net_protocol::InboundTerminalStatus;
class SessionCapacityTest : public Component {
 public:
  void set_verbose_results(bool value) { verbose_ = value; }
  void setup() override { set_timeout("run", 15000, [this]() { run_(); }); }
 private:
  InboundReplayGuard<8> guard_;
  InboundReplayGuard<2> pending_;
  unsigned passed_{0}, total_{0};
  bool verbose_{false};
  void check_(const char *name, bool ok) {
    ++total_; if (ok) ++passed_;
    if (!ok || verbose_) ESP_LOGI("session.test", "case=%s verdict=%s", name, ok ? "PASS" : "FAIL");
  }
  void run_() {
    ESP_LOGI("session.test", "START pure_memory=YES no_outputs=YES");
    // Pure in-memory commands. No executor, transport, GPIO or real device IDs.
    static const uint8_t command[] = {1, 0, 2};
    auto begin = [&](const char *source, uint64_t boot, uint64_t tx) {
      return guard_.begin(source, boot, tx, command, sizeof(command));
    };
    auto finish = [&](const char *source, uint64_t boot, uint64_t tx) {
      return guard_.finish(source, boot, tx, command, sizeof(command),
                           {InboundTerminalStatus::SUCCEEDED, nullptr, 0});
    };
    check_("known_sender_initial", begin("known", 100, 1) == InboundDecision::NEW_COMMAND);
    check_("known_sender_completed", finish("known", 100, 1));
    bool admitted = true, completed = true;
    for (uint64_t boot = 1; boot <= 7; ++boot) {
      admitted &= begin("rebooting", boot, 1) == InboundDecision::NEW_COMMAND;
      completed &= finish("rebooting", boot, 1);
    }
    check_("seven_boots_admitted", admitted);
    check_("seven_boots_completed", completed);
    check_("eighth_new_boot_rejected_full", begin("rebooting", 8, 1) == InboundDecision::FULL);
    check_("known_sender_still_admitted", begin("known", 100, 2) == InboundDecision::NEW_COMMAND);
    check_("known_sender_new_completed", finish("known", 100, 2));
    check_("same_pending_not_executed_twice", begin("rebooting", 7, 2) == InboundDecision::NEW_COMMAND &&
           begin("rebooting", 7, 2) == InboundDecision::DUPLICATE_PENDING);
    check_("completed_replay_not_new", begin("known", 100, 2) == InboundDecision::DUPLICATE_TERMINAL);
    check_("clear_terminal_does_not_release_session", guard_.clear_source_session("rebooting", 1) <= 1 &&
           begin("rebooting", 8, 1) == InboundDecision::FULL);
    check_("pending_one", pending_.begin("pending", 1, 1, command, sizeof(command)) == InboundDecision::NEW_COMMAND);
    check_("pending_two", pending_.begin("pending", 1, 2, command, sizeof(command)) == InboundDecision::NEW_COMMAND);
    check_("pending_never_evicted", pending_.begin("other", 1, 1, command, sizeof(command)) == InboundDecision::FULL &&
           pending_.begin("pending", 1, 1, command, sizeof(command)) == InboundDecision::DUPLICATE_PENDING);
    run_verified_session_cases([this](const char *name, bool ok) { check_(name, ok); });
    run_session_codec_cases([this](const char *name, bool ok) { check_(name, ok); });
    ESP_LOGI("session.test", "END passed=%u total=%u model=%s no_outputs=YES", passed_, total_,
             passed_ == total_ ? "PASS" : "FAIL");
    // Includes the original reproduction plus the opt-in model. No wire integration.
  }
};
}
