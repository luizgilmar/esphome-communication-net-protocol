import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_ID
ns = cg.esphome_ns.namespace("session_capacity_test")
SessionCapacityTest = ns.class_("SessionCapacityTest", cg.Component)
CONFIG_SCHEMA = cv.Schema({cv.GenerateID(): cv.declare_id(SessionCapacityTest), cv.Optional("verbose_results", default=False): cv.boolean}).extend(cv.COMPONENT_SCHEMA)
async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_verbose_results(config["verbose_results"]))
