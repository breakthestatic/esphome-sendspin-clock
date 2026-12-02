"""Squeezebox-style text and clock drawing for ESPHome display lambdas.

Header-only. Declare ``sb_display:`` in the config to make ``sb_display::``
available in lambdas. It also needs ``sb_font.h`` next to the device YAML.
"""

import esphome.codegen as cg
import esphome.config_validation as cv

CODEOWNERS = ["@breakthestatic"]
DEPENDENCIES = ["display"]

CONFIG_SCHEMA = cv.Schema({})


async def to_code(config):
    cg.add_global(
        cg.RawStatement('#include "esphome/components/sb_display/sb_display.h"')
    )
