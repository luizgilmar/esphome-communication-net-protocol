"""Declarative cross-transport application commands."""

import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome import automation
from esphome.components import binary_sensor, cover, light
from esphome.const import CONF_ID, CONF_LIGHT_ID, CONF_TIMEOUT, CONF_TRIGGER_ID
from .snapshot_limits import MAX_FIELDS as SNAPSHOT_MAX_FIELDS, validate_snapshot_budget

CODEOWNERS = ["@project-maintainers"]

def _validate_observer_peers(config):
    observers=config.get("state_snapshot", {}).get("observers")
    if not observers:
        return config
    radio=fv.full_config.get().get("espnow_net_protocol", {})
    peers={peer["id"]: peer for peer in radio.get("peers", [])}
    for observer in observers["peers"]:
        if observer.get("cover_resources") and not fv.full_config.get().get("cover_motion_publisher"):
            raise cv.Invalid("Cover stream interests require a configured motion publisher")
        peer=peers.get(observer["peer"])
        if peer is None or peer.get("application_source_id") != observer["source"]:
            raise cv.Invalid("observer peer/source must match radio application_source_id")
        if "lmk" not in peer:
            raise cv.Invalid("observer peers require encrypted ESP-NOW (lmk)")
    return config

def _validate_session_peers(config):
    _validate_observer_peers(config)
    sessions = config.get("inbound", {}).get("verified_sessions")
    if not sessions:
        return config
    radio = fv.full_config.get().get("espnow_net_protocol", {})
    encrypted_sources = {p.get("application_source_id") for p in radio.get("peers", []) if "lmk" in p}
    for source in sessions["sources"]:
        if source not in encrypted_sources:
            raise cv.Invalid("Verified session sources require an encrypted peer with matching application_source_id")
    return config

FINAL_VALIDATE_SCHEMA = _validate_session_peers

def AUTO_LOAD(config):
    # Sharing command model headers must not pull actuator implementations into
    # the transmitter. Delay-only inbound execution still dereferences these
    # types in the compiled executor, so it needs their core implementations.
    if config.get("library_only", False):
        return []
    if "inbound" in config or "state_snapshot" in config or "light_supplies" in config:
        return ["light", "binary_sensor", "cover"]
    return []

CONF_DEVICE_ID = "device_id"
CONF_MQTT = "mqtt"
CONF_MQTT_ID = "mqtt_id"
CONF_COMMAND_PREFIX = "command_prefix"
CONF_RESULT_PREFIX = "result_prefix"
CONF_SESSION_PREFIX = "session_prefix"
CONF_ESP_NOW = "esp_now"
CONF_ESPNOW_NET_PROTOCOL_ID = "espnow_net_protocol_id"
CONF_OBSERVE_INBOUND = "observe_inbound"
CONF_EXECUTE_INBOUND = "execute_inbound"
CONF_COMMAND_TARGET = "command_target"
CONF_SOURCE_ID = "source_id"
CONF_SOURCES = "sources"
CONF_REPLY_TOPIC = "reply_topic"
CONF_POLICIES = "policies"
CONF_TRANSPORTS = "transports"
CONF_DESTINATIONS = "destinations"
CONF_POLICY = "policy"
CONF_ESPNOW_PEER = "espnow_peer"
CONF_MQTT_TARGET = "mqtt_target"
CONF_LISTEN_COMMANDS = "listen_commands"
CONF_LISTEN_RESULTS = "listen_results"
CONF_OBSERVE_OUTGOING_TARGET = "observe_outgoing_target"
CONF_INBOUND = "inbound"
CONF_BINDINGS = "bindings"
CONF_RESOURCE = "resource"
CONF_COMMAND = "command"
CONF_COMPLETION = "completion"
CONF_ARGUMENTS = "arguments"
CONF_RGB_FROM_ARGUMENTS = "rgb_from_arguments"
CONF_BRIGHTNESS_FROM_ARGUMENTS = "brightness_from_arguments"
CONF_EXPECTED = "expected"
CONF_ADDITIONAL_LIGHT_IDS = "additional_light_ids"
CONF_TOGGLE_REFERENCE_LIGHT_IDS = "toggle_reference_light_ids"
CONF_RGB_LIGHT_IDS = "rgb_light_ids"
CONF_RESULT_RGB = "result_rgb"
CONF_RGB = "rgb"
CONF_BRIGHTNESS = "brightness"
CONF_BRIGHTNESS_LIGHT_IDS = "brightness_light_ids"
CONF_EFFECT = "effect"
CONF_EFFECT_LIGHT_IDS = "effect_light_ids"
CONF_STATE_SNAPSHOT = "state_snapshot"
CONF_TOPIC = "topic"
CONF_QOS = "qos"
CONF_INTERVAL = "interval"
CONF_FIELDS = "fields"
CONF_PUSH = "push"
CONF_SETTLE = "settle"
CONF_MIN_INTERVAL = "min_interval"
CONF_STARTUP_QUIET = "startup_quiet"
CONF_STARTUP_SPREAD = "startup_spread"
CONF_FIELD = "field"
CONF_LIGHT_IDS = "light_ids"
CONF_BINARY_SENSOR_ID = "binary_sensor_id"
CONF_COVER_ID = "cover_id"
CONF_DELAY = "delay"
CONF_INTERRUPTIBLE = "interruptible"
CONF_INTERRUPTS_ACTIVE = "interrupts_active"

communication_ns = cg.esphome_ns.namespace("communication_net_protocol")
CommunicationNetProtocolComponent = communication_ns.class_(
    "CommunicationNetProtocolComponent", cg.Component
)
StateSnapshotProvider = communication_ns.class_("StateSnapshotProvider")
DeclarativeInboundBinding = communication_ns.class_(
    "DeclarativeInboundBinding", automation.Trigger.template(cg.uint16, cg.uint8, cg.uint8, cg.uint8)
)
LightSupplyGroup = communication_ns.class_("LightSupplyGroup")
ReleaseLightSupplyAction = communication_ns.class_("ReleaseLightSupplyAction", automation.Action)


def _validate_light_supply(config):
    names = [str(member) for member in config["members"]]
    if len(names) != len(set(names)):
        raise cv.Invalid("Light supply members must be unique")
    if str(config["supply_id"]) in names:
        raise cv.Invalid("A light supply cannot be its own member")
    return config


LIGHT_SUPPLY_SCHEMA = cv.All(cv.Schema({
    cv.Required(CONF_ID): cv.declare_id(LightSupplyGroup),
    cv.Required("supply_id"): cv.use_id(light.LightState),
    cv.Required("members"): cv.All(cv.ensure_list(cv.use_id(light.LightState)), cv.Length(min=1, max=16)),
}), _validate_light_supply)

