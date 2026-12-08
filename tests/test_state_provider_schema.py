from copy import deepcopy
import pytest
import esphome.config_validation as cv
from test_nspanel_configuration import schema

def configured(schema):
    module,original=schema;config=deepcopy(original)
    source=config['mqtt']['sources'][0]['source_id']
    config['inbound']['verified_sessions']={'sources':[source]}
    config['inbound']['bindings']=[]
    config['state_providers']=[{'resource':'state/sample/v2','provider_id':'sample'}]
    return module,config

def test_read_only_configuration_without_actuator_bindings(schema):
    module,config=configured(schema)
    assert module._validate(config)['inbound']['bindings']==[]

def test_empty_bindings_still_rejected_without_provider(schema):
    module,config=configured(schema);config['state_providers']=[]
    with pytest.raises(cv.Invalid,match='Empty inbound'):module._validate(config)

def test_provider_requires_verified_sessions(schema):
    module,config=configured(schema);config['inbound'].pop('verified_sessions')
    with pytest.raises(cv.Invalid,match='verified_sessions'):module._validate(config)

def test_provider_resource_duplicates_rejected(schema):
    module,config=configured(schema);config['state_providers']*=2
    with pytest.raises(cv.Invalid,match='unique'):module._validate(config)

def test_provider_cannot_shadow_actuator(schema):
    module,config=configured(schema);config['inbound']['bindings']=deepcopy(schema[1]['inbound']['bindings'])
    config['inbound']['bindings'][0]['resource']='state/sample/v2'
    with pytest.raises(cv.Invalid,match='overlap'):module._validate(config)

@pytest.mark.parametrize('resource',['state/','state/snapshot','state/observation/v1','light/demo','state/bad key','state/#','state/'+('x'*58)])
def test_reserved_or_invalid_resource(schema,resource):
    module,_=schema
    with pytest.raises(cv.Invalid):module._state_provider_resource(resource)

def test_state_resource(schema):
    module,_=schema
    assert module._state_provider_resource('state/sample/v2')=='state/sample/v2'

def test_controls_require_explicit_opt_in(schema):
    module,_=schema
    assert module.STATE_PROVIDER_SCHEMA({'resource':'state/sample/v2','provider_id':'sample'})['controls'] is False
    assert module.STATE_PROVIDER_SCHEMA({'resource':'state/sample/v2','provider_id':'sample','controls':True})['controls'] is True
