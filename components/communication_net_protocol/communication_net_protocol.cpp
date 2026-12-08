#include "communication_net_protocol.h"

#include "esphome/core/log.h"
#include "esphome/core/helpers.h"
#include "mqtt_envelope_decoder.h"
#include "rgb_completion.h"
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
#include "mqtt_result_decoder.h"
#endif
#include <cstring>
#include <cstdio>
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
#include "esphome/components/light/light_state.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/cover/cover.h"
#endif

namespace esphome {
namespace communication_net_protocol {

static const char *const TAG = "communication_net_protocol";

#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
static bool write_cover_state(const cover::Cover *state, espnow_net_protocol::NetStateSnapshot &snapshot) {
  if (state == nullptr || !(state->position >= 0.0f && state->position <= 1.0f)) return false;
  const uint8_t values[2]{static_cast<uint8_t>(state->position * 100.0f + 0.5f),
    static_cast<uint8_t>(state->current_operation == cover::COVER_OPERATION_OPENING ? 1 :
                        state->current_operation == cover::COVER_OPERATION_CLOSING ? 2 : 0)};
  snapshot.completeness = espnow_net_protocol::NetStateCompleteness::COMPLETE;
  return snapshot.schema.assign("cover-state/v1") && snapshot.data.assign(values, sizeof(values));
}
#endif


#ifdef USE_COMMUNICATION_NET_ESPNOW_OBSERVER
void CommunicationNetProtocolComponent::on_command_identity(
    espnow_net_protocol::PeerIndex peer,
    const espnow_net_protocol::NetCommand &command) {
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
  this->verified_command_ = &command;
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
  this->verified_peer_ = peer;
#endif
#else
  uint8_t canonical[192]{};
  size_t length = 0;
  const char *route = nullptr;
  const bool matched = inspect_inbound_command(
      this->inbound_routes_, this->device_id_, command.device_id.c_str(),
      command.resource.c_str(), command.name.c_str(), command.payload.data(),
      command.payload.size(), route, canonical, sizeof(canonical), length);
  ESP_LOGI(TAG,
           "ESP-NOW verified source observed peer=%u tx=%llu route=%s canonical_bytes=%u (no admission or execution)",
           static_cast<unsigned>(peer),
           static_cast<unsigned long long>(command.transaction_id),
           matched ? route : "<unmatched>",
           static_cast<unsigned>(length));
#endif
}
#endif

#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
using NetCommand = espnow_net_protocol::NetCommand;
using NetResult = espnow_net_protocol::NetResult;
using NetStatus = espnow_net_protocol::NetResultStatus;
using NetStart = espnow_net_protocol::NetCommandHandlerStartStatus;

NetStart CommunicationNetProtocolComponent::start(const NetCommand &command,
                                                   uint32_t now_ms) {
  const bool verified = this->verified_command_ == &command;
  this->verified_command_ = nullptr;
  if (!verified) return NetStart::REJECTED;
  return this->start_inbound_(command, now_ms, true);
}

bool CommunicationNetProtocolComponent::normal_available_(const NormalExecution &slot) const {
  return !slot.inbound_active_ && !slot.radio_result_ready_ && !slot.mqtt_result_ready_
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
      && (&slot != this->interrupt_target_ ||
          (!this->interrupt_active_ && !this->interrupt_radio_result_ready_ && !this->interrupt_mqtt_result_ready_))
#endif
      ;
}

NetStart CommunicationNetProtocolComponent::start_inbound_(
    const NetCommand &command, uint32_t now_ms, bool radio) {
  for (const auto &slot : this->normal_executions_) {
    if (!this->normal_available_(slot) && slot.active_command_.transaction_id == command.transaction_id &&
        (slot.active_command_.source_boot_id != command.source_boot_id ||
         std::strcmp(slot.active_command_.source_device_id.c_str(), command.source_device_id.c_str()) != 0))
      return NetStart::BUSY;
  }
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if ((this->interrupt_active_ || this->interrupt_radio_result_ready_ || this->interrupt_mqtt_result_ready_) &&
      this->interrupt_command_.transaction_id == command.transaction_id &&
      (this->interrupt_command_.source_boot_id != command.source_boot_id ||
       std::strcmp(this->interrupt_command_.source_device_id.c_str(), command.source_device_id.c_str()) != 0))
    return NetStart::BUSY;
#endif
  // Declarative execution scopes serialize different routes that share hardware.
  // Same-resource replay and authorized STOP continue through the existing gate.
  const size_t incoming_index = this->inbound_routes_.find_index(command.resource.c_str(), command.name.c_str());
  const auto *incoming_binding = incoming_index < this->inbound_binding_count_ ? this->inbound_bindings_[incoming_index] : nullptr;
  if (incoming_binding != nullptr && incoming_binding->execution_scope() != nullptr) {
    for (const auto &slot : this->normal_executions_) {
      if (this->normal_available_(slot) ||
          std::strcmp(slot.active_command_.resource.c_str(), command.resource.c_str()) == 0) continue;
      const size_t active_index = this->inbound_routes_.find_index(slot.active_command_.resource.c_str(), slot.active_command_.name.c_str());
      const auto *active_binding = active_index < this->inbound_binding_count_ ? this->inbound_bindings_[active_index] : nullptr;
      if (active_binding != nullptr && active_binding->execution_scope() != nullptr &&
          std::strcmp(active_binding->execution_scope(), incoming_binding->execution_scope()) == 0)
        return NetStart::BUSY;
    }
  }
  // Select by existing identity/resource before considering a free lane.
  // Do not construct or copy a large temporary execution on the task stack.
  NormalExecution *selected = nullptr;
  for (auto &slot : this->normal_executions_) {
    if (this->normal_available_(slot)) continue;
    const bool identity = slot.active_command_.transaction_id == command.transaction_id &&
        slot.active_command_.source_boot_id == command.source_boot_id &&
        std::strcmp(slot.active_command_.source_device_id.c_str(), command.source_device_id.c_str()) == 0;
    const bool resource = std::strcmp(slot.active_command_.device_id.c_str(), command.device_id.c_str()) == 0 &&
        std::strcmp(slot.active_command_.resource.c_str(), command.resource.c_str()) == 0;
    if (identity || resource) { selected = &slot; break; }
  }
  if (selected == nullptr)
    for (auto &slot : this->normal_executions_)
      if (this->normal_available_(slot)) { selected = &slot; break; }
  if (selected == nullptr) return NetStart::BUSY;
  SelectNormal guard(this->normal_, *selected);
  return this->start_normal_(command, now_ms, radio);
}

void CommunicationNetProtocolComponent::loop(uint32_t now_ms) {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if (this->interrupt_target_ != nullptr) {
    SelectNormal guard(this->normal_, *this->interrupt_target_);
    this->loop_interrupt_(now_ms);
  }
#endif
  for (auto &slot : this->normal_executions_) {
    SelectNormal guard(this->normal_, slot);
    this->loop_normal_(now_ms);
  }
}

void CommunicationNetProtocolComponent::publish_inbound_result_() {
  for (auto &slot : this->normal_executions_) {
    SelectNormal guard(this->normal_, slot);
    this->publish_normal_result_();
  }
}

#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
bool CommunicationNetProtocolComponent::session_source_(const char *source) const {
  if (source == nullptr) return false;
  for (size_t i = 0; i < session_source_count_; ++i)
    if (std::strcmp(session_sources_[i], source) == 0) return true;
  return false;
}
NetStart CommunicationNetProtocolComponent::session_control_(const NetCommand &command, uint32_t now_ms, bool radio) {
  const char *source = command.source_device_id.c_str();
  if (!session_gate_ || !session_source_(source)) return NetStart::REJECTED;
  SessionChallenge proof;
  bool ready = false;
  if (std::strcmp(command.name.c_str(), "challenge") == 0) {
    const auto status = session_gate_->challenge(source, command.source_boot_id, now_ms, proof);
    if (status == SessionChallengeResult::REJECTED) return NetStart::REJECTED;
    ready = status == SessionChallengeResult::CURRENT;
    if (ready) proof = {session_receiver_boot_, 0};
  } else {
    if (!decode_session_confirmation(command.name.c_str(), proof)) return NetStart::REJECTED;
    uint64_t previous = 0;
    const auto status = session_gate_->confirm(source, command.source_boot_id, proof, now_ms, previous);
    if (status == SessionConfirmation::REJECTED) return NetStart::REJECTED;
    const size_t released = route_admission_.release_fenced_sessions(*session_gate_, source);
    ESP_LOGI(TAG, "Session confirmed source=%s transport=%s released=%u", source, radio ? "esp_now" : "mqtt", unsigned(released));
    ready = true; proof = {session_receiver_boot_, 0};
  }
  uint8_t data[17]{};
  if (!encode_session_reply(ready, proof, data, sizeof(data))) return NetStart::REJECTED;
  NetResult result{};
  result.transaction_id = command.transaction_id; result.status = NetStatus::SUCCEEDED;
  result.execution.started = true;
  result.remote_state.completeness = espnow_net_protocol::NetStateCompleteness::COMPLETE;
  if (!result.remote_state.schema.assign(SESSION_SCHEMA) || !result.remote_state.data.assign(data, sizeof(data)))
    return NetStart::REJECTED;
  normal_->active_command_ = command; normal_->inbound_result_ = result;
  normal_->radio_result_ready_ = radio; normal_->mqtt_result_ready_ = !radio;
  return NetStart::STARTED;
}
#endif

NetStart CommunicationNetProtocolComponent::start_normal_(
    const NetCommand &command, uint32_t now_ms, bool radio) {
  if (!this->inbound_routes_valid_) return NetStart::BUSY;
  CommandArguments arguments{};
  if (!command.valid() || !decode_command_arguments(command.payload.data(), command.payload.size(), arguments))
    return NetStart::INVALID_COMMAND;
#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
  if (device_id_ != nullptr && std::strcmp(command.device_id.c_str(), device_id_) == 0 &&
      is_session_resource(command.resource.c_str())) {
    if (arguments.kind != ArgumentKind::NONE) return NetStart::INVALID_COMMAND;
    return session_control_(command, now_ms, radio);
  }
#endif
#ifdef USE_COMMUNICATION_NET_STATE_SNAPSHOT
  const bool snapshot_query = this->state_snapshot_.configured() &&
      this->device_id_ != nullptr &&
      std::strcmp(command.device_id.c_str(), this->device_id_) == 0 &&
      std::strcmp(command.resource.c_str(), "state/snapshot") == 0 &&
      std::strcmp(command.name.c_str(), "get") == 0;
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
  const bool observation_control = radio && state_observers_.configured() &&
      this->device_id_ != nullptr && std::strcmp(command.device_id.c_str(),this->device_id_)==0 &&
      std::strcmp(command.resource.c_str(),"state/observation/v1")==0;
#else
  const bool observation_control = false;
#endif
#ifdef USE_COVER_MOTION_PUBLISHER
  const int motion_index=cover_motion_!=nullptr && device_id_!=nullptr && std::strcmp(command.device_id.c_str(),device_id_)==0 && std::strcmp(command.name.c_str(),"get")==0 ? cover_motion_->query_index(command.resource.c_str()) : -1;
  const bool motion_query=motion_index>=0;
#else
  const bool motion_query=false;
#endif
  if (snapshot_query || observation_control || motion_query) {
    if (arguments.kind != ArgumentKind::NONE) return NetStart::INVALID_COMMAND;
    if (this->normal_->inbound_active_ || this->normal_->radio_result_ready_ ||
        this->normal_->mqtt_result_ready_
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
        || this->interrupt_active_ || this->interrupt_radio_result_ready_ ||
        this->interrupt_mqtt_result_ready_
#endif
        )
      return NetStart::BUSY;
    NetResult result{};
    result.transaction_id = command.transaction_id;
    result.execution.started = true;
    bool written=false;
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
    if(observation_control) written=state_observers_.control(verified_peer_,command,now_ms,state_snapshot_,result);
    else
#endif
#ifdef USE_COVER_MOTION_PUBLISHER
    if(motion_query)written=cover_motion_->write_motion(size_t(motion_index),result.remote_state);
    else
#endif
      written=this->state_snapshot_.write_remote_state(result.remote_state);
    if (written) {
      result.status = NetStatus::SUCCEEDED;
    } else {
      result.status = NetStatus::FAILED;
      result.error.code = espnow_net_protocol::NetErrorCode::PROTOCOL_ERROR;
      result.error.message.assign("state snapshot exceeds result payload");
    }
    this->normal_->active_command_ = command;
    this->normal_->inbound_result_ = result;
    this->normal_->radio_result_ready_ = radio;
    this->normal_->mqtt_result_ready_ = !radio;
    ESP_LOGI(TAG, "State snapshot query transport=%s tx=%llu result=%u",
             radio ? "esp_now" : "mqtt",
             static_cast<unsigned long long>(command.transaction_id),
             static_cast<unsigned>(result.status));
    return NetStart::STARTED;
  }
#endif
#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
  if (session_source_(command.source_device_id.c_str()) &&
      (!session_gate_ || !session_gate_->accepts(command.source_device_id.c_str(), command.source_boot_id))) {
    ESP_LOGW(TAG, "Inbound session required source=%s transport=%s", command.source_device_id.c_str(), radio ? "esp_now" : "mqtt");
    return NetStart::REJECTED;
  }
#endif
#ifdef USE_COMMUNICATION_NET_STATE_PROVIDERS
  if (device_id_ != nullptr && std::strcmp(command.device_id.c_str(),device_id_)==0 &&
      state_providers_.handles(command.resource.c_str())) {
    size_t peer_slot=8;
    for(size_t i=0;i<session_source_count_;++i)
      if(std::strcmp(session_sources_[i],command.source_device_id.c_str())==0){peer_slot=i;break;}
    const bool authorized=radio && session_gate_ && peer_slot<8 &&
        session_gate_->accepts(command.source_device_id.c_str(),command.source_boot_id);
    bool idle=true;
    for(const auto &slot:normal_executions_)idle &= normal_available_(slot);
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
    idle &= !interrupt_active_ && !interrupt_radio_result_ready_ && !interrupt_mqtt_result_ready_;
#endif
    ProvidedState provided;
    const auto status=state_providers_.query(command.resource.c_str(),command.name.c_str(),arguments.kind==ArgumentKind::NONE,
                                            peer_slot,authorized,idle,now_ms,provided,command.source_boot_id,command.transaction_id);
    if(status==StateQueryResult::BUSY)return NetStart::BUSY;
    if(status==StateQueryResult::UNAUTHORIZED || status==StateQueryResult::NOT_FOUND)return NetStart::REJECTED;
    if(status==StateQueryResult::INVALID_REQUEST)return NetStart::INVALID_COMMAND;
    NetResult result{};result.transaction_id=command.transaction_id;result.execution.started=true;
    const bool written=status==StateQueryResult::READY && result.remote_state.schema.assign(provided.schema) &&
        result.remote_state.data.assign(provided.data,provided.size);
    if(written){result.status=NetStatus::SUCCEEDED;result.remote_state.completeness=espnow_net_protocol::NetStateCompleteness::COMPLETE;}
    else {
      result.status=NetStatus::FAILED;
      result.error.code=status==StateQueryResult::UNAVAILABLE ? espnow_net_protocol::NetErrorCode::TARGET_UNAVAILABLE : espnow_net_protocol::NetErrorCode::PROTOCOL_ERROR;
      result.error.message.assign("state provider unavailable or invalid");
    }
    normal_->active_command_=command;normal_->inbound_result_=result;
    normal_->radio_result_ready_=true;normal_->mqtt_result_ready_=false;
    ESP_LOGI(TAG,"Generic state query resource=%s tx=%llu result=%u",command.resource.c_str(),
             (unsigned long long)command.transaction_id,unsigned(result.status));
    return NetStart::STARTED;
  }
#endif
  const InboundCommandView view{
      command.source_device_id.c_str(), command.source_boot_id,
      command.transaction_id,
      {command.device_id.c_str(), command.resource.c_str(),
       command.name.c_str(), arguments.canonical, arguments.canonical_size}};
  const size_t declared_route_index = this->inbound_routes_.find_index(
      command.resource.c_str(), command.name.c_str());
  DeclarativeInboundBinding *declared_binding =
      declared_route_index < this->inbound_binding_count_
          ? this->inbound_bindings_[declared_route_index]
          : nullptr;
  if (declared_binding != nullptr && !declared_binding->accepts_arguments(arguments))
    return NetStart::INVALID_COMMAND;
  bool interrupt = false;
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  DeclarativeInboundBinding *cycle_stop = nullptr;
#endif
  if (this->normal_->inbound_active_ &&
      command.transaction_id != this->normal_->active_command_.transaction_id) {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
    if (declared_binding != nullptr && declared_binding->interrupt_via_stop() &&
        this->normal_->active_binding_ != nullptr && this->normal_->active_binding_->cover() != nullptr) {
      const auto stop_index = this->inbound_routes_.find_index(command.resource.c_str(), "stop");
      if (stop_index < this->inbound_binding_count_) {
        auto *stop = this->inbound_bindings_[stop_index];
        if (stop != nullptr && stop->interrupts_active() &&
            stop->cover() == this->normal_->active_binding_->cover())
          cycle_stop = stop;
      }
    }
    interrupt = this->normal_->active_binding_ != nullptr &&
                this->normal_->active_binding_->interruptible() &&
                declared_binding != nullptr &&
                (declared_binding->interrupts_active() || cycle_stop != nullptr) &&
                this->command_matches_active_resource_(command);
    const bool same_interrupt = this->interrupt_active_ &&
        command.transaction_id == this->interrupt_command_.transaction_id;
    if (!interrupt || (this->interrupt_active_ && !same_interrupt) ||
        (!same_interrupt && (this->interrupt_radio_result_ready_ || this->interrupt_mqtt_result_ready_)))
      return NetStart::BUSY;
#else
    return NetStart::BUSY;
#endif
  } else if ((this->normal_->radio_result_ready_ || this->normal_->mqtt_result_ready_) &&
             this->normal_->inbound_result_.transaction_id != command.transaction_id) {
    return NetStart::BUSY;
  }
  const char *route = nullptr;
  const InboundDecision decision = this->route_admission_.admit(view, route);
  if (decision == InboundDecision::DUPLICATE_TERMINAL) {
    uint8_t encoded[256]{};
    size_t size = 0;
    InboundTerminalStatus status{};
    NetResult replay{};
    if (!this->route_admission_.replay_terminal(
            view, status, encoded, sizeof(encoded), size) ||
        !this->result_codec_.decode(command.transaction_id, encoded, size,
                                    0, replay)) return NetStart::REJECTED;
    if (radio) {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
      if (interrupt) {
        if (this->interrupt_radio_result_ready_) return NetStart::BUSY;
        this->interrupt_command_ = command;
        this->interrupt_result_ = replay;
        this->interrupt_radio_result_ready_ = true;
        return NetStart::STARTED;
      }
#endif
      if (this->normal_->radio_result_ready_) return NetStart::BUSY;
      this->normal_->active_command_ = command;
      this->normal_->inbound_result_ = replay;
      this->normal_->radio_result_ready_ = true;
    } else {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
      if (interrupt) {
        if (this->interrupt_mqtt_result_ready_) return NetStart::BUSY;
        this->interrupt_command_ = command;
        this->interrupt_result_ = replay;
        this->interrupt_mqtt_result_ready_ = true;
        return NetStart::STARTED;
      }
#endif
      this->normal_->active_command_ = command;
      this->normal_->inbound_result_ = replay;
      this->normal_->mqtt_result_ready_ = true;
    }
    return NetStart::STARTED;
  }
  if (decision == InboundDecision::DUPLICATE_PENDING &&
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
      interrupt && this->interrupt_active_ &&
      command.transaction_id == this->interrupt_command_.transaction_id) {
    this->interrupt_radio_waiting_ |= radio;
    this->interrupt_mqtt_waiting_ |= !radio;
    this->interrupt_result_ = {};
    this->interrupt_result_.transaction_id = command.transaction_id;
    this->interrupt_result_.status = NetStatus::IN_PROGRESS;
    this->interrupt_result_.execution.started = true;
    this->interrupt_result_.execution.has_estimated_completion = true;
    this->interrupt_result_.execution.estimated_completion_ms =
        this->interrupt_timeout_ms_;
    if (radio) this->interrupt_radio_result_ready_ = true;
    else this->interrupt_mqtt_result_ready_ = true;
    return NetStart::STARTED;
  }
  if (decision == InboundDecision::DUPLICATE_PENDING &&
#endif
      this->normal_->inbound_active_ &&
      command.transaction_id == this->normal_->active_command_.transaction_id) {
    this->normal_->radio_waiting_ |= radio;
    this->normal_->mqtt_waiting_ |= !radio;
    this->normal_->inbound_result_ = {};
    this->normal_->inbound_result_.transaction_id = command.transaction_id;
    this->normal_->inbound_result_.status = NetStatus::IN_PROGRESS;
    this->normal_->inbound_result_.execution.started = true;
    this->normal_->inbound_result_.execution.has_estimated_completion = true;
    this->normal_->inbound_result_.execution.estimated_completion_ms =
        this->normal_->inbound_timeout_ms_;
    if (radio) this->normal_->radio_result_ready_ = true;
    else this->normal_->mqtt_result_ready_ = true;
    return NetStart::STARTED;
  }
  if (decision != InboundDecision::NEW_COMMAND) {
    ESP_LOGW(TAG, "Inbound admission rejected source=%s resource=%s command=%s decision=%u", command.source_device_id.c_str(),
             command.resource.c_str(), command.name.c_str(), unsigned(decision));
    return NetStart::REJECTED;
  }
  DeclarativeInboundBinding *binding = declared_binding;
  if (binding == nullptr) {
    (void) this->route_admission_.complete(
        view, {InboundTerminalStatus::REJECTED, nullptr, 0});
    return NetStart::REJECTED;
  }
  if (interrupt) {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
    if (cycle_stop != nullptr) binding = cycle_stop;
    this->interrupt_target_ = this->normal_;
    this->interrupt_command_ = command;
    this->interrupt_binding_ = binding;
    this->interrupt_started_ms_ = now_ms;
    this->interrupt_timeout_ms_ = binding->completion_timeout();
    this->interrupt_radio_waiting_ = radio;
    this->interrupt_mqtt_waiting_ = !radio;
    this->interrupt_active_ = true;
    ESP_LOGI(TAG, "Inbound interrupt route=%s transport=%s tx=%llu active_tx=%llu",
             route, radio ? "esp_now" : "mqtt",
             static_cast<unsigned long long>(command.transaction_id),
             static_cast<unsigned long long>(this->normal_->active_command_.transaction_id));
    // A cycle that interrupted a transaction must never start a new movement.
    // The cover may have reached its target before this request was admitted.
    if (cycle_stop == nullptr || cycle_stop->cover()->current_operation != cover::COVER_OPERATION_IDLE) {
      binding->apply_arguments(arguments);
      binding->trigger(arguments.value, arguments.red, arguments.green, arguments.blue);
    }
    this->interrupt_result_ = {};
    this->interrupt_result_.transaction_id = command.transaction_id;
    this->interrupt_result_.status = NetStatus::IN_PROGRESS;
    this->interrupt_result_.execution.started = true;
    this->interrupt_result_.execution.has_estimated_completion = true;
    this->interrupt_result_.execution.estimated_completion_ms =
        binding->timer_completion() ? binding->completion_delay()
                                    : this->interrupt_timeout_ms_;
    if (radio) this->interrupt_radio_result_ready_ = true;
    else this->interrupt_mqtt_result_ready_ = true;
    return NetStart::STARTED;
#endif
  }
  this->normal_->active_command_ = command;
  this->normal_->active_binding_ = binding;
  this->normal_->inbound_started_ms_ = now_ms;
  this->normal_->cover_progress_ = {};
  this->normal_->inbound_timeout_ms_ = binding->completion_timeout();
  this->normal_->radio_waiting_ = radio;
  this->normal_->mqtt_waiting_ = !radio;
  this->normal_->inbound_active_ = true;
  ESP_LOGI(TAG, "Inbound route=%s transport=%s tx=%llu",
           route, radio ? "esp_now" : "mqtt",
           static_cast<unsigned long long>(command.transaction_id));
  if (binding->light() != nullptr) {
    bool on = binding->light()->current_values.is_on();
    for (size_t i = 0; i < binding->toggle_reference_count(); ++i)
      on |= binding->toggle_reference_at(i)->current_values.is_on();
    this->normal_->inbound_expected_on_ =
        binding->expected() == LightExpectedState::ON ||
        (binding->expected() == LightExpectedState::TOGGLED && !on);
  } else if (binding->binary_sensor() != nullptr) {
    auto *sensor = binding->binary_sensor();
    if (!sensor->has_state()) {
      NetResult unavailable{};
      unavailable.transaction_id = command.transaction_id;
      unavailable.status = NetStatus::FAILED;
      unavailable.error.code = espnow_net_protocol::NetErrorCode::TARGET_UNAVAILABLE;
      unavailable.error.message.assign("binary sensor state unavailable");
      this->finish_inbound_(unavailable);
      return NetStart::STARTED;
    }
    this->normal_->inbound_expected_on_ =
        binding->expected() == LightExpectedState::ON ||
        (binding->expected() == LightExpectedState::TOGGLED && !sensor->state);
  }
  binding->apply_arguments(arguments);
  binding->trigger(arguments.value, arguments.red, arguments.green, arguments.blue);
  if (binding->light() == nullptr && binding->binary_sensor() == nullptr &&
      binding->cover() == nullptr &&
      !binding->timer_completion()) {
    NetResult immediate{};
    immediate.transaction_id = command.transaction_id;
    immediate.status = NetStatus::SUCCEEDED;
    immediate.execution.started = true;
    this->finish_inbound_(immediate);
  } else {
    this->normal_->inbound_result_ = {};
    this->normal_->inbound_result_.transaction_id = command.transaction_id;
    this->normal_->inbound_result_.status = NetStatus::IN_PROGRESS;
    this->normal_->inbound_result_.execution.started = true;
    this->normal_->inbound_result_.execution.has_estimated_completion = true;
    this->normal_->inbound_result_.execution.estimated_completion_ms =
        this->normal_->inbound_timeout_ms_;
    if (radio) this->normal_->radio_result_ready_ = true;
    else this->normal_->mqtt_result_ready_ = true;
  }
  return NetStart::STARTED;
}

#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
void CommunicationNetProtocolComponent::loop_interrupt_(uint32_t now_ms) {
  if (this->interrupt_active_ && this->interrupt_binding_ != nullptr) {
    bool completed = this->interrupt_binding_->timer_completion() &&
        now_ms - this->interrupt_started_ms_ >=
            this->interrupt_binding_->completion_delay();
    if (this->interrupt_binding_->cover() != nullptr) {
      const auto *state = this->interrupt_binding_->cover();
      completed = state->current_operation == cover::COVER_OPERATION_IDLE;
      if (this->interrupt_binding_->cover_expected() == CoverExpectedState::OPEN)
        completed &= state->position >= 0.99f;
      else if (this->interrupt_binding_->cover_expected() == CoverExpectedState::CLOSED)
        completed &= state->position <= 0.01f;
    }
    const bool timed_out = now_ms - this->interrupt_started_ms_ >=
                           this->interrupt_timeout_ms_;
    if (completed || timed_out) {
      NetResult result{};
      result.transaction_id = this->interrupt_command_.transaction_id;
      result.latency_ms = now_ms - this->interrupt_started_ms_;
      result.execution.started = true;
      if (completed) {
        result.status = NetStatus::SUCCEEDED;
        write_cover_state(this->interrupt_binding_->cover(), result.remote_state);
      } else {
        result.status = NetStatus::FAILED;
        result.error.code = espnow_net_protocol::NetErrorCode::TIMED_OUT;
        result.error.message.assign("interrupt completion timed out");
      }
      this->finish_interrupt_(result);
      if (completed && this->normal_->inbound_active_) {
        NetResult interrupted{};
        interrupted.transaction_id = this->normal_->active_command_.transaction_id;
        interrupted.latency_ms = now_ms - this->normal_->inbound_started_ms_;
        interrupted.status = NetStatus::FAILED;
        interrupted.execution.started = true;
        interrupted.error.code =
            espnow_net_protocol::NetErrorCode::INTERRUPTED;
        interrupted.error.message.assign("operation interrupted by command");
        this->finish_inbound_(interrupted);
      }
    }
  }
}
#endif

void CommunicationNetProtocolComponent::loop_normal_(uint32_t now_ms) {
  // Delivery of an ACK must not gate local execution/completion. A terminal
  // result can replace a pending ACK (including while MQTT is disconnected).
  if (!this->normal_->inbound_active_ || this->normal_->active_binding_ == nullptr ||
      (this->normal_->active_binding_->light() == nullptr &&
       this->normal_->active_binding_->binary_sensor() == nullptr &&
       this->normal_->active_binding_->cover() == nullptr &&
       !this->normal_->active_binding_->timer_completion())) return;
  bool completed = false;
  if (this->normal_->active_binding_->timer_completion()) {
    completed = now_ms - this->normal_->inbound_started_ms_ >=
                this->normal_->active_binding_->completion_delay();
  } else if (this->normal_->active_binding_->cover() != nullptr) {
    const auto *state = this->normal_->active_binding_->cover();
    completed = this->normal_->active_binding_->cover_expected() == CoverExpectedState::OBSERVED ||
                state->current_operation == cover::COVER_OPERATION_IDLE;
    if (this->normal_->active_binding_->cover_expected() == CoverExpectedState::OPEN)
      completed &= state->position >= 0.99f;
    else if (this->normal_->active_binding_->cover_expected() == CoverExpectedState::CLOSED)
      completed &= state->position <= 0.01f;
    else if (this->normal_->active_binding_->cover_expected() == CoverExpectedState::POSITION)
      completed &= state->position >= this->normal_->active_binding_->expected_position() - 0.01f &&
                   state->position <= this->normal_->active_binding_->expected_position() + 0.01f;
    uint32_t movement=0;
#ifdef USE_COVER_MOTION_PUBLISHER
    if(cover_motion_!=nullptr)movement=cover_motion_->movement_for(state);
#endif
    if(cover_was_interrupted(this->normal_->cover_progress_,uint8_t(state->current_operation),movement,completed)) {
      NetResult interrupted{};interrupted.transaction_id=this->normal_->active_command_.transaction_id;
      interrupted.execution.started=true;interrupted.latency_ms=now_ms-this->normal_->inbound_started_ms_;
      interrupted.status=NetStatus::FAILED;interrupted.error.code=espnow_net_protocol::NetErrorCode::INTERRUPTED;
      interrupted.error.message.assign("cover changed by another controller");
      write_cover_state(state,interrupted.remote_state);this->finish_inbound_(interrupted);return;
    }
  } else {
    completed = this->normal_->active_binding_->binary_sensor() == nullptr ||
                (this->normal_->active_binding_->binary_sensor()->has_state() &&
                 this->normal_->active_binding_->binary_sensor()->state ==
                     this->normal_->inbound_expected_on_);
    if (this->normal_->active_binding_->expected() != LightExpectedState::OBSERVED)
      for (size_t i = 0; i < this->normal_->active_binding_->light_count(); ++i)
        completed &= this->normal_->active_binding_->light_at(i)->current_values.is_on() ==
                     this->normal_->inbound_expected_on_;
  }
  if (completed && this->normal_->active_binding_->check_rgb()) {
    for (size_t i = 0; i < this->normal_->active_binding_->rgb_light_count(); ++i) {
      const auto &values = this->normal_->active_binding_->rgb_light_at(i)->current_values;
      completed &= rgb_completion_matches(values.get_red(), values.get_green(), values.get_blue(),
          this->normal_->active_binding_->expected_rgb(0),
          this->normal_->active_binding_->expected_rgb(1),
          this->normal_->active_binding_->expected_rgb(2));
    }
  }
  if (completed && this->normal_->active_binding_->check_brightness()) {
    const int expected = (this->normal_->active_binding_->expected_brightness() * 255 + 50) / 100;
    for (size_t i = 0; i < this->normal_->active_binding_->brightness_light_count(); ++i) {
      const auto &values = this->normal_->active_binding_->brightness_light_at(i)->current_values;
      const int actual = static_cast<int>(values.get_brightness() * 255.0f + 0.5f);
      completed &= actual >= expected - 1 && actual <= expected + 1;
    }
  }
  if (completed && this->normal_->active_binding_->expected_effect() != nullptr) {
    for (size_t i = 0; i < this->normal_->active_binding_->effect_light_count(); ++i)
      completed &= std::strcmp(
          this->normal_->active_binding_->effect_light_at(i)->get_effect_name().c_str(),
          this->normal_->active_binding_->expected_effect()) == 0;
  }
  const bool timed_out = now_ms - this->normal_->inbound_started_ms_ >=
                         this->normal_->inbound_timeout_ms_;
  if (!completed && !timed_out) return;
  NetResult result{};
  result.transaction_id = this->normal_->active_command_.transaction_id;
  result.latency_ms = now_ms - this->normal_->inbound_started_ms_;
  result.execution.started = true;
  if (completed) {
    result.status = NetStatus::SUCCEEDED;
    result.remote_state.completeness =
        espnow_net_protocol::NetStateCompleteness::COMPLETE;
    const uint8_t state = (this->normal_->active_binding_->timer_completion() ||
                           this->normal_->active_binding_->cover() != nullptr) ? 0 :
                          this->normal_->active_binding_->binary_sensor() != nullptr
                              ? (this->normal_->active_binding_->binary_sensor()->state ? 1 : 0)
                              : (this->normal_->active_binding_->light()->current_values.is_on() ? 1 : 0);
    if (this->normal_->active_binding_->timer_completion()) {
      result.remote_state.completeness = espnow_net_protocol::NetStateCompleteness::NOT_PROVIDED;
    } else if (this->normal_->active_binding_->cover() != nullptr) {
      if (!write_cover_state(this->normal_->active_binding_->cover(), result.remote_state))
        result.remote_state.completeness = espnow_net_protocol::NetStateCompleteness::NOT_PROVIDED;
    } else if (this->normal_->active_binding_->result_rgb()) {
      const auto &values = this->normal_->active_binding_->light()->current_values;
      const uint8_t rgb[5]{state,
                           static_cast<uint8_t>(values.get_red() * 255.0f + 0.5f),
                           static_cast<uint8_t>(values.get_green() * 255.0f + 0.5f),
                           static_cast<uint8_t>(values.get_blue() * 255.0f + 0.5f),
                           static_cast<uint8_t>(values.get_brightness() * 255.0f + 0.5f)};
      result.remote_state.schema.assign("rgb-state/v1");
      result.remote_state.data.assign(rgb, sizeof(rgb));
    } else {
      result.remote_state.schema.assign("binary-state/v1");
      result.remote_state.data.assign(&state, 1);
    }
  } else {
    result.status = NetStatus::FAILED;
    result.error.code = espnow_net_protocol::NetErrorCode::TIMED_OUT;
    result.error.message.assign("declared completion state not observed");
  }
  this->finish_inbound_(result);
}

void CommunicationNetProtocolComponent::finish_inbound_(NetResult result) {
  espnow_net_protocol::EspNowResultPayload encoded{};
  if (this->result_codec_.encode(result, encoded) &&
      encoded.data.size() <= 256) {
    const auto status = result.status == NetStatus::SUCCEEDED
                            ? InboundTerminalStatus::SUCCEEDED
                            : InboundTerminalStatus::FAILED;
    CommandArguments arguments{};
    if (!decode_command_arguments(this->normal_->active_command_.payload.data(), this->normal_->active_command_.payload.size(), arguments)) return;
    const InboundCommandView view{
        this->normal_->active_command_.source_device_id.c_str(),
        this->normal_->active_command_.source_boot_id,
        this->normal_->active_command_.transaction_id,
        {this->normal_->active_command_.device_id.c_str(),
         this->normal_->active_command_.resource.c_str(),
         this->normal_->active_command_.name.c_str(), arguments.canonical, arguments.canonical_size}};
    (void) this->route_admission_.complete(
        view, {status, encoded.data.data(), encoded.data.size()});
#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
    if (session_gate_) route_admission_.release_fenced_sessions(*session_gate_, view.source_id);
#endif
  }
  this->normal_->inbound_active_ = false;
  this->normal_->active_binding_ = nullptr;
  ESP_LOGI(TAG, "Inbound completed tx=%llu result=%u",
           static_cast<unsigned long long>(result.transaction_id),
           static_cast<unsigned>(result.status));
  this->normal_->inbound_result_ = result;
  this->normal_->radio_result_ready_ = this->normal_->radio_waiting_;
  this->normal_->mqtt_result_ready_ = this->normal_->mqtt_waiting_;
}

#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
bool CommunicationNetProtocolComponent::command_matches_active_resource_(
    const NetCommand &command) const {
  return this->normal_->inbound_active_ &&
      std::strcmp(command.device_id.c_str(),
                  this->normal_->active_command_.device_id.c_str()) == 0 &&
      std::strcmp(command.resource.c_str(),
                  this->normal_->active_command_.resource.c_str()) == 0;
}

void CommunicationNetProtocolComponent::finish_interrupt_(NetResult result) {
  espnow_net_protocol::EspNowResultPayload encoded{};
  if (this->result_codec_.encode(result, encoded) && encoded.data.size() <= 256) {
    const auto status = result.status == NetStatus::SUCCEEDED
                            ? InboundTerminalStatus::SUCCEEDED
                            : InboundTerminalStatus::FAILED;
    CommandArguments arguments{};
    if (!decode_command_arguments(this->interrupt_command_.payload.data(), this->interrupt_command_.payload.size(), arguments)) return;
    const InboundCommandView view{
        this->interrupt_command_.source_device_id.c_str(),
        this->interrupt_command_.source_boot_id,
        this->interrupt_command_.transaction_id,
        {this->interrupt_command_.device_id.c_str(),
         this->interrupt_command_.resource.c_str(),
         this->interrupt_command_.name.c_str(), arguments.canonical, arguments.canonical_size}};
    (void) this->route_admission_.complete(
        view, {status, encoded.data.data(), encoded.data.size()});
#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
    if (session_gate_) route_admission_.release_fenced_sessions(*session_gate_, view.source_id);
#endif
  }
  this->interrupt_active_ = false;
  this->interrupt_binding_ = nullptr;
  ESP_LOGI(TAG, "Inbound interrupt completed tx=%llu result=%u",
           static_cast<unsigned long long>(result.transaction_id),
           static_cast<unsigned>(result.status));
  this->interrupt_result_ = result;
  this->interrupt_radio_result_ready_ = this->interrupt_radio_waiting_;
  this->interrupt_mqtt_result_ready_ = this->interrupt_mqtt_waiting_;
}
#endif

bool CommunicationNetProtocolComponent::has_result() const {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if (this->interrupt_radio_result_ready_) return true;
#endif
  for (const auto &slot : this->normal_executions_)
    if (slot.radio_result_ready_) return true;
  return false;
}

bool CommunicationNetProtocolComponent::has_result(uint64_t id) const {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if (this->interrupt_radio_result_ready_ && this->interrupt_result_.transaction_id == id) return true;
#endif
  for (const auto &slot : this->normal_executions_)
    if (slot.radio_result_ready_ && slot.inbound_result_.transaction_id == id) return true;
  return false;
}

bool CommunicationNetProtocolComponent::take_result(NetResult &result) {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if (this->interrupt_radio_result_ready_)
    return this->take_result(this->interrupt_result_.transaction_id, result);
#endif
  for (const auto &slot : this->normal_executions_)
    if (slot.radio_result_ready_) return this->take_result(slot.inbound_result_.transaction_id, result);
  return false;
}

bool CommunicationNetProtocolComponent::take_result(uint64_t id, NetResult &result) {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if (this->interrupt_radio_result_ready_ && this->interrupt_result_.transaction_id == id) {
    result = this->interrupt_result_;
    this->interrupt_radio_result_ready_ = false;
    if (result.status != NetStatus::IN_PROGRESS) this->interrupt_radio_waiting_ = false;
    return true;
  }
#endif
  for (auto &slot : this->normal_executions_) {
    if (!slot.radio_result_ready_ || slot.inbound_result_.transaction_id != id) continue;
    result = slot.inbound_result_;
    slot.radio_result_ready_ = false;
    if (result.status != NetStatus::IN_PROGRESS) slot.radio_waiting_ = false;
    return true;
  }
  return false;
}

bool CommunicationNetProtocolComponent::cancel(uint64_t id) {
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if (this->interrupt_active_ && this->interrupt_command_.transaction_id == id) {
    this->interrupt_active_ = false;
    this->interrupt_binding_ = nullptr;
    return true;
  }
#endif
  for (auto &slot : this->normal_executions_) {
    if (!slot.inbound_active_ || slot.active_command_.transaction_id != id) continue;
    // Keep the admission identity reserved; the physical action may have happened.
    slot.inbound_active_ = false;
    slot.active_binding_ = nullptr;
    return true;
  }
  return false;
}

void CommunicationNetProtocolComponent::receive_mqtt_inbound_(
    const uint8_t *payload, size_t length) {
  uint8_t canonical[192]{};
  size_t canonical_size = 0;
  MqttCommandFields fields{};
  if (!decode_mqtt_command_envelope(
          payload, length, this->device_id_, canonical, sizeof(canonical),
          canonical_size, nullptr, nullptr, nullptr, &fields) ||
      !this->mqtt_sources_valid_ ||
      !this->mqtt_sources_.accepts(fields.source, fields.reply_topic) ||
      fields.source_boot_id == 0 || fields.timeout_ms == 0) {
    ESP_LOGW(TAG, "Inbound MQTT envelope rejected");
    return;
  }
  NetCommand command{};
  command.transaction_id = fields.transaction_id;
  command.source_boot_id = fields.source_boot_id;
  command.timeout_ms = fields.timeout_ms;
  if (!command.source_device_id.assign(fields.source) ||
      !command.device_id.assign(fields.device) ||
      !command.resource.assign(fields.resource) ||
      !command.name.assign(fields.action) ||
      !command.payload.assign(fields.arguments_json, fields.arguments_json_size))
    return;
  const NetStart status = this->start_inbound_(command, millis(), false);
  if (status != NetStart::STARTED) {
    char result[256]{};
    const int size = std::snprintf(
        result, sizeof(result),
        "{\"transaction_id\":\"%llu\",\"result\":\"rejected\","
        "\"execution\":{\"started\":false},\"error\":{"
        "\"code\":\"remote_rejected\",\"message\":\"command rejected by executor\","
        "\"retryable\":false}}",
        static_cast<unsigned long long>(fields.transaction_id));
    if (size > 0 && static_cast<size_t>(size) < sizeof(result))
      this->mqtt_wire_.publish(this->mqtt_sources_.reply_for(fields.source),
                               reinterpret_cast<const uint8_t *>(result),
                               static_cast<size_t>(size));
  }
}

void CommunicationNetProtocolComponent::publish_normal_result_() {
  if (!this->mqtt_sources_valid_) return;
  const NetCommand *owner = nullptr;
  NetResult *selected = nullptr;
  bool *ready = nullptr;
  bool *waiting = nullptr;
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  // Publish the stop response first; the interrupted operation follows on the
  // next cooperative loop iteration.
  if (this->interrupt_mqtt_result_ready_) {
    owner = &this->interrupt_command_;
    selected = &this->interrupt_result_;
    ready = &this->interrupt_mqtt_result_ready_;
    waiting = &this->interrupt_mqtt_waiting_;
  } else
#endif
  if (this->normal_->mqtt_result_ready_) {
    owner = &this->normal_->active_command_;
    selected = &this->normal_->inbound_result_;
    ready = &this->normal_->mqtt_result_ready_;
    waiting = &this->normal_->mqtt_waiting_;
  }
  if (selected == nullptr || owner == nullptr) return;
  const char *reply_topic = this->mqtt_sources_.reply_for(owner->source_device_id.c_str());
  if (reply_topic == nullptr) {
    // A radio-only origin has no MQTT response route. Do not leak its result to another controller.
    *ready = false;
    *waiting = false;
    return;
  }
  const NetResult &result = *selected;
  const char *status = result.status == NetStatus::SUCCEEDED ? "succeeded" :
                       result.status == NetStatus::IN_PROGRESS ? "in_progress" :
                       result.status == NetStatus::REJECTED ? "rejected" : "failed";
  char payload[704]{};
  int size = 0;
  if (result.status == NetStatus::IN_PROGRESS) {
    size = std::snprintf(payload, sizeof(payload),
                         "{\"transaction_id\":\"%llu\",\"result\":\"in_progress\","
                         "\"execution\":{\"started\":true,\"estimated_completion_ms\":%u}}",
                         static_cast<unsigned long long>(result.transaction_id),
                         static_cast<unsigned>(result.execution.estimated_completion_ms));
  } else if (result.status == NetStatus::SUCCEEDED) {
    const auto &remote = result.remote_state;
    const bool on = remote.data.size() >= 1 && remote.data.data()[0] == 1;
    if ((std::strcmp(remote.schema.c_str(), "state-fields/v1") == 0 ||
         std::strcmp(remote.schema.c_str(), "state-fields/v2") == 0 ||
         std::strcmp(remote.schema.c_str(), "cover-motion/v1") == 0 ||
         std::strcmp(remote.schema.c_str(), "session/v1") == 0) &&
        remote.data.size() != 0) {
      static constexpr char DIGITS[] = "0123456789abcdef";
      size = std::snprintf(payload, sizeof(payload),
                           "{\"transaction_id\":\"%llu\",\"result\":\"succeeded\","
                           "\"execution\":{\"started\":true},\"remote_state\":{"
                           "\"complete\":true,\"schema\":\"%s\","
                           "\"data_hex\":\"",
                           static_cast<unsigned long long>(result.transaction_id),
                           remote.schema.c_str());
      if (size > 0) {
        size_t used = static_cast<size_t>(size);
        for (size_t index = 0; index < remote.data.size() &&
                               used + 2 < sizeof(payload); ++index) {
          payload[used++] = DIGITS[remote.data.data()[index] >> 4U];
          payload[used++] = DIGITS[remote.data.data()[index] & 0x0FU];
        }
        if (used + 3 < sizeof(payload)) {
          payload[used++] = '\"';
          payload[used++] = '}';
          payload[used++] = '}';
          payload[used] = '\0';
          size = static_cast<int>(used);
        } else {
          size = -1;
        }
      }
    } else if (std::strcmp(remote.schema.c_str(), "cover-state/v1") == 0 && remote.data.size() == 2) {
      const auto *state = remote.data.data();
      size = std::snprintf(payload, sizeof(payload),
                           "{\"transaction_id\":\"%llu\",\"result\":\"succeeded\","
                           "\"execution\":{\"started\":true},\"remote_state\":{"
                           "\"complete\":true,\"schema\":\"cover-state/v1\",\"data_hex\":\"%02x%02x\",\"value\":{\"position\":%u,\"operation\":%u}}}",
                           static_cast<unsigned long long>(result.transaction_id),
                           static_cast<unsigned>(state[0]), static_cast<unsigned>(state[1]),
                           static_cast<unsigned>(state[0]), static_cast<unsigned>(state[1]));
    } else if (std::strcmp(remote.schema.c_str(), "rgb-state/v1") == 0 &&
        remote.data.size() == 5) {
      const uint8_t *rgb = remote.data.data();
      size = std::snprintf(payload, sizeof(payload),
                           "{\"transaction_id\":\"%llu\",\"result\":\"succeeded\","
                           "\"execution\":{\"started\":true},\"remote_state\":{"
                           "\"complete\":true,\"value\":{\"on\":%s,\"red\":%u,"
                           "\"green\":%u,\"blue\":%u,\"brightness\":%u}}}",
                           static_cast<unsigned long long>(result.transaction_id),
                           on ? "true" : "false", rgb[1], rgb[2], rgb[3], rgb[4]);
    } else {
      size = std::snprintf(payload, sizeof(payload),
                           "{\"transaction_id\":\"%llu\",\"result\":\"succeeded\","
                           "\"execution\":{\"started\":true},\"remote_state\":{"
                           "\"complete\":true,\"value\":{\"on\":%s}}}",
                           static_cast<unsigned long long>(result.transaction_id),
                           on ? "true" : "false");
    }
  } else {
    const char *error = result.error.code ==
                                espnow_net_protocol::NetErrorCode::INTERRUPTED
                            ? "interrupted" : result.error.code ==
                                espnow_net_protocol::NetErrorCode::TARGET_UNAVAILABLE
                            ? "target_unavailable" : "timed_out";
    const char *message = result.error.code ==
                                  espnow_net_protocol::NetErrorCode::INTERRUPTED
                              ? "operation interrupted by command"
                              : result.error.code ==
                                  espnow_net_protocol::NetErrorCode::TARGET_UNAVAILABLE
                              ? "target unavailable"
                              : "declared completion timed out";
    size = std::snprintf(payload, sizeof(payload),
                         "{\"transaction_id\":\"%llu\",\"result\":\"%s\","
                         "\"execution\":{\"started\":%s},\"error\":{"
                         "\"code\":\"%s\",\"message\":\"%s\","
                         "\"retryable\":false}}",
                         static_cast<unsigned long long>(result.transaction_id), status,
                         result.execution.started ? "true" : "false", error,
                         message);
  }
  if (size > 0 && static_cast<size_t>(size) < sizeof(payload) &&
      this->mqtt_wire_.publish(reply_topic,
                               reinterpret_cast<const uint8_t *>(payload),
                               static_cast<size_t>(size))) {
    *ready = false;
    if (result.status != NetStatus::IN_PROGRESS) *waiting = false;
  }
}
#endif

void CommunicationNetProtocolComponent::loop() {
#ifdef USE_COMMUNICATION_NET_SHARED_BACKGROUND
  uint8_t background_demand=0;
  for(const auto &slot:normal_executions_) {
#ifdef USE_COVER_MOTION_PUBLISHER
    if(slot.radio_result_ready_ || slot.mqtt_result_ready_)background_demand|=REPLY_PENDING;
#else
    if(!normal_available_(slot))background_demand|=COMMAND_PENDING;
#endif
  }
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  if(interrupt_active_ || interrupt_radio_result_ready_ || interrupt_mqtt_result_ready_)background_demand|=REPLY_PENDING;
#endif
  shared_background_.poll(background_demand);
#endif
#ifdef USE_COMMUNICATION_NET_STATE_SNAPSHOT
  this->state_snapshot_.loop(millis(), this->mqtt_wire_);
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
  bool observation_idle=true;
  for(const auto &slot:normal_executions_) {
#ifdef USE_COVER_MOTION_PUBLISHER
    observation_idle &= !slot.radio_result_ready_ && !slot.mqtt_result_ready_;
#else
    observation_idle &= normal_available_(slot);
#endif
  }
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  observation_idle &= !interrupt_active_ && !interrupt_radio_result_ready_ && !interrupt_mqtt_result_ready_;
#endif
  state_observers_.loop(millis(),state_snapshot_,observation_idle);
#endif
#endif
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
  this->loop(millis());
  this->publish_inbound_result_();
#endif
#if defined(USE_MQTT) && defined(USE_COMMUNICATION_NET_MQTT_LISTENER)
  if (this->mqtt_command_topic_ && !this->mqtt_command_subscription_registered_) {
    this->mqtt_command_subscription_registered_ =
        this->mqtt_wire_.subscribe(this->mqtt_command_topic_);
    if (this->mqtt_command_subscription_registered_)
      ESP_LOGI(TAG, "MQTT command observation subscribed");
    return;
  }
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
  if (this->mqtt_result_topic_ && !this->mqtt_result_subscription_registered_) {
    this->mqtt_result_subscription_registered_ =
        this->mqtt_wire_.subscribe(this->mqtt_result_topic_);
    if (this->mqtt_result_subscription_registered_)
      ESP_LOGI(TAG, "MQTT result observation subscribed");
    return;
  }
  if (this->mqtt_outgoing_topic_ && !this->mqtt_outgoing_subscription_registered_) {
    this->mqtt_outgoing_subscription_registered_ =
        this->mqtt_wire_.subscribe(this->mqtt_outgoing_topic_);
    if (this->mqtt_outgoing_subscription_registered_)
      ESP_LOGI(TAG, "MQTT outgoing command observation subscribed");
    return;
  }
  if (this->mqtt_outgoing_topic_) {
    this->transactions_.expire(millis());
    TransactionEvent event{};
    (void) this->transactions_.take_event(event);
  }
#endif
  const char *received_topic = nullptr;
  const uint8_t *received_payload = nullptr;
  size_t payload_length = 0;
  if (this->mqtt_wire_.peek_received(received_topic, received_payload,
                                     payload_length)) {
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
    if (this->mqtt_result_topic_ &&
        std::strcmp(received_topic, this->mqtt_result_topic_) == 0) {
      MqttResultObservation result{};
      if (!decode_mqtt_result(received_payload, payload_length, result)) {
        ESP_LOGD(TAG, "MQTT result rejected bytes=%u (observation only)",
                 static_cast<unsigned>(payload_length));
      } else {
        const auto correlation = this->transactions_.observe_result(
            result.transaction_id, result.stage, millis());
        ESP_LOGI(TAG, "MQTT result observed id=%llu stage=%u correlation=%u (observation only)",
                 static_cast<unsigned long long>(result.transaction_id),
                 static_cast<unsigned>(result.stage), static_cast<unsigned>(correlation));
      }
      this->mqtt_wire_.release_received();
      return;
    }
    if (this->mqtt_outgoing_topic_ &&
        std::strcmp(received_topic, this->mqtt_outgoing_topic_) == 0) {
      MqttCommandIdentity identity{};
      size_t canonical_length = 0;
      if (decode_mqtt_command_envelope(
              received_payload, payload_length, this->mqtt_outgoing_target_,
              this->canonical_command_, sizeof(this->canonical_command_),
              canonical_length, &identity, this->device_id_, this->mqtt_result_topic_)) {
        const bool tracked = this->transactions_.begin(
            identity.transaction_id, identity.source_boot_id, millis(), 30000);
        ESP_LOGI(TAG, "MQTT outgoing command observed id=%llu tracked=%s (not executed)",
                 static_cast<unsigned long long>(identity.transaction_id),
                 tracked ? "YES" : "NO");
      } else {
        ESP_LOGD(TAG, "MQTT outgoing command rejected bytes=%u (observation only)",
                 static_cast<unsigned>(payload_length));
      }
      this->mqtt_wire_.release_received();
      return;
    }
#endif
    if (!this->mqtt_command_topic_ ||
        std::strcmp(received_topic, this->mqtt_command_topic_) != 0) {
      this->mqtt_wire_.release_received();
      return;
    }
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
    if (!this->mqtt_sources_.empty()) {
      this->receive_mqtt_inbound_(received_payload, payload_length);
      this->mqtt_wire_.release_received();
      return;
    }
#endif
#ifdef USE_COMMUNICATION_NET_MQTT_COMMAND_PROBE
    ++this->observed_commands_;
    ESP_LOGD(TAG, "MQTT command observed bytes=%u count=%u (not executed)",
             static_cast<unsigned>(payload_length),
             static_cast<unsigned>(this->observed_commands_));
    size_t canonical_length = 0;
    if (decode_mqtt_command_envelope(received_payload, payload_length,
                                     this->device_id_, this->canonical_command_,
                                     sizeof(this->canonical_command_), canonical_length) ||
        decode_mqtt_command_probe(received_payload, payload_length,
                                  this->device_id_, this->canonical_command_,
                                  sizeof(this->canonical_command_), canonical_length)) {
      ++this->valid_commands_;
      ESP_LOGI(TAG, "MQTT canonical command validated bytes=%u count=%u (not executed)",
               static_cast<unsigned>(canonical_length),
               static_cast<unsigned>(this->valid_commands_));
    } else {
      ++this->rejected_commands_;
      ESP_LOGD(TAG, "MQTT probe payload rejected count=%u (not executed)",
               static_cast<unsigned>(this->rejected_commands_));
    }
#endif
    this->mqtt_wire_.release_received();
  }
#endif
}

void CommunicationNetProtocolComponent::dump_config() {
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
  ESP_LOGCONFIG(TAG, "Communication NetProtocol: inbound executor enabled");
  ESP_LOGCONFIG(TAG, "  CC2 normal lanes=%u lane_bytes=%u receiver_bytes=%u",
                static_cast<unsigned>(NORMAL_EXECUTIONS), static_cast<unsigned>(sizeof(NormalExecution)),
                static_cast<unsigned>(sizeof(*this)));
#else
  ESP_LOGCONFIG(TAG, "Communication NetProtocol: FOUNDATION ONLY (routing disabled)");
#endif
  ESP_LOGCONFIG(TAG, "  Device ID: %s", this->device_id_ == nullptr ? "" : this->device_id_);
#ifdef USE_COMMUNICATION_NET_INBOUND
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
  ESP_LOGCONFIG(TAG, "  Inbound route declarations: %u (executor enabled)",
#else
  ESP_LOGCONFIG(TAG, "  Inbound route declarations: %u (dispatch disabled)",
#endif
                static_cast<unsigned>(this->inbound_routes_.size()));
  if (!this->inbound_routes_valid_)
    ESP_LOGE(TAG, "Inbound route registration failed");
#else
  ESP_LOGCONFIG(TAG, "  Inbound route declarations: 0 (dispatch disabled)");
#endif
#if defined(USE_MQTT) && defined(USE_COMMUNICATION_NET_MQTT_LISTENER)
#ifdef USE_COMMUNICATION_NET_MQTT_COMMAND_PROBE
  ESP_LOGCONFIG(TAG, "  MQTT command observation: %s",
                this->mqtt_command_topic_ == nullptr ? "DISABLED" : "RECEIVE ONLY");
#elif defined(USE_COMMUNICATION_NET_ACTIVE_GATE)
  ESP_LOGCONFIG(TAG, "  MQTT command endpoint: %s",
                this->mqtt_command_topic_ == nullptr ? "DISABLED" : "EXECUTOR");
#endif
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
  ESP_LOGCONFIG(TAG, "  MQTT result observation: %s",
                this->mqtt_result_topic_ == nullptr ? "DISABLED" : "RECEIVE ONLY");
  ESP_LOGCONFIG(TAG, "  MQTT outgoing command observation: %s",
                this->mqtt_outgoing_topic_ == nullptr ? "DISABLED" : "RECEIVE ONLY");
#endif
#endif
}

}  // namespace communication_net_protocol
}  // namespace esphome