LightExpectedState = communication_ns.enum("LightExpectedState", is_class=True)
CoverExpectedState = communication_ns.enum("CoverExpectedState", is_class=True)
ArgumentKind = communication_ns.enum("ArgumentKind", is_class=True)
ARGUMENT_KINDS = {"none": ArgumentKind.NONE, "value": ArgumentKind.VALUE, "rgb": ArgumentKind.RGB}
LIGHT_EXPECTED_STATES = {
    "on": LightExpectedState.ON,
    "off": LightExpectedState.OFF,
    "toggled": LightExpectedState.TOGGLED,
    "observed": LightExpectedState.OBSERVED,
}
COVER_EXPECTED_STATES = {
    "open": CoverExpectedState.OPEN,
    "closed": CoverExpectedState.CLOSED,
    "idle": CoverExpectedState.IDLE,
    "position": CoverExpectedState.POSITION,
    "observed": CoverExpectedState.OBSERVED,
}


def _identifier(maximum, label):
    def validate(value):
        value = cv.string_strict(value)
        if not value or len(value) > maximum or any(c.isspace() for c in value):
            raise cv.Invalid(f"{label} must contain 1 to {maximum} non-whitespace characters")
        return value

    return validate


def _effect_name(value):
    value = cv.string_strict(value)
    if not value or len(value) > 63 or "\x00" in value:
        raise cv.Invalid("effect name must contain 1 to 63 characters")
    return value


def _prefix(value):
    value = cv.string_strict(value)
    if (not value or len(value) > 95 or value.startswith("/") or
            value.endswith("/") or "//" in value or
            any(c in value for c in ("+", "#", "\x00"))):
        raise cv.Invalid("MQTT prefix must be 1 to 95 characters without wildcards or empty levels")
    return value


def _topic_segment(maximum, label):
    identifier = _identifier(maximum, label)

    def validate(value):
        value = identifier(value)
        if any(c in value for c in ("/", "+", "#", "\x00")):
            raise cv.Invalid(f"{label} must be a single MQTT topic segment")
        return value

    return validate


def _mqtt_id(value):
    # ESPHome owns MQTT client creation. Resolve its ID in the runtime-binding
    # milestone; accepting a string here cannot accidentally start a client.
    return _identifier(63, "mqtt_id")(value)


MQTT_SCHEMA = cv.Schema({
    cv.Required(CONF_MQTT_ID): _mqtt_id,
    cv.Optional(CONF_LISTEN_COMMANDS, default=False): cv.boolean,
    cv.Optional(CONF_EXECUTE_INBOUND, default=False): cv.boolean,
    cv.Optional(CONF_COMMAND_TARGET): _topic_segment(63, "command_target"),
    cv.Optional(CONF_SOURCE_ID): _topic_segment(63, "source_id"),
    cv.Optional(CONF_REPLY_TOPIC): _prefix,
    cv.Optional(CONF_SOURCES, default=[]): cv.All(cv.ensure_list(cv.Schema({
        cv.Required(CONF_SOURCE_ID): _topic_segment(63, "source_id"),
        cv.Required(CONF_REPLY_TOPIC): _prefix,
    })), cv.Length(max=8)),
    cv.Optional(CONF_LISTEN_RESULTS, default=False): cv.boolean,
    cv.Optional(CONF_OBSERVE_OUTGOING_TARGET): _topic_segment(63, "observe_outgoing_target"),
    cv.Optional(CONF_COMMAND_PREFIX, default="tx/commands"): _prefix,
    cv.Optional(CONF_RESULT_PREFIX, default="tx/results"): _prefix,
    cv.Optional(CONF_SESSION_PREFIX, default="tx/sessions"): _prefix,
})

ESPNOW_SCHEMA = cv.Schema({
    cv.Required(CONF_ESPNOW_NET_PROTOCOL_ID): cv.use_id(cg.Component),
    cv.Optional(CONF_OBSERVE_INBOUND, default=False): cv.boolean,
    cv.Optional(CONF_EXECUTE_INBOUND, default=False): cv.boolean,
})

POLICY_SCHEMA = cv.Schema({
    cv.Required(CONF_ID): _identifier(31, "policy id"),
    cv.Required(CONF_TRANSPORTS): cv.All(
        cv.ensure_list(cv.one_of(CONF_MQTT, CONF_ESP_NOW, lower=True)),
        cv.Length(min=1, max=2),
    ),
})

DESTINATION_SCHEMA = cv.Schema({
    cv.Required(CONF_ID): _topic_segment(63, "destination id"),
    cv.Required(CONF_POLICY): _identifier(31, "policy id"),
    cv.Optional(CONF_MQTT_TARGET): _topic_segment(63, "mqtt_target"),
    cv.Optional(CONF_ESPNOW_PEER): _identifier(63, "espnow_peer"),
})

def _validate_light_completion(config):
    targets = sum(key in config for key in (
        CONF_LIGHT_ID, CONF_BINARY_SENSOR_ID, CONF_COVER_ID, CONF_DELAY
    ))
    if CONF_LIGHT_ID not in config and (config.get(CONF_RGB_FROM_ARGUMENTS, False) or config.get(CONF_BRIGHTNESS_FROM_ARGUMENTS, False)):
        raise cv.Invalid("argument light completion requires light_id")
    if targets != 1:
        raise cv.Invalid(
            "completion requires exactly one of light_id, binary_sensor_id, cover_id or delay"
        )
    if CONF_BINARY_SENSOR_ID in config and any(key in config for key in (
        CONF_ADDITIONAL_LIGHT_IDS, CONF_TOGGLE_REFERENCE_LIGHT_IDS, CONF_RGB,
        CONF_RGB_LIGHT_IDS, CONF_BRIGHTNESS, CONF_BRIGHTNESS_LIGHT_IDS,
        CONF_EFFECT, CONF_EFFECT_LIGHT_IDS, CONF_RESULT_RGB,
    )):
        raise cv.Invalid("binary sensor completion cannot use light options")
    if CONF_DELAY in config and any(key in config for key in (
        CONF_EXPECTED, CONF_ADDITIONAL_LIGHT_IDS, CONF_TOGGLE_REFERENCE_LIGHT_IDS,
        CONF_RGB, CONF_RGB_LIGHT_IDS, CONF_BRIGHTNESS,
        CONF_BRIGHTNESS_LIGHT_IDS, CONF_EFFECT, CONF_EFFECT_LIGHT_IDS,
        CONF_RESULT_RGB,
    )):
        raise cv.Invalid("delay completion cannot use light options")
    if CONF_COVER_ID in config:
        if str(config.get(CONF_EXPECTED, "")).lower() not in COVER_EXPECTED_STATES:
            raise cv.Invalid("cover completion requires expected: open, closed or idle")
        if any(key in config for key in (
            CONF_ADDITIONAL_LIGHT_IDS, CONF_TOGGLE_REFERENCE_LIGHT_IDS,
            CONF_RGB, CONF_RGB_LIGHT_IDS, CONF_BRIGHTNESS,
            CONF_BRIGHTNESS_LIGHT_IDS, CONF_EFFECT, CONF_EFFECT_LIGHT_IDS,
            CONF_RESULT_RGB,
        )):
            raise cv.Invalid("cover completion cannot use light options")
    elif str(config.get(CONF_EXPECTED, "toggled")).lower() not in LIGHT_EXPECTED_STATES:
        raise cv.Invalid("light completion requires expected: on, off or toggled")
    if (CONF_RGB in config or config.get(CONF_RGB_FROM_ARGUMENTS, False)) != (CONF_RGB_LIGHT_IDS in config):
        raise cv.Invalid("rgb and rgb_light_ids must be configured together")
    if (CONF_BRIGHTNESS in config or config.get(CONF_BRIGHTNESS_FROM_ARGUMENTS, False)) != (CONF_BRIGHTNESS_LIGHT_IDS in config):
        raise cv.Invalid("brightness and brightness_light_ids must be configured together")
    if (CONF_EFFECT in config) != (CONF_EFFECT_LIGHT_IDS in config):
        raise cv.Invalid("effect and effect_light_ids must be configured together")
    # Run before cv.enum converts the YAML string to a C++ enum expression.
    if (CONF_RGB in config or config.get(CONF_RGB_FROM_ARGUMENTS, False)) and str(config.get(CONF_EXPECTED, "toggled")).lower() != "on":
        raise cv.Invalid("RGB completion requires expected: on")
    if (CONF_BRIGHTNESS in config or config.get(CONF_BRIGHTNESS_FROM_ARGUMENTS, False)) and str(config.get(CONF_EXPECTED, "toggled")).lower() != "on":
        raise cv.Invalid("brightness completion requires expected: on")
    if CONF_EFFECT in config and str(config.get(CONF_EXPECTED, "toggled")).lower() != "on":
        raise cv.Invalid("effect completion requires expected: on")
    return config


