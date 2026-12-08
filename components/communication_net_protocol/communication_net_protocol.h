#pragma once

#include "esphome/core/component.h"
#include "mqtt_source_registry.h"
#ifdef USE_COMMUNICATION_NET_SHARED_BACKGROUND
#include "shared_background_results.h"
#endif
#ifdef USE_COMMUNICATION_NET_STATE_PROVIDERS
#ifndef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
#error "Generic state providers require verified sessions"
#endif
#include "state_provider_registry.h"
#endif
#ifdef USE_COVER_MOTION_PUBLISHER
#include "cover_motion_publication.h"
#endif
#ifdef USE_COMMUNICATION_NET_LIGHT_SUPPLIES
#include "powered_light.h"
#endif
#ifdef USE_COMMUNICATION_NET_ARGUMENT_ACTIONS
#include "argument_actions.h"
#endif
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
#include "transaction_tracker.h"
#endif
#ifdef USE_COMMUNICATION_NET_INBOUND
#ifndef COMMUNICATION_NET_INBOUND_CAPACITY
#define COMMUNICATION_NET_INBOUND_CAPACITY 16
#endif
#include "inbound_route_registry.h"
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
#include "route_admission.h"
#include "esphome/components/espnow_net_protocol/result_codec.h"
#endif
#include "declarative_inbound_binding.h"
#include "cover_completion_lifecycle.h"
#include "passive_inbound_inspector.h"
#endif
#ifdef USE_COMMUNICATION_NET_ESPNOW_OBSERVER
#include "esphome/components/espnow_net_protocol/espnow_net_protocol.h"
#endif
#include "mqtt_command_decoder.h"

#ifdef USE_MQTT
#include "mqtt_wire_transport.h"
#include "mqtt_mailbox.h"
#endif
#ifdef USE_COMMUNICATION_NET_STATE_SNAPSHOT
#include "light_state_snapshot.h"
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
#include "state_observation_server.h"
#endif
#endif

#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
#include <optional>
#include <esp_random.h>
#include "verified_session_codec.h"
#endif

