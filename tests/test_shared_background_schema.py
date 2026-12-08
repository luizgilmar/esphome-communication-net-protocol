from copy import deepcopy
import pytest
import esphome.config_validation as cv
from test_nspanel_configuration import schema

def test_default_is_unchanged(schema):
    module,original=schema
    assert 'shared_background' not in module._validate(deepcopy(original))

def test_opt_in_shared_background(schema):
    module,original=schema;value=deepcopy(original)
    value['shared_background']={}
    module._validate(value)

@pytest.mark.parametrize('change',['no_radio','inactive','no_inbound','legacy_push'])
def test_conflicting_owners_fail_closed(schema,change):
    module,original=schema;value=deepcopy(original);value['shared_background']={}
    if change=='no_radio':del value['esp_now']
    if change=='inactive':value['esp_now']['execute_inbound']=False
    if change=='no_inbound':del value['inbound']
    if change=='legacy_push':value['state_snapshot']={'push':{}}
    with pytest.raises(cv.Invalid,match='Shared background'):module._validate(value)