LIGHT_COMPLETION_SCHEMA = cv.All(_validate_light_completion, cv.Schema({
    cv.Optional(CONF_LIGHT_ID): cv.use_id(light.LightState),
    cv.Optional(CONF_BINARY_SENSOR_ID): cv.use_id(binary_sensor.BinarySensor),
    cv.Optional(CONF_COVER_ID): cv.use_id(cover.Cover),
    cv.Optional(CONF_DELAY): cv.positive_time_period_milliseconds,
    cv.Optional(CONF_ADDITIONAL_LIGHT_IDS): cv.All(
        cv.ensure_list(cv.use_id(light.LightState)), cv.Length(min=1, max=3)
    ),
    cv.Optional(CONF_TOGGLE_REFERENCE_LIGHT_IDS): cv.All(
        cv.ensure_list(cv.use_id(light.LightState)), cv.Length(min=1, max=3)
    ),
    cv.Optional(CONF_EXPECTED, default="toggled"): cv.one_of(
        "on", "off", "toggled", "open", "closed", "idle", "position", "observed", lower=True
    ),
    cv.Optional(CONF_TIMEOUT, default="2s"):
        cv.positive_time_period_milliseconds,
    cv.Optional(CONF_RGB): cv.Schema({
        cv.Required("red"): cv.int_range(min=0, max=255),
        cv.Required("green"): cv.int_range(min=0, max=255),
        cv.Required("blue"): cv.int_range(min=0, max=255),
    }),
    cv.Optional(CONF_RGB_LIGHT_IDS): cv.All(
        cv.ensure_list(cv.use_id(light.LightState)), cv.Length(min=1, max=3)
    ),
    cv.Optional(CONF_RESULT_RGB, default=False): cv.boolean,
    cv.Optional(CONF_RGB_FROM_ARGUMENTS, default=False): cv.boolean,
    cv.Optional(CONF_BRIGHTNESS_FROM_ARGUMENTS, default=False): cv.boolean,
    cv.Optional(CONF_BRIGHTNESS): cv.int_range(min=1, max=100),
    cv.Optional(CONF_BRIGHTNESS_LIGHT_IDS): cv.All(
        cv.ensure_list(cv.use_id(light.LightState)), cv.Length(min=1, max=3)
    ),
    cv.Optional(CONF_EFFECT): _effect_name,
    cv.Optional(CONF_EFFECT_LIGHT_IDS): cv.All(
        cv.ensure_list(cv.use_id(light.LightState)), cv.Length(min=1, max=3)
    ),
}))

INBOUND_BINDING_SCHEMA = automation.validate_automation({
    cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(DeclarativeInboundBinding),
    cv.Required(CONF_ID): _identifier(31, "inbound binding id"),
    cv.Required(CONF_RESOURCE): _identifier(63, "resource"),
    cv.Optional("execution_scope"): _identifier(63, "execution_scope"),
    cv.Required(CONF_COMMAND): _identifier(63, "command"),
    cv.Optional(CONF_ARGUMENTS, default={}): cv.Schema({
        cv.Optional("type", default="none"): cv.one_of(*ARGUMENT_KINDS, lower=True),
        cv.Optional("min", default=0): cv.int_range(min=0, max=65535),
        cv.Optional("max", default=65535): cv.int_range(min=0, max=65535),
    }),
    cv.Optional(CONF_INTERRUPTIBLE, default=False): cv.boolean,
    cv.Optional(CONF_INTERRUPTS_ACTIVE, default=False): cv.boolean,
    cv.Optional("interrupt_via_stop", default=False): cv.boolean,
    cv.Optional(CONF_COMPLETION): LIGHT_COMPLETION_SCHEMA,
}, single=True)

