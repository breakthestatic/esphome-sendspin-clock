"""IR codes stored as text: parse, send and learn them.

Header-only. Declare ``ir_codes:`` in the config to make ``ir_codes::`` and
``ir_codec::`` available in lambdas. Needs a ``remote_transmitter``; learning
uses a ``remote_receiver``.
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import remote_base

CODEOWNERS = ["@breakthestatic"]
DEPENDENCIES = ["remote_transmitter"]
AUTO_LOAD = ["remote_base"]

CONFIG_SCHEMA = cv.Schema({})

# Protocols ir_codes.h calls from C++. ESPHome only compiles the protocols a
# config uses, so request them here.
PROTOCOLS = ("nec", "rc5", "pronto")


async def to_code(config):
    for protocol in PROTOCOLS:
        remote_base.request_protocol(protocol)
    cg.add_global(
        cg.RawStatement('#include "esphome/components/ir_codes/ir_codes.h"')
    )
