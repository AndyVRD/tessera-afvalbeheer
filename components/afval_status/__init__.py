"""Afval status: the ESPHome side. smart_display.register_plugin() reads the id, version, tile memory and the screen's
texts from the manifest and translations/ beside this folder (docs/FIRMWARE_API.md)."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import smart_display
from esphome.const import CONF_ID

DEPENDENCIES = ["smart_display"]

CONF_CALENDAR = "calendar"

afval_status_ns = cg.esphome_ns.namespace("afval_status")
AfvalStatus = afval_status_ns.class_("AfvalStatus", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(AfvalStatus),
        cv.Required(CONF_CALENDAR): cv.entity_id,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await smart_display.register_plugin(var, __file__)
    cg.add(var.set_calendar(config[CONF_CALENDAR]))
