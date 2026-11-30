#pragma once
#include "../communication_net_protocol/inbound_replay_guard.h"
namespace esphome::session_capacity_test {
template<typename Check> void run_verified_session_cases(Check check) {
  using namespace communication_net_protocol;
  static const uint8_t command[] = {1, 0, 2};
  VerifiedSessionFence<2> fence(333, 1000);
  InboundReplayGuard<2> gate;
  SessionChallenge known, first, second, ignored;
  uint64_t previous = 999;
  check("fence_initially_closed", !fence.accepts("known", 100));
  check("fence_sources_registered", fence.add_source("known") && fence.add_source("rebooting"));
  check("fence_sources_bounded", !fence.add_source("third") && !fence.add_source("known"));
  check("unknown_challenge_rejected", fence.challenge("third", 1, 0, ignored) == SessionChallengeResult::REJECTED);
  check("zero_boot_rejected", fence.challenge("known", 0, 0, ignored) == SessionChallengeResult::REJECTED);
  check("challenge_issued", fence.challenge("known", 100, 10, known) == SessionChallengeResult::ISSUED);
  check("challenge_does_not_authorize", !fence.accepts("known", 100));
  auto wrong = known; ++wrong.receiver_boot_id;
  check("wrong_receiver_rejected", fence.confirm("known", 100, wrong, 11, previous) == SessionConfirmation::REJECTED);
  wrong = known; ++wrong.challenge_id;
  check("wrong_nonce_rejected", fence.confirm("known", 100, wrong, 11, previous) == SessionConfirmation::REJECTED);
  check("wrong_sender_boot_rejected", fence.confirm("known", 101, known, 11, previous) == SessionConfirmation::REJECTED);
  check("confirmation_opens_fence", fence.confirm("known", 100, known, 11, previous) == SessionConfirmation::CHANGED && previous == 0 && fence.accepts("known", 100));
  check("confirmation_idempotent", fence.confirm("known", 100, known, 12, previous) == SessionConfirmation::UNCHANGED && previous == 0);
  check("current_boot_needs_no_new_challenge", fence.challenge("known", 100, 13, ignored) == SessionChallengeResult::CURRENT && ignored.challenge_id == 0);
  check("second_source_confirmed", fence.challenge("rebooting", 1, 20, first) == SessionChallengeResult::ISSUED &&
        fence.confirm("rebooting", 1, first, 21, previous) == SessionConfirmation::CHANGED);
  auto begin = [&](const char *source, uint64_t boot, uint64_t tx) { return gate.begin(source, boot, tx, command, sizeof(command)); };
  auto finish = [&](const char *source, uint64_t boot, uint64_t tx) { return gate.finish(source, boot, tx, command, sizeof(command), {InboundTerminalStatus::SUCCEEDED, nullptr, 0}); };
  check("two_sources_execute", begin("known", 100, 1) == InboundDecision::NEW_COMMAND && finish("known", 100, 1) &&
        begin("rebooting", 1, 1) == InboundDecision::NEW_COMMAND && finish("rebooting", 1, 1));
  check("replacement_challenge_preserves_current", fence.challenge("rebooting", 2, 30, second) == SessionChallengeResult::ISSUED &&
        fence.accepts("rebooting", 1) && !fence.accepts("rebooting", 2));
  check("current_session_cannot_be_released", gate.release_fenced_session(fence, "rebooting", 1) == FencedSessionRelease::NOT_FENCED);
  check("retry_reuses_challenge", fence.challenge("rebooting", 2, 31, ignored) == SessionChallengeResult::REUSED && ignored.challenge_id == second.challenge_id);
  check("verified_replacement", fence.confirm("rebooting", 2, second, 32, previous) == SessionConfirmation::CHANGED && previous == 1);
  check("terminal_session_released", gate.release_fenced_session(fence, "rebooting", 1) == FencedSessionRelease::RELEASED);
  check("old_commands_fenced", !fence.accepts("rebooting", 1) && fence.accepts("rebooting", 2));
  check("new_boot_uses_released_capacity", begin("rebooting", 2, 1) == InboundDecision::NEW_COMMAND && finish("rebooting", 2, 1));
  check("old_confirmation_cannot_reactivate", fence.confirm("rebooting", 1, first, 33, previous) == SessionConfirmation::REJECTED && fence.accepts("rebooting", 2));
  fence.challenge("rebooting", 1, 40, ignored);  // Delayed old request alone is harmless.
  check("delayed_old_request_does_not_switch", fence.confirm("rebooting", 1, first, 41, previous) == SessionConfirmation::REJECTED && fence.accepts("rebooting", 2));
  bool rotations = true;
  for (uint64_t boot = 3; boot <= 100; ++boot) {
    SessionChallenge proof;
    uint32_t now = static_cast<uint32_t>(boot * 20);
    rotations &= fence.challenge("rebooting", boot, now, proof) == SessionChallengeResult::ISSUED;
    rotations &= fence.confirm("rebooting", boot, proof, now + 1, previous) == SessionConfirmation::CHANGED && previous == boot - 1;
    rotations &= gate.release_fenced_session(fence, "rebooting", previous) == FencedSessionRelease::RELEASED;
    rotations &= !fence.accepts("rebooting", previous) && fence.accepts("rebooting", boot);
    rotations &= begin("rebooting", boot, 1) == InboundDecision::NEW_COMMAND && finish("rebooting", boot, 1);
  }
  check("one_hundred_boots_without_exhaustion", rotations);
  check("other_source_survives_rotation", fence.accepts("known", 100) && begin("known", 100, 2) == InboundDecision::NEW_COMMAND && finish("known", 100, 2));
  check("terminal_replay_preserved", begin("known", 100, 2) == InboundDecision::DUPLICATE_TERMINAL);
  VerifiedSessionFence<1> clock(444, 100);
  clock.add_source("clock"); SessionChallenge wrap, expired, renewed;
  clock.challenge("clock", 1, 0xFFFFFFF0U, wrap);
  check("challenge_wrap_safe", clock.confirm("clock", 1, wrap, 16, previous) == SessionConfirmation::CHANGED);
  clock.challenge("clock", 2, 1000, expired);
  check("expired_challenge_rejected", clock.confirm("clock", 2, expired, 1100, previous) == SessionConfirmation::REJECTED && clock.accepts("clock", 1));
  check("expired_retry_gets_new_nonce", clock.challenge("clock", 2, 1100, renewed) == SessionChallengeResult::ISSUED && renewed.challenge_id != expired.challenge_id);
  check("expired_proof_stays_rejected", clock.confirm("clock", 2, expired, 1101, previous) == SessionConfirmation::REJECTED);
  check("renewed_proof_accepted", clock.confirm("clock", 2, renewed, 1101, previous) == SessionConfirmation::CHANGED);
  VerifiedSessionFence<1> restarted(445, 100);
  restarted.add_source("clock"); restarted.challenge("clock", 1, 1, ignored);
  check("receiver_reboot_rejects_old_proof", restarted.confirm("clock", 1, wrap, 2, previous) == SessionConfirmation::REJECTED);
  VerifiedSessionFence<1> pending_fence(555, 100);
  InboundReplayGuard<1> pending;
  pending_fence.add_source("pending");
  pending_fence.challenge("pending", 1, 1, first); pending_fence.confirm("pending", 1, first, 2, previous);
  pending.begin("pending", 1, 1, command, sizeof(command));
  pending_fence.challenge("pending", 2, 3, second); pending_fence.confirm("pending", 2, second, 4, previous);
  check("uncertain_execution_not_released", pending.release_fenced_session(pending_fence, "pending", 1) == FencedSessionRelease::PENDING);
  check("new_boot_waits_for_pending_capacity", pending.begin("pending", 2, 1, command, sizeof(command)) == InboundDecision::FULL);
  check("pending_result_still_completes", pending.finish("pending", 1, 1, command, sizeof(command), {InboundTerminalStatus::SUCCEEDED, nullptr, 0}));
  check("completed_old_execution_can_be_released", pending.release_fenced_session(pending_fence, "pending", 1) == FencedSessionRelease::RELEASED);
  check("capacity_available_after_completion", pending.begin("pending", 2, 1, command, sizeof(command)) == InboundDecision::NEW_COMMAND);
  check("new_pending_duplicate_preserved", pending.begin("pending", 2, 1, command, sizeof(command)) == InboundDecision::DUPLICATE_PENDING);
  VerifiedSessionFence<1> invalid(0, 100);
  check("unconfigured_receiver_fails_closed", !invalid.add_source("pending") && !invalid.accepts("pending", 1));
}
}