INBOUND_SCHEMA = cv.Schema({
    cv.Optional("normal_executions", default=1): cv.int_range(min=1, max=2),
    cv.Optional("verified_sessions"): cv.Schema({
        cv.Required("sources"): cv.All(cv.ensure_list(_topic_segment(63, "session source")), cv.Length(min=1, max=8)),
        cv.Optional("challenge_timeout", default="10s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(milliseconds=1), max=cv.TimePeriod(milliseconds=60000))),
    }),
    # Normal actuator lists retain their 1..64 contract. The distinct empty
    # alternative is admitted only for explicit state providers by _validate.
    cv.Required(CONF_BINDINGS): cv.Any(
        cv.All(cv.ensure_list(INBOUND_BINDING_SCHEMA), cv.Length(min=1, max=64)),
        cv.All(cv.ensure_list(INBOUND_BINDING_SCHEMA), cv.Length(min=0, max=0)),
    ),
})


def _validate_snapshot_field(config):
    if (CONF_LIGHT_IDS in config) == (CONF_BINARY_SENSOR_ID in config):
        raise cv.Invalid("snapshot field requires either light_ids or binary_sensor_id")
    if config.get(CONF_RGB, False) and CONF_LIGHT_IDS not in config:
        raise cv.Invalid("rgb snapshot requires light_ids")
    return config


def _snapshot_field_name(value):
    value = cv.string_strict(value)
    if (not value or len(value) > 31 or not value[0].isascii() or
            not value[0].islower() or
            any(not (char.isascii() and (char.islower() or char.isdigit() or
                                        char == "_")) for char in value)):
        raise cv.Invalid("snapshot field must be lowercase ASCII letters, digits or underscores")
    return value


def _snapshot_budget(fields):
    try:
        return validate_snapshot_budget(fields)
    except ValueError as err:
        raise cv.Invalid(str(err)) from err


SNAPSHOT_FIELD_SCHEMA = cv.All(cv.Schema({
    cv.Required(CONF_FIELD): _snapshot_field_name,
    cv.Optional(CONF_LIGHT_IDS): cv.All(
        cv.ensure_list(cv.use_id(light.LightState)), cv.Length(min=1, max=3)
    ),
    cv.Optional(CONF_BINARY_SENSOR_ID): cv.use_id(binary_sensor.BinarySensor),
    cv.Optional(CONF_RGB, default=False): cv.boolean,
}), _validate_snapshot_field)

STATE_SNAPSHOT_SCHEMA = cv.Schema({
    cv.Required(CONF_TOPIC): _prefix,
    cv.Optional(CONF_QOS, default=1): cv.int_range(min=0, max=2),
    cv.Optional(CONF_INTERVAL, default="500ms"): cv.positive_time_period_milliseconds,
    cv.Optional(CONF_PUSH): cv.Schema({
        cv.Required(CONF_ESPNOW_PEER): _identifier(63, "espnow push peer"),
        cv.Optional(CONF_SETTLE, default="300ms"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_MIN_INTERVAL, default="1s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_STARTUP_QUIET, default="5s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_STARTUP_SPREAD, default="30s"): cv.positive_time_period_milliseconds,
    }),
    cv.Optional("observers"): cv.Schema({
        cv.Required("peers"): cv.All(cv.ensure_list(cv.Schema({
            cv.Required("peer"): _identifier(63, "observer peer"),
            cv.Required("source"): _identifier(63, "observer source"),
            cv.Optional("cover_resources", default=[]): cv.All(cv.ensure_list(_identifier(63, "cover resource")), cv.Length(max=8)),
        })), cv.Length(min=1,max=8)),
        cv.Optional("validity", default="60s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(milliseconds=30000),max=cv.TimePeriod(milliseconds=300000))),
        cv.Optional("node_interval", default="1s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(milliseconds=500),max=cv.TimePeriod(milliseconds=10000))),
        cv.Optional("peer_interval", default="2s"): cv.All(cv.positive_time_period_milliseconds, cv.Range(min=cv.TimePeriod(milliseconds=1000),max=cv.TimePeriod(milliseconds=10000))),
    }),
    cv.Required(CONF_FIELDS): cv.All(
        cv.ensure_list(SNAPSHOT_FIELD_SCHEMA), cv.Length(min=1, max=SNAPSHOT_MAX_FIELDS),
        _snapshot_budget
    ),
})


def _validate(config):
    esp_now = config.get(CONF_ESP_NOW)
    mqtt = config.get(CONF_MQTT)
    sessions = config.get(CONF_INBOUND, {}).get("verified_sessions")
    providers = config.get("state_providers", [])
    if "shared_background" in config and (not esp_now or not esp_now.get(CONF_EXECUTE_INBOUND) or CONF_INBOUND not in config):
        raise cv.Invalid("Shared background requires an active inbound radio executor")
    if "shared_background" in config and CONF_PUSH in config.get(CONF_STATE_SNAPSHOT,{}):
        raise cv.Invalid("Shared background cannot coexist with legacy direct snapshot push; use observers")
    if providers:
        if not sessions or not esp_now or not esp_now.get(CONF_EXECUTE_INBOUND):
            raise cv.Invalid("State providers require active encrypted radio and verified_sessions")
        resources = [item["resource"] for item in providers]
        if len(set(resources)) != len(resources):
            raise cv.Invalid("State provider resources must be unique")
        if any(binding[CONF_RESOURCE] in resources for binding in config[CONF_INBOUND][CONF_BINDINGS]):
            raise cv.Invalid("State providers must not overlap actuator bindings")
    elif CONF_INBOUND in config and not config[CONF_INBOUND][CONF_BINDINGS]:
        raise cv.Invalid("Empty inbound bindings require explicit state_providers")
    if sessions:
        if not mqtt or not mqtt.get(CONF_EXECUTE_INBOUND) or not esp_now or not esp_now.get(CONF_EXECUTE_INBOUND):
            raise cv.Invalid("Verified sessions require active MQTT and ESP-NOW inbound execution")
        configured_sources = {item[CONF_SOURCE_ID] for item in mqtt[CONF_SOURCES]}
        if CONF_SOURCE_ID in mqtt:
            configured_sources.add(mqtt[CONF_SOURCE_ID])
        if len(set(sessions["sources"])) != len(sessions["sources"]) or not set(sessions["sources"]) <= configured_sources:
            raise cv.Invalid("Verified session sources must be unique configured MQTT sources")
    for binding in config.get(CONF_INBOUND, {}).get(CONF_BINDINGS, []):
        if binding[CONF_RESOURCE] == "protocol/session/v1":
            raise cv.Invalid("protocol/session/v1 is reserved for session control")
    if mqtt:
        if (CONF_SOURCE_ID in mqtt) != (CONF_REPLY_TOPIC in mqtt):
            raise cv.Invalid("source_id and reply_topic must be configured together")
        sources = list(mqtt[CONF_SOURCES])
        if CONF_SOURCE_ID in mqtt:
            sources.append({CONF_SOURCE_ID: mqtt[CONF_SOURCE_ID], CONF_REPLY_TOPIC: mqtt[CONF_REPLY_TOPIC]})
        if len(sources) > 8:
            raise cv.Invalid("at most eight MQTT execution sources are supported")
        if len({s[CONF_SOURCE_ID] for s in sources}) != len(sources):
            raise cv.Invalid("MQTT execution source_id must be unique")
        if len({s[CONF_REPLY_TOPIC] for s in sources}) != len(sources):
            raise cv.Invalid("MQTT execution reply_topic must be unique")
        if any('+' in s[CONF_REPLY_TOPIC] or '#' in s[CONF_REPLY_TOPIC] for s in sources):
            raise cv.Invalid("execution reply topics must not contain wildcards")
    active = (esp_now and esp_now[CONF_EXECUTE_INBOUND]) or (mqtt and mqtt[CONF_EXECUTE_INBOUND])
    if active:
        if not esp_now or not mqtt or not mqtt[CONF_EXECUTE_INBOUND] or CONF_INBOUND not in config:
            raise cv.Invalid("execute_inbound currently requires MQTT, ESP-NOW and inbound.bindings")
        if mqtt and mqtt[CONF_EXECUTE_INBOUND] and (not mqtt[CONF_LISTEN_COMMANDS] or
                not (mqtt.get(CONF_SOURCES) or
                     (CONF_SOURCE_ID in mqtt and CONF_REPLY_TOPIC in mqtt)) or
                CONF_COMMAND_TARGET not in mqtt):
            raise cv.Invalid("MQTT execution requires listen_commands, command_target, source_id and reply_topic")
        if not esp_now[CONF_OBSERVE_INBOUND]:
            raise cv.Invalid("ESP-NOW execution requires observe_inbound: true for verified peer identity")
        for binding in config[CONF_INBOUND][CONF_BINDINGS]:
            if CONF_COMPLETION not in binding:
                raise cv.Invalid("active inbound bindings require completion")
    if esp_now and esp_now[CONF_OBSERVE_INBOUND] and CONF_INBOUND not in config:
        raise cv.Invalid("esp_now.observe_inbound requires inbound.bindings")
    if mqtt and CONF_OBSERVE_OUTGOING_TARGET in mqtt and not mqtt[CONF_LISTEN_RESULTS]:
        raise cv.Invalid("observe_outgoing_target requires listen_results: true")
    if CONF_STATE_SNAPSHOT in config:
        if mqtt is None:
            raise cv.Invalid("state_snapshot requires mqtt")
        observers=config[CONF_STATE_SNAPSHOT].get("observers")
        if observers:
            if not esp_now or not esp_now[CONF_EXECUTE_INBOUND]:
                raise cv.Invalid("state_snapshot.observers requires active ESP-NOW execution")
            if CONF_PUSH in config[CONF_STATE_SNAPSHOT]:
                raise cv.Invalid("observers and legacy push cannot share background sender")
            if len({p["peer"] for p in observers["peers"]}) != len(observers["peers"]):
                raise cv.Invalid("observer peers must be unique")
        fields = [field[CONF_FIELD] for field in config[CONF_STATE_SNAPSHOT][CONF_FIELDS]]
        if len(set(fields)) != len(fields):
            raise cv.Invalid("state_snapshot fields must be unique")
        if CONF_PUSH in config[CONF_STATE_SNAPSHOT] and esp_now is None:
            raise cv.Invalid("state_snapshot.push requires esp_now")
    if CONF_INBOUND in config:
        names, routes = set(), set()
        bindings = config[CONF_INBOUND][CONF_BINDINGS]
        for binding in bindings:
            name = binding[CONF_ID]
            route = (binding[CONF_RESOURCE], binding[CONF_COMMAND])
            completion = binding.get(CONF_COMPLETION, {})
            arguments = binding[CONF_ARGUMENTS]
            _validate_argument_actions(binding.get("then", []), arguments)
            if arguments["min"] > arguments["max"]:
                raise cv.Invalid(f"binding {name} arguments.min exceeds max")
            if completion.get(CONF_RGB_FROM_ARGUMENTS, False) and arguments["type"] != "rgb":
                raise cv.Invalid(f"binding {name} RGB completion requires rgb arguments")
            if completion.get(CONF_BRIGHTNESS_FROM_ARGUMENTS, False) and (
                    arguments["type"] != "value" or arguments["min"] < 1 or arguments["max"] > 100):
                raise cv.Invalid(f"binding {name} brightness requires value arguments in 1..100")
            if completion.get(CONF_EXPECTED) == "position" and (
                    arguments["type"] != "value" or arguments["max"] > 100):
                raise cv.Invalid(f"binding {name} position requires value arguments in 0..100")
            if CONF_RGB in completion and completion.get(CONF_RGB_FROM_ARGUMENTS, False):
                raise cv.Invalid(f"binding {name} cannot use static and argument RGB completion together")
            if CONF_BRIGHTNESS in completion and completion.get(CONF_BRIGHTNESS_FROM_ARGUMENTS, False):
                raise cv.Invalid(f"binding {name} cannot use static and argument brightness completion together")
            if name in names or route in routes:
                raise cv.Invalid(f"duplicate inbound binding: {name} {route}")
            names.add(name)
            routes.add(route)
            if binding[CONF_INTERRUPTIBLE] and binding[CONF_INTERRUPTS_ACTIVE]:
                raise cv.Invalid(f"binding {name} cannot be both interruptible and an interrupt")
            if binding[CONF_INTERRUPTS_ACTIVE] and binding[CONF_COMMAND] != "stop":
                raise cv.Invalid(f"interrupt binding {name} must use command: stop")
            if (binding[CONF_INTERRUPTS_ACTIVE] and
                    CONF_DELAY not in completion and
                    CONF_COVER_ID not in completion):
                raise cv.Invalid(
                    f"interrupt binding {name} requires delay or cover completion"
                )
            if (CONF_DELAY in completion and
                    completion[CONF_TIMEOUT].total_milliseconds <=
                    completion[CONF_DELAY].total_milliseconds):
                raise cv.Invalid(
                    f"binding {name} completion timeout must exceed delay"
                )
        for binding in bindings:
            if binding["interrupt_via_stop"]:
                if (binding[CONF_COMMAND] != "cycle" or binding[CONF_ARGUMENTS]["type"] != "none"
                        or binding[CONF_INTERRUPTS_ACTIVE] or binding[CONF_INTERRUPTIBLE]):
                    raise cv.Invalid("interrupt_via_stop requires a normal argument-free cycle")
                if not any(candidate[CONF_RESOURCE] == binding[CONF_RESOURCE]
                           and candidate[CONF_COMMAND] == "stop"
                           and candidate[CONF_INTERRUPTS_ACTIVE]
                           and CONF_COVER_ID in candidate.get(CONF_COMPLETION, {})
                           and candidate[CONF_COMPLETION].get(CONF_EXPECTED) == "idle"
                           for candidate in bindings):
                    raise cv.Invalid("interrupt_via_stop requires an interrupting stop with idle cover completion")
            if binding[CONF_INTERRUPTS_ACTIVE] and not any(
                candidate[CONF_INTERRUPTIBLE] and
                candidate[CONF_RESOURCE] == binding[CONF_RESOURCE]
                for candidate in bindings
            ):
                raise cv.Invalid(
                    f"interrupt binding {binding[CONF_ID]} has no interruptible route for its resource"
                )
    supplies = [str(group["supply_id"]) for group in config.get("light_supplies", [])]
    if len(supplies) != len(set(supplies)):
        raise cv.Invalid("Each light supply must have one complete membership group")
    configured = {name for name in (CONF_MQTT, CONF_ESP_NOW) if name in config}
    policies = {}
    for policy in config[CONF_POLICIES]:
        name = policy[CONF_ID]
        if name in policies:
            raise cv.Invalid(f"duplicate policy id: {name}")
        transports = policy[CONF_TRANSPORTS]
        if len(set(transports)) != len(transports):
            raise cv.Invalid(f"duplicate transport in policy: {name}")
        if not set(transports).issubset(configured):
            raise cv.Invalid(f"policy {name} uses an unconfigured transport")
        policies[name] = transports

    destinations = set()
    for destination in config[CONF_DESTINATIONS]:
        name = destination[CONF_ID]
        if name in destinations:
            raise cv.Invalid(f"duplicate destination id: {name}")
        destinations.add(name)
        policy_name = destination[CONF_POLICY]
        if policy_name not in policies:
            raise cv.Invalid(f"destination {name} references unknown policy: {policy_name}")
        for transport in policies[policy_name]:
            target_key = CONF_MQTT_TARGET if transport == CONF_MQTT else CONF_ESPNOW_PEER
            if target_key not in destination:
                raise cv.Invalid(f"destination {name} requires {target_key} for policy {policy_name}")
    return config


def _state_provider_resource(value):
    value = cv.string_strict(value)
    if (not value.startswith("state/") or not 6 < len(value) <= 63 or
            value in ("state/snapshot", "state/observation/v1") or
            any(c not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/_-." for c in value)):
        raise cv.Invalid("Use a distinct state/ resource up to 63 ASCII characters")
    return value

STATE_PROVIDER_SCHEMA = cv.Schema({
    cv.Required("resource"): _state_provider_resource,
    cv.Required("provider_id"): cv.use_id(StateSnapshotProvider),
    cv.Optional("controls",default=False): cv.boolean,
})

CONFIG_SCHEMA = cv.All(
    cv.Schema({
        cv.GenerateID(): cv.declare_id(CommunicationNetProtocolComponent),
        cv.Required(CONF_DEVICE_ID): _topic_segment(63, "device_id"),
        cv.Optional(CONF_MQTT): MQTT_SCHEMA,
        cv.Optional(CONF_ESP_NOW): ESPNOW_SCHEMA,
        cv.Optional(CONF_INBOUND): INBOUND_SCHEMA,
        cv.Optional(CONF_STATE_SNAPSHOT): STATE_SNAPSHOT_SCHEMA,
        cv.Optional("shared_background"): cv.Schema({
            cv.Optional("node_interval",default="2s"): cv.All(cv.positive_time_period_milliseconds,cv.Range(min=cv.TimePeriod(milliseconds=100),max=cv.TimePeriod(seconds=60))),
            cv.Optional("peer_interval",default="5s"): cv.All(cv.positive_time_period_milliseconds,cv.Range(min=cv.TimePeriod(milliseconds=100),max=cv.TimePeriod(seconds=60))),
        }),
        cv.Optional("state_providers", default=[]): cv.All(cv.ensure_list(STATE_PROVIDER_SCHEMA),cv.Length(max=4)),
        cv.Optional("state_provider_limits",default={}): cv.Schema({
            cv.Optional("node_interval",default="2s"): cv.All(cv.positive_time_period_milliseconds,cv.Range(min=cv.TimePeriod(milliseconds=100),max=cv.TimePeriod(seconds=60))),
            cv.Optional("peer_interval",default="5s"): cv.All(cv.positive_time_period_milliseconds,cv.Range(min=cv.TimePeriod(milliseconds=100),max=cv.TimePeriod(seconds=60))),
        }),
        cv.Optional("light_supplies", default=[]): cv.All(cv.ensure_list(LIGHT_SUPPLY_SCHEMA), cv.Length(max=8)),
        cv.Required(CONF_POLICIES): cv.All(
            cv.ensure_list(POLICY_SCHEMA), cv.Length(min=1, max=16)
        ),
        cv.Required(CONF_DESTINATIONS): cv.All(
            cv.ensure_list(DESTINATION_SCHEMA), cv.Length(min=1, max=16)
        ),
    }).extend(cv.COMPONENT_SCHEMA),
    _validate,
)


_RUNTIME_SCHEMA = CONFIG_SCHEMA
CONFIG_SCHEMA = cv.Any(
    cv.Schema({cv.Required("library_only"): cv.All(cv.boolean, cv.one_of(True))}),
    _RUNTIME_SCHEMA,
)

async def to_code(config):
    if config.get("library_only", False):
        cg.add_define("USE_COMMUNICATION_NET_OUTBOUND")
        return
    esp_now = config.get(CONF_ESP_NOW)
    mqtt_config = config.get(CONF_MQTT)
    if "shared_background" in config:
        cg.add_define("USE_COMMUNICATION_NET_SHARED_BACKGROUND")
    interruptible_inbound = any(
        binding[CONF_INTERRUPTIBLE] or binding[CONF_INTERRUPTS_ACTIVE]
        for binding in config.get(CONF_INBOUND, {}).get(CONF_BINDINGS, [])
    )
    if CONF_STATE_SNAPSHOT in config:
        cg.add_define("USE_COMMUNICATION_NET_STATE_SNAPSHOT")
        cg.add_define("COMMUNICATION_NET_SNAPSHOT_CAPACITY", max(4, len(config[CONF_STATE_SNAPSHOT][CONF_FIELDS])))
        if CONF_PUSH in config[CONF_STATE_SNAPSHOT]:
            cg.add_define("USE_COMMUNICATION_NET_STATE_SNAPSHOT_PUSH")
    if (esp_now and esp_now[CONF_EXECUTE_INBOUND]) or (mqtt_config and mqtt_config[CONF_EXECUTE_INBOUND]):
        cg.add_define("USE_COMMUNICATION_NET_ACTIVE_GATE")
    if CONF_INBOUND in config:
        cg.add_define("USE_COMMUNICATION_NET_INBOUND")
        cg.add_define("COMMUNICATION_NET_NORMAL_EXECUTIONS", config[CONF_INBOUND]["normal_executions"])
        if (config[CONF_INBOUND]["normal_executions"] == 2 and esp_now
                and esp_now[CONF_EXECUTE_INBOUND]):
            cg.add_define("USE_ESPNOW_NET_PROTOCOL_PARALLEL_INBOUND")
        cg.add_define("COMMUNICATION_NET_INBOUND_CAPACITY",
                      max(1,len(config[CONF_INBOUND][CONF_BINDINGS])))
        if interruptible_inbound:
            cg.add_define("USE_COMMUNICATION_NET_INTERRUPTIBLE_INBOUND")
            cg.add_define("USE_ESPNOW_NET_PROTOCOL_INTERRUPTIBLE_INBOUND")
    if esp_now and esp_now[CONF_OBSERVE_INBOUND]:
        cg.add_define("USE_COMMUNICATION_NET_ESPNOW_OBSERVER")
        cg.add_define("USE_ESPNOW_NET_PROTOCOL_IDENTITY_OBSERVATION")
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_device_id(config[CONF_DEVICE_ID]))
    sessions = config.get(CONF_INBOUND, {}).get("verified_sessions")
    if sessions:
        cg.add_define("USE_COMMUNICATION_NET_VERIFIED_SESSIONS")
        cg.add(var.set_session_challenge_ttl(sessions["challenge_timeout"].total_milliseconds))
        for source in sessions["sources"]:
            cg.add(var.add_session_source(source))
    if config.get("state_providers"):
        cg.add_define("USE_COMMUNICATION_NET_STATE_PROVIDERS")
        if any(provider.get("controls",False) for provider in config["state_providers"]):
            cg.add_define("USE_COMMUNICATION_NET_PROVIDER_CONTROLS")
        limits=config["state_provider_limits"]
        cg.add(var.set_state_provider_limits(limits["node_interval"].total_milliseconds,limits["peer_interval"].total_milliseconds))
        for provider in config["state_providers"]:
            cg.add(var.add_state_provider(provider["resource"],await cg.get_variable(provider["provider_id"]),provider.get("controls",False)))
    if CONF_STATE_SNAPSHOT in config:
        snapshot = config[CONF_STATE_SNAPSHOT]
        cg.add(var.configure_state_snapshot(snapshot[CONF_TOPIC], snapshot[CONF_QOS],
                                            snapshot[CONF_INTERVAL].total_milliseconds))
        for field in snapshot[CONF_FIELDS]:
            if CONF_BINARY_SENSOR_ID in field:
                sensor = await cg.get_variable(field[CONF_BINARY_SENSOR_ID])
                cg.add(var.add_snapshot_binary_field(field[CONF_FIELD], sensor))
            else:
                cg.add(var.add_snapshot_light_field(field[CONF_FIELD], field[CONF_RGB]))
                for light_id in field[CONF_LIGHT_IDS]:
                    cg.add(var.add_snapshot_light(await cg.get_variable(light_id)))
        if "observers" in snapshot:
            observers=snapshot["observers"]
            cg.add_define("USE_COMMUNICATION_NET_STATE_OBSERVERS")
            protocol=await cg.get_variable(esp_now[CONF_ESPNOW_NET_PROTOCOL_ID])
            cg.add(var.configure_state_observers(protocol,observers["validity"].total_milliseconds,
                observers["node_interval"].total_milliseconds,observers["peer_interval"].total_milliseconds))
            for peer in observers["peers"]:
                cg.add(var.add_state_observer(peer["peer"],peer["source"]))
        if CONF_PUSH in snapshot:
            push = snapshot[CONF_PUSH]
            protocol = await cg.get_variable(esp_now[CONF_ESPNOW_NET_PROTOCOL_ID])
            cg.add(var.configure_state_snapshot_push(
                protocol, push[CONF_ESPNOW_PEER],
                push[CONF_SETTLE].total_milliseconds,
                push[CONF_MIN_INTERVAL].total_milliseconds,
                push[CONF_STARTUP_QUIET].total_milliseconds,
                push[CONF_STARTUP_SPREAD].total_milliseconds,
            ))
    for group in config.get("light_supplies", []):
        cg.add_define("USE_COMMUNICATION_NET_LIGHT_SUPPLIES")
        supply = cg.new_Pvariable(group[CONF_ID], await cg.get_variable(group["supply_id"]))
        for member in group["members"]:
            cg.add(supply.add_member(await cg.get_variable(member)))
    for binding in config.get(CONF_INBOUND, {}).get(CONF_BINDINGS, []):
        cg.add(var.add_inbound_route(binding[CONF_ID], binding[CONF_RESOURCE],
                                     binding[CONF_COMMAND]))
        trigger = cg.new_Pvariable(binding[CONF_TRIGGER_ID])
        arguments = binding[CONF_ARGUMENTS]
        cg.add(trigger.set_execution_scope(binding.get("execution_scope", binding[CONF_RESOURCE])))
        cg.add(trigger.set_argument_kind(ARGUMENT_KINDS[arguments["type"]]))
        cg.add(trigger.set_argument_range(arguments["min"], arguments["max"]))
        cg.add(trigger.set_interruptible(binding[CONF_INTERRUPTIBLE]))
        cg.add(trigger.set_interrupts_active(binding[CONF_INTERRUPTS_ACTIVE]))
        if binding["interrupt_via_stop"]:
            cg.add(trigger.set_interrupt_via_stop(True))
        if CONF_COMPLETION in binding:
            completion = binding[CONF_COMPLETION]
            if CONF_DELAY in completion:
                cg.add(trigger.set_completion_delay(
                    completion[CONF_DELAY].total_milliseconds))
            elif CONF_BINARY_SENSOR_ID in completion:
                sensor = await cg.get_variable(completion[CONF_BINARY_SENSOR_ID])
                cg.add(trigger.set_binary_sensor(sensor))
            elif CONF_COVER_ID in completion:
                cover_state = await cg.get_variable(completion[CONF_COVER_ID])
                cg.add(trigger.set_cover(cover_state))
            else:
                state = await cg.get_variable(completion[CONF_LIGHT_ID])
                cg.add(trigger.set_light(state))
            for extra_id in completion.get(CONF_ADDITIONAL_LIGHT_IDS, []):
                cg.add(trigger.add_completion_light(await cg.get_variable(extra_id)))
            for reference_id in completion.get(CONF_TOGGLE_REFERENCE_LIGHT_IDS, []):
                cg.add(trigger.add_toggle_reference_light(
                    await cg.get_variable(reference_id)))
            if CONF_COVER_ID in completion:
                cg.add(trigger.set_cover_expected(
                    COVER_EXPECTED_STATES[completion[CONF_EXPECTED]]))
            else:
                cg.add(trigger.set_expected(
                    LIGHT_EXPECTED_STATES[completion[CONF_EXPECTED]]))
            cg.add(trigger.set_result_rgb(completion[CONF_RESULT_RGB]))
            cg.add(trigger.set_rgb_from_arguments(completion[CONF_RGB_FROM_ARGUMENTS]))
            cg.add(trigger.set_brightness_from_arguments(completion[CONF_BRIGHTNESS_FROM_ARGUMENTS]))
            if completion[CONF_RGB_FROM_ARGUMENTS]:
                for light_id in completion[CONF_RGB_LIGHT_IDS]:
                    cg.add(trigger.add_rgb_light(await cg.get_variable(light_id)))
            if completion[CONF_BRIGHTNESS_FROM_ARGUMENTS]:
                for light_id in completion[CONF_BRIGHTNESS_LIGHT_IDS]:
                    cg.add(trigger.add_brightness_light(await cg.get_variable(light_id)))
            if CONF_RGB in completion:
                rgb = completion[CONF_RGB]
                cg.add(trigger.set_expected_rgb(rgb["red"], rgb["green"], rgb["blue"]))
                for rgb_light_id in completion[CONF_RGB_LIGHT_IDS]:
                    cg.add(trigger.add_rgb_light(await cg.get_variable(rgb_light_id)))
            if CONF_BRIGHTNESS in completion:
                cg.add(trigger.set_expected_brightness(completion[CONF_BRIGHTNESS]))
                for brightness_light_id in completion[CONF_BRIGHTNESS_LIGHT_IDS]:
                    cg.add(trigger.add_brightness_light(
                        await cg.get_variable(brightness_light_id)))
            if CONF_EFFECT in completion:
                cg.add(trigger.set_expected_effect(completion[CONF_EFFECT]))
                for effect_light_id in completion[CONF_EFFECT_LIGHT_IDS]:
                    cg.add(trigger.add_effect_light(
                        await cg.get_variable(effect_light_id)))
            cg.add(trigger.set_completion_timeout(
                completion[CONF_TIMEOUT].total_milliseconds))
        cg.add(var.add_inbound_binding(trigger))
        await automation.build_automation(trigger, [(cg.uint16, "value"), (cg.uint8, "red"),
                                                     (cg.uint8, "green"), (cg.uint8, "blue")], binding)
    if esp_now and esp_now[CONF_OBSERVE_INBOUND]:
        protocol = await cg.get_variable(esp_now[CONF_ESPNOW_NET_PROTOCOL_ID])
        if "shared_background" in config:
            limits=config["shared_background"]
            cg.add(var.configure_shared_background(protocol,limits["node_interval"].total_milliseconds,limits["peer_interval"].total_milliseconds))
        cg.add(protocol.set_observe_application_identity(True))
        cg.add(var.set_espnow_observation_source(protocol))
        if esp_now[CONF_EXECUTE_INBOUND]:
            if interruptible_inbound:
                cg.add(var.activate_interruptible_inbound_executor(protocol))
            else:
                cg.add(var.activate_inbound_executor(protocol))
    if mqtt_config and mqtt_config[CONF_EXECUTE_INBOUND]:
        if CONF_SOURCE_ID in mqtt_config:
            cg.add(var.set_mqtt_inbound_execution(mqtt_config[CONF_SOURCE_ID],
                                                  mqtt_config[CONF_REPLY_TOPIC]))
        for source in mqtt_config[CONF_SOURCES]:
            cg.add(var.add_mqtt_inbound_source(source[CONF_SOURCE_ID], source[CONF_REPLY_TOPIC]))
    if mqtt_config and (mqtt_config[CONF_LISTEN_COMMANDS] or mqtt_config[CONF_LISTEN_RESULTS]):
        cg.add_define("USE_COMMUNICATION_NET_MQTT_LISTENER")
    if (mqtt_config and mqtt_config[CONF_LISTEN_COMMANDS] and
            not mqtt_config[CONF_EXECUTE_INBOUND]):
        cg.add_define("USE_COMMUNICATION_NET_MQTT_COMMAND_PROBE")
    if mqtt_config and mqtt_config[CONF_LISTEN_RESULTS]:
        cg.add_define("USE_COMMUNICATION_NET_MQTT_RESULT_OBSERVER")
    if mqtt_config and mqtt_config[CONF_LISTEN_COMMANDS]:
        command_topic = (
            f"{mqtt_config[CONF_COMMAND_PREFIX]}/{mqtt_config.get(CONF_COMMAND_TARGET, config[CONF_DEVICE_ID])}/command"
        )
        if len(command_topic.encode("utf-8")) > 192:
            raise cv.Invalid("composed MQTT command topic exceeds 192 bytes")
        cg.add(var.set_mqtt_command_topic(command_topic))
    if mqtt_config and mqtt_config[CONF_LISTEN_RESULTS]:
        result_topic = f"{mqtt_config[CONF_RESULT_PREFIX]}/{config[CONF_DEVICE_ID]}"
        if len(result_topic.encode("utf-8")) > 192:
            raise cv.Invalid("composed MQTT result topic exceeds 192 bytes")
        cg.add(var.set_mqtt_result_topic(result_topic))
    if mqtt_config and CONF_OBSERVE_OUTGOING_TARGET in mqtt_config:
        target = mqtt_config[CONF_OBSERVE_OUTGOING_TARGET]
        command_topic = f"{mqtt_config[CONF_COMMAND_PREFIX]}/{target}/command"
        if len(command_topic.encode("utf-8")) > 192:
            raise cv.Invalid("composed MQTT outgoing command topic exceeds 192 bytes")
        cg.add(var.set_mqtt_outgoing_topic(command_topic))
        cg.add(var.set_mqtt_outgoing_target(target))


# Explicit inbound-argument actions: no templated YAML expressions are needed.
async def _argument_action_to_code(config, action_id, args):
    expected = [(cg.uint16, "value"), (cg.uint8, "red"), (cg.uint8, "green"), (cg.uint8, "blue")]
    if [(str(t), name) for t, name in args] != [(str(t), name) for t, name in expected]:
        raise cv.Invalid("Argument actions require the communication inbound binding trigger")
    cg.add_define("USE_COMMUNICATION_NET_ARGUMENT_ACTIONS")
    return cg.new_Pvariable(action_id, await cg.get_variable(config[CONF_ID]))


@automation.register_action("communication_net_protocol.apply_rgb", communication_ns.class_("ArgumentRgbAction", automation.Action), cv.Schema({
    cv.Required(CONF_ID): cv.use_id(light.LightState),
}), synchronous=True)
async def argument_rgb_to_code(config, action_id, template_arg, args):
    return await _argument_action_to_code(config, action_id, args)


@automation.register_action("communication_net_protocol.apply_brightness", communication_ns.class_("ArgumentBrightnessAction", automation.Action), cv.Schema({
    cv.Required(CONF_ID): cv.use_id(light.LightState),
}), synchronous=True)
async def argument_brightness_to_code(config, action_id, template_arg, args):
    return await _argument_action_to_code(config, action_id, args)


@automation.register_action("communication_net_protocol.apply_position", communication_ns.class_("ArgumentPositionAction", automation.Action), cv.Schema({
    cv.Required(CONF_ID): cv.use_id(cover.Cover),
}), synchronous=True)
async def argument_position_to_code(config, action_id, template_arg, args):
    return await _argument_action_to_code(config, action_id, args)


def _validate_argument_actions(node, arguments):
    if isinstance(node, list):
        for child in node:
            _validate_argument_actions(child, arguments)
    elif isinstance(node, dict):
        for key, child in node.items():
            if key == "communication_net_protocol.apply_rgb" and arguments["type"] != "rgb":
                raise cv.Invalid("apply_rgb requires rgb binding arguments")
            if key in ("communication_net_protocol.apply_brightness", "communication_net_protocol.apply_position"):
                minimum = 1 if key.endswith("brightness") else 0
                if arguments["type"] != "value" or not minimum <= arguments["min"] <= arguments["max"] <= 100:
                    raise cv.Invalid("Percentage argument action requires compatible value bounds")
            _validate_argument_actions(child, arguments)


@automation.register_action("communication_net_protocol.release_light_supply", ReleaseLightSupplyAction, cv.Schema({
    cv.Required(CONF_ID): cv.use_id(LightSupplyGroup),
}), synchronous=True)
async def release_light_supply_to_code(config, action_id, template_arg, args):
    return cg.new_Pvariable(action_id, template_arg, await cg.get_variable(config[CONF_ID]))