namespace esphome {
namespace communication_net_protocol {

// Optional receive-only MQTT probe. No peer ownership or commands are started.
class CommunicationNetProtocolComponent : public Component
#ifdef USE_COMMUNICATION_NET_ESPNOW_OBSERVER
    , public espnow_net_protocol::NetCommandIdentityObserver
#endif
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
    , public espnow_net_protocol::NetCommandHandler
#endif
{
 public:
#ifdef USE_COMMUNICATION_NET_PROVIDER_CONTROLS
  size_t state_source_slot(const char *source) const {
    if(source)for(size_t i=0;i<session_source_count_;++i)if(std::strcmp(session_sources_[i],source)==0)return i;
    return 8;
  }
#endif
#ifdef USE_COMMUNICATION_NET_SHARED_BACKGROUND
  void configure_shared_background(espnow_net_protocol::EspNowNetProtocolComponent *radio,uint32_t node,uint32_t peer) {
    shared_background_.configure(radio,node,peer);
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
    state_observers_.set_shared_background(&shared_background_);
#endif
  }
  SharedBackgroundResults *shared_background() {return &shared_background_;}
  bool provided_state_background_idle() const {
    for(const auto &slot:normal_executions_)if(!normal_available_(slot))return false;
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
    if(interrupt_active_ || interrupt_radio_result_ready_ || interrupt_mqtt_result_ready_)return false;
#endif
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
    if(state_observers_.pending())return false;
#endif
    return true;
  }
#endif
#ifdef USE_COVER_MOTION_PUBLISHER
  void set_cover_motion_publisher(CoverMotionPublications *publisher) {
    cover_motion_=publisher;
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
    state_observers_.set_motion_publisher(publisher);
#endif
  }
  void add_observer_cover_stream(const char *peer,size_t index) {
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
    state_observers_.add_peer_motion(peer,index);
#endif
  }
#endif
  void set_device_id(const char *device_id) {
    this->device_id_ = device_id;
#ifdef USE_COMMUNICATION_NET_INBOUND
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
    this->route_admission_.set_local_device(device_id);
#endif
#endif
  }
#ifdef USE_COMMUNICATION_NET_ESPNOW_OBSERVER
  void set_espnow_observation_source(
      espnow_net_protocol::EspNowNetProtocolComponent *endpoint) {
    if (endpoint != nullptr) endpoint->set_verified_command_observer(this);
  }
  void on_command_identity(espnow_net_protocol::PeerIndex peer,
                           const espnow_net_protocol::NetCommand &command) override;
#endif
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
  void activate_inbound_executor(
      espnow_net_protocol::EspNowNetProtocolComponent *endpoint) {
    if (endpoint == nullptr) return;
    endpoint->set_command_handler(this);
#ifdef USE_ESPNOW_NET_PROTOCOL_PARALLEL_INBOUND
    endpoint->set_parallel_inbound(true);
#endif
  }
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  void activate_interruptible_inbound_executor(
      espnow_net_protocol::EspNowNetProtocolComponent *endpoint) {
    if (endpoint == nullptr) return;
    endpoint->set_command_handler(this);
#ifdef USE_ESPNOW_NET_PROTOCOL_PARALLEL_INBOUND
    endpoint->set_parallel_inbound(true);
#endif
    endpoint->set_interruptible_inbound(true);
  }
#endif
  espnow_net_protocol::NetCommandHandlerStartStatus start(
      const espnow_net_protocol::NetCommand &command, uint32_t now_ms) override;
  void loop(uint32_t now_ms) override;
  bool has_result() const override;
  bool take_result(espnow_net_protocol::NetResult &result) override;
  bool has_result(uint64_t transaction_id) const override;
  bool take_result(uint64_t transaction_id,
                   espnow_net_protocol::NetResult &result) override;
  bool cancel(uint64_t transaction_id) override;
  void add_mqtt_inbound_source(const char *source, const char *reply_topic) {
    mqtt_sources_valid_ &= mqtt_sources_.add(source, reply_topic);
  }
  void set_mqtt_inbound_execution(const char *source, const char *reply_topic) {
    this->add_mqtt_inbound_source(source, reply_topic);
  }
#endif
#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
  void set_session_challenge_ttl(uint32_t ttl) { session_ttl_ = ttl; }
  void add_session_source(const char *source) {
    if (session_source_count_ >= 8 || source == nullptr) { inbound_routes_valid_ = false; return; }
    session_sources_[session_source_count_++] = source;
  }
#endif
  void setup() override {
#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
    uint64_t boot = (uint64_t(esp_random()) << 32) | esp_random();
    if (boot == 0) boot = 1;
    session_receiver_boot_ = boot;
    session_gate_.emplace(boot, session_ttl_);
    for (size_t i = 0; i < session_source_count_; ++i)
      inbound_routes_valid_ &= session_gate_->add_source(session_sources_[i]);
#endif
#ifdef USE_COMMUNICATION_NET_STATE_SNAPSHOT
    this->state_snapshot_.setup();
#endif
  }
  void loop() override;
  void dump_config() override;
#ifdef USE_COMMUNICATION_NET_STATE_SNAPSHOT
  bool configure_state_snapshot(const char *topic, uint8_t qos, uint32_t interval_ms) {
    return state_snapshot_.configure(topic, qos, interval_ms);
  }
  bool add_snapshot_light_field(const char *field, bool rgb) {
    return state_snapshot_.add_light_field(field, rgb);
  }
  bool add_snapshot_light(light::LightState *state) {
    return state_snapshot_.add_light(state);
  }
  bool add_snapshot_binary_field(const char *field, binary_sensor::BinarySensor *sensor) {
    return state_snapshot_.add_binary_field(field, sensor);
  }
#ifdef USE_COMMUNICATION_NET_STATE_SNAPSHOT_PUSH
  bool configure_state_snapshot_push(
      espnow_net_protocol::EspNowNetProtocolComponent *endpoint,
      const char *peer_id, uint32_t settle_ms, uint32_t min_interval_ms,
      uint32_t startup_quiet_ms, uint32_t startup_spread_ms) {
    return this->state_snapshot_.configure_push(
        endpoint, peer_id, settle_ms, min_interval_ms, startup_quiet_ms,
        startup_spread_ms);
  }
#endif
#endif

#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
  TransactionTracker<4> &transactions() { return this->transactions_; }
#endif
#ifdef USE_COMMUNICATION_NET_INBOUND
  void add_inbound_route(const char *id, const char *resource,
                         const char *command) {
    this->inbound_routes_valid_ &=
        this->inbound_routes_.add(id, resource, command);
  }
  void add_inbound_binding(DeclarativeInboundBinding *binding) {
    if (binding == nullptr || inbound_binding_count_ >= COMMUNICATION_NET_INBOUND_CAPACITY) {
      inbound_routes_valid_ = false;
      return;
    }
    inbound_bindings_[inbound_binding_count_++] = binding;
  }
#ifdef USE_COMMUNICATION_NET_STATE_PROVIDERS
  void set_state_provider_limits(uint32_t node_ms,uint32_t peer_ms) {
    inbound_routes_valid_ &= state_providers_.configure({node_ms,peer_ms});
  }
  void add_state_provider(const char *resource,StateSnapshotProvider *provider,bool controls=false) {
    inbound_routes_valid_ &= state_providers_.add(resource,provider,controls);
  }
#endif
#endif

#ifdef USE_MQTT
  MqttWireTransport &mqtt_wire() { return mqtt_wire_; }
#endif
#if defined(USE_MQTT) && defined(USE_COMMUNICATION_NET_MQTT_LISTENER)
  void set_mqtt_command_topic(const char *topic) {
    this->mqtt_command_topic_ = topic;
  }
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
  void set_mqtt_result_topic(const char *topic) { this->mqtt_result_topic_ = topic; }
  void set_mqtt_outgoing_topic(const char *topic) { this->mqtt_outgoing_topic_ = topic; }
  void set_mqtt_outgoing_target(const char *target) { this->mqtt_outgoing_target_ = target; }
#endif
#ifdef USE_COMMUNICATION_NET_MQTT_COMMAND_PROBE
  uint32_t observed_commands() const { return this->observed_commands_; }
  uint32_t valid_commands() const { return this->valid_commands_; }
  uint32_t rejected_commands() const { return this->rejected_commands_; }
#endif
#endif

#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
  void configure_state_observers(espnow_net_protocol::EspNowNetProtocolComponent *radio,
      uint32_t validity, uint32_t node_interval, uint32_t peer_interval) {
    state_observers_.configure(radio,validity,node_interval,peer_interval);
  }
  void add_state_observer(const char *peer,const char *source) {state_observers_.add_peer(peer,source);}
#endif
 protected:
  const char *device_id_{nullptr};
#ifdef USE_COVER_MOTION_PUBLISHER
  CoverMotionPublications *cover_motion_{nullptr};
#endif
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
  TransactionTracker<4> transactions_{};
#endif
#ifdef USE_COMMUNICATION_NET_INBOUND
  InboundRouteRegistry<COMMUNICATION_NET_INBOUND_CAPACITY> inbound_routes_{};
  bool inbound_routes_valid_{true};
#ifdef USE_COMMUNICATION_NET_STATE_PROVIDERS
  StateProviderRegistry<4,8> state_providers_;
#endif
#ifdef USE_COMMUNICATION_NET_VERIFIED_SESSIONS
  bool session_source_(const char *source) const;
  espnow_net_protocol::NetCommandHandlerStartStatus session_control_(const espnow_net_protocol::NetCommand &command,
      uint32_t now_ms, bool radio);
  std::optional<VerifiedSessionFence<8>> session_gate_;
  const char *session_sources_[8]{};
  size_t session_source_count_{0};
  uint32_t session_ttl_{10000};
  uint64_t session_receiver_boot_{0};
#endif
#ifdef USE_COMMUNICATION_NET_ACTIVE_GATE
  RouteAdmission<8, COMMUNICATION_NET_INBOUND_CAPACITY> route_admission_{nullptr, inbound_routes_};
  const espnow_net_protocol::NetCommand *verified_command_{nullptr};
  espnow_net_protocol::EspNowResultCodec result_codec_{};
  MqttSourceRegistry<8> mqtt_sources_{};
  bool mqtt_sources_valid_{true};
#ifndef COMMUNICATION_NET_NORMAL_EXECUTIONS
#define COMMUNICATION_NET_NORMAL_EXECUTIONS 1
#endif
  static constexpr size_t NORMAL_EXECUTIONS = COMMUNICATION_NET_NORMAL_EXECUTIONS;
  static_assert(NORMAL_EXECUTIONS >= 1 && NORMAL_EXECUTIONS <= 2,
                "Only one or two normal executions are supported");
  struct NormalExecution {
    espnow_net_protocol::NetCommand active_command_{};
    espnow_net_protocol::NetResult inbound_result_{};
    DeclarativeInboundBinding *active_binding_{nullptr};
    uint32_t inbound_started_ms_{0};
    CoverCompletionProgress cover_progress_{};
    uint32_t inbound_timeout_ms_{0};
    bool inbound_expected_on_{false};
    bool inbound_active_{false};
    bool radio_waiting_{false};
    bool mqtt_waiting_{false};
    bool radio_result_ready_{false};
    bool mqtt_result_ready_{false};
  };
  NormalExecution normal_executions_[NORMAL_EXECUTIONS]{};
  NormalExecution *normal_{&normal_executions_[0]};
  struct SelectNormal {
    NormalExecution *&current;
    NormalExecution *previous;
    SelectNormal(NormalExecution *&current, NormalExecution &selected)
        : current(current), previous(current) { current = &selected; }
    ~SelectNormal() { current = previous; }
  };
  bool normal_available_(const NormalExecution &slot) const;
  espnow_net_protocol::NetCommandHandlerStartStatus start_normal_(
      const espnow_net_protocol::NetCommand &command, uint32_t now_ms, bool radio);
  void loop_normal_(uint32_t now_ms);
  void publish_normal_result_();
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  // The STOP lane is shared, not multiplied per normal execution.
  NormalExecution *interrupt_target_{nullptr};
  void loop_interrupt_(uint32_t now_ms);
  espnow_net_protocol::NetCommand interrupt_command_{};
  espnow_net_protocol::NetResult interrupt_result_{};
  DeclarativeInboundBinding *interrupt_binding_{nullptr};
  uint32_t interrupt_started_ms_{0};
  uint32_t interrupt_timeout_ms_{0};
  bool interrupt_expected_on_{false};
  bool interrupt_active_{false};
  bool interrupt_radio_waiting_{false};
  bool interrupt_mqtt_waiting_{false};
  bool interrupt_radio_result_ready_{false};
  bool interrupt_mqtt_result_ready_{false};
#endif
  espnow_net_protocol::NetCommandHandlerStartStatus start_inbound_(
      const espnow_net_protocol::NetCommand &command, uint32_t now_ms,
      bool radio);
  void finish_inbound_(espnow_net_protocol::NetResult result);
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
  void finish_interrupt_(espnow_net_protocol::NetResult result);
  bool command_matches_active_resource_(
      const espnow_net_protocol::NetCommand &command) const;
#endif
  void receive_mqtt_inbound_(const uint8_t *payload, size_t length);
  void publish_inbound_result_();
#endif
  DeclarativeInboundBinding *inbound_bindings_[COMMUNICATION_NET_INBOUND_CAPACITY]{};
  uint8_t inbound_binding_count_{0};
#endif
#ifdef USE_COMMUNICATION_NET_SHARED_BACKGROUND
  SharedBackgroundResults shared_background_{};
  uint8_t shared_background_demand_() const {
    uint8_t demand=0;
    for(const auto &slot:normal_executions_) {
#ifdef USE_COVER_MOTION_PUBLISHER
      if(slot.radio_result_ready_ || slot.mqtt_result_ready_)demand|=REPLY_PENDING;
      else if(!normal_available_(slot))demand|=OPERATIONAL_STATE_PENDING;
#else
      if(!normal_available_(slot))demand|=COMMAND_PENDING;
#endif
    }
#ifdef USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND
    if(interrupt_active_ || interrupt_radio_result_ready_ || interrupt_mqtt_result_ready_)demand|=REPLY_PENDING;
#endif
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
    if(state_observers_.pending())demand|=OPERATIONAL_STATE_PENDING;
#endif
    return demand;
  }
  // Refresh after every return from loop(), including MQTT admission/reply
  // paths; a stale mask must neither allow weather nor manufacture a retry.
  struct SharedDemandRefresh {
    CommunicationNetProtocolComponent &owner;
    ~SharedDemandRefresh() {owner.shared_background_.set_foreground(owner.shared_background_demand_());}
  };
#endif
#ifdef USE_MQTT
  MqttWireTransport mqtt_wire_{};
#endif
#ifdef USE_COMMUNICATION_NET_STATE_SNAPSHOT
  LightStateSnapshot state_snapshot_{};
#ifdef USE_COMMUNICATION_NET_STATE_OBSERVERS
  StateObservationServer state_observers_{};
  espnow_net_protocol::PeerIndex verified_peer_{espnow_net_protocol::INVALID_PEER_INDEX};
#endif
#endif
#if defined(USE_MQTT) && defined(USE_COMMUNICATION_NET_MQTT_LISTENER)
  const char *mqtt_command_topic_{nullptr};
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
  const char *mqtt_result_topic_{nullptr};
  const char *mqtt_outgoing_topic_{nullptr};
  const char *mqtt_outgoing_target_{nullptr};
#endif
  bool mqtt_command_subscription_registered_{false};
#ifdef USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER
  bool mqtt_result_subscription_registered_{false};
  bool mqtt_outgoing_subscription_registered_{false};
#endif
#ifdef USE_COMMUNICATION_NET_MQTT_COMMAND_PROBE
  uint32_t observed_commands_{0};
  uint32_t valid_commands_{0};
  uint32_t rejected_commands_{0};
#endif
#if defined(USE_COMMUNICATION_NET_MQTT_COMMAND_PROBE) || \
    defined(USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER)
  uint8_t canonical_command_[192]{};
#endif
#endif
};

}  // namespace communication_net_protocol
}  // namespace esphome
