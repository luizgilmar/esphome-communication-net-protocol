import copy
import importlib.util
from pathlib import Path
import pytest
import esphome.config_validation as cv

path = Path(__file__).parents[1] / 'components/communication_outbound/__init__.py'
spec = importlib.util.spec_from_file_location('outbound_runtime_schema', path)
runtime = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runtime)


def configuration():
    return dict(source_id='panel', mqtt=dict(mqtt_id='mqtt_client', command_prefix='tx/commands', reply_topic='tx/results/panel'),
                esp_now=dict(espnow_net_protocol_id='radio'),
                policies=[dict(id='auto', transports=['mqtt', 'esp_now'])],
                destinations=[dict(id='hub', device_id='hub_wire', policy='auto', espnow_peer='hub_peer')])


def installation():
    return dict(mqtt=dict(id='mqtt_client'), espnow_net_protocol=dict(id='radio', peers=[dict(id='hub_peer', application_source_id='hub_wire')]))


def test_valid_transport_and_authenticated_peer():
    config = configuration()
    assert runtime.validate_runtime(config) is config
    assert runtime.validate_installation(config, installation()) is config


@pytest.mark.parametrize('mutation,match', [
    (lambda c: c.pop('mqtt') or None, 'configured transports'),
    (lambda c: c['policies'].append(copy.deepcopy(c['policies'][0])), 'Duplicate outbound policy'),
    (lambda c: c['policies'][0].update(transports=['mqtt', 'mqtt']), 'distinct'),
    (lambda c: c['destinations'][0].update(policy='missing'), 'Unknown outbound policy'),
    (lambda c: c['destinations'][0].pop('espnow_peer'), 'requires espnow_peer'),
    (lambda c: c['destinations'].append(dict(id='another', device_id='hub_wire', policy='auto', espnow_peer='hub_peer')), 'one outbound destination'),
    (lambda c: c['mqtt'].update(command_prefix='tx/commands/'), 'must not end'),
])
def test_invalid_routing_rejected_before_codegen(mutation, match):
    config = configuration()
    mutation(config)
    with pytest.raises(cv.Invalid, match=match):
        runtime.validate_runtime(config)


@pytest.mark.parametrize('mutation,match', [
    (lambda i: i['espnow_net_protocol']['peers'][0].update(application_source_id='other'), 'application_source_id'),
    (lambda i: i.update(tx_ultimate=dict(espnow_net_protocol_id='radio')), 'sole outgoing command owner'),
    (lambda i: i.update(state_query_client=dict(radio_id='radio')), 'sole outgoing command owner'),
    (lambda i: i['mqtt'].update(id='other'), 'native client'),
])
def test_incompatible_installation_rejected(mutation, match):
    current = installation()
    mutation(current)
    with pytest.raises(cv.Invalid, match=match):
        runtime.validate_installation(configuration(), current)


@pytest.mark.parametrize('value', ['', 'bad/#', 'bad/+', 'a' * 161, 'bad\nvalue'])
def test_invalid_topic_rejected(value):
    with pytest.raises(cv.Invalid):
        runtime.topic(value)


def granted_configuration():
    config=configuration()
    config['policies'].append(dict(id='radio',transports=['esp_now']))
    config['destinations'][0]['session_registration']={}
    config['state_policy_grants']=[dict(destination='hub',resource='state/sample/v2',policy='radio')]
    return config


def test_state_policy_grant_preserves_auto_destination():
    config=granted_configuration()
    assert runtime.validate_runtime(config) is config
    assert config['destinations'][0]['policy']=='auto'
    current=installation();current['espnow_net_protocol']['peers'][0]['lmk']='test-only'
    assert runtime.validate_installation(config,current) is config
    del current['espnow_net_protocol']['peers'][0]['lmk']
    with pytest.raises(cv.Invalid):runtime.validate_installation(config,current)


@pytest.mark.parametrize('case',['unknown_destination','unknown_policy','auto_policy','no_peer','no_session','duplicate'])
def test_invalid_state_policy_grant_rejected(case):
    config=granted_configuration();grant=config['state_policy_grants'][0];dest=config['destinations'][0]
    if case=='unknown_destination':grant['destination']='other'
    elif case=='unknown_policy':grant['policy']='other'
    elif case=='auto_policy':grant['policy']='auto'
    elif case=='no_peer':del dest['espnow_peer']
    elif case=='no_session':del dest['session_registration']
    elif case=='duplicate':config['state_policy_grants']*=2
    with pytest.raises(cv.Invalid):runtime.validate_runtime(config)


@pytest.mark.parametrize('resource',['relay/1','state/','state/*','state/a b','state/a#','state/'+'x'*58])
def test_state_policy_resource_is_exact_and_bounded(resource):
    with pytest.raises(cv.Invalid):runtime.state_resource(resource)
