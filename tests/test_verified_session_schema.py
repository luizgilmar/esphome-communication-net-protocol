from copy import deepcopy
from types import SimpleNamespace
import pytest
import esphome.config_validation as cv
from test_nspanel_configuration import schema
from test_outbound_runtime_schema import runtime, configuration, installation


def source_for(config):
    return config["mqtt"]["sources"][0]["source_id"]


def test_receiver_opt_in_preserves_legacy(schema):
    module, original = schema
    assert "verified_sessions" not in module._validate(deepcopy(original))["inbound"]
    config = deepcopy(original)
    config["inbound"]["verified_sessions"] = {"sources": [source_for(config)]}
    assert module._validate(config)["inbound"]["verified_sessions"]["sources"] == [source_for(config)]


@pytest.mark.parametrize("sources", [["unconfigured"], ["repeat", "repeat"]])
def test_receiver_rejects_unconfigured_or_duplicate_sources(schema, sources):
    module, original = schema
    config = deepcopy(original)
    config["inbound"]["verified_sessions"] = {"sources": sources}
    with pytest.raises(cv.Invalid, match="unique configured MQTT sources"):
        module._validate(config)


def test_receiver_requires_both_active_transports(schema):
    module, original = schema
    config = deepcopy(original)
    config["inbound"]["verified_sessions"] = {"sources": [source_for(config)]}
    config["esp_now"]["execute_inbound"] = False
    with pytest.raises(cv.Invalid, match="active MQTT and ESP-NOW"):
        module._validate(config)


def test_protocol_control_resource_not_application_binding(schema):
    module, original = schema
    config = deepcopy(original)
    config["inbound"]["bindings"][0]["resource"] = "protocol/session/v1"
    with pytest.raises(cv.Invalid, match="reserved"):
        module._validate(config)


def test_receiver_peer_identity_and_encryption(schema, monkeypatch):
    module, original = schema
    config = deepcopy(original)
    config.get("state_snapshot", {}).pop("observers", None)
    source = source_for(config)
    config["inbound"]["verified_sessions"] = {"sources": [source]}
    current = {"espnow_net_protocol": {"peers": [{"application_source_id": source, "lmk": "dummy"}]}}
    monkeypatch.setattr(module.fv, "full_config", SimpleNamespace(get=lambda: current))
    assert module._validate_session_peers(config) is config
    current["espnow_net_protocol"]["peers"][0].pop("lmk")
    with pytest.raises(cv.Invalid, match="encrypted peer"):
        module._validate_session_peers(config)


def test_client_defaults_and_retry_order():
    raw = configuration()
    raw["destinations"][0]["session_registration"] = {}
    config = runtime.CONFIG_SCHEMA(raw)
    session = config["destinations"][0]["session_registration"]
    assert session["retry_min"].total_milliseconds == 2000
    assert session["retry_max"].total_milliseconds == 60000
    assert session["refresh"].total_milliseconds == 60000
    session["retry_max"] = cv.TimePeriod(milliseconds=1000)
    with pytest.raises(cv.Invalid, match="retry_max"):
        runtime.validate_runtime(config)


@pytest.mark.parametrize("key,value", [("retry_min", "1ms"), ("refresh", "1s"), ("timeout", "31s"), ("startup_spread", "0s")])
def test_client_rejects_burst_prone_or_unbounded_timing(key, value):
    raw = configuration()
    raw["destinations"][0]["session_registration"] = {key: value}
    with pytest.raises(cv.Invalid):
        runtime.CONFIG_SCHEMA(raw)


def test_client_requires_encrypted_peer():
    raw = configuration()
    raw["destinations"][0]["session_registration"] = {}
    config = runtime.CONFIG_SCHEMA(raw)
    current = installation()
    with pytest.raises(cv.Invalid, match="encrypted ESP-NOW"):
        runtime.validate_installation(config, current)
    current["espnow_net_protocol"]["peers"][0]["lmk"] = "dummy"
    assert runtime.validate_installation(config, current) is config
