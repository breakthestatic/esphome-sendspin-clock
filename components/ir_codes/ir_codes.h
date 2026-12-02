// SPDX-License-Identifier: MIT
// ir_codes.h - Send and learn IR codes stored as text (formats: ir_codec.h).
#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include "esphome/components/remote_base/nec_protocol.h"
#include "esphome/components/remote_base/pronto_protocol.h"
#include "esphome/components/remote_base/rc5_protocol.h"
#include "esphome/components/remote_transmitter/remote_transmitter.h"
#include "ir_codec.h"

namespace ir_codes {
using esphome::remote_base::NECData;
using esphome::remote_base::NECProtocol;
using esphome::remote_base::ProntoData;
using esphome::remote_base::ProntoProtocol;
using esphome::remote_base::RC5Data;
using esphome::remote_base::RC5Protocol;
using esphome::remote_base::RemoteReceiveData;
using esphome::remote_transmitter::RemoteTransmitterComponent;

// RC-5 frames repeat every ~114 ms; the frame itself is ~25 ms.
static const uint32_t RC5_REPEAT_WAIT_US = 89000;
static const uint32_t RAW_REPEAT_WAIT_US = 45000;
// A demodulating receiver cannot see the carrier; almost every remote uses 36-40 kHz.
static const uint32_t LEARNED_CARRIER_HZ = 38000;
// Shorter raw captures are usually noise or NEC repeat frames.
static const size_t MIN_RAW_LEARN_TIMINGS = 16;

// Sends a code. Returns "" on success, otherwise why it was not sent.
inline std::string send(RemoteTransmitterComponent *tx, const std::string &text) {
  ir_codec::Parsed p;
  std::string err = ir_codec::parse(text, p);
  if (!err.empty()) return err;

  auto call = tx->transmit();
  auto *dst = call.get_data();
  if (p.protocol == "nec") {
    NECData d{(uint16_t) p.values[0], (uint16_t) p.values[1], 1};
    NECProtocol().encode(dst, d);
  } else if (p.protocol == "rc5") {
    RC5Data d{(uint8_t) p.values[0], (uint8_t) p.values[1]};
    RC5Protocol().encode(dst, d);
    call.set_send_times(2);
    call.set_send_wait(RC5_REPEAT_WAIT_US);
  } else if (p.protocol == "rc5x") {
    // Flip the toggle bit per press, as a real remote does.
    static bool toggle = true;
    dst->set_carrier_frequency(36000);
    for (int32_t t : ir_codec::rc5x_encode(p.values[0], p.values[1], p.values[2], toggle)) {
      if (t > 0) dst->mark(t); else dst->space(-t);
    }
    toggle = !toggle;
    call.set_send_times(2);
    call.set_send_wait(ir_codec::RC5X_REPEAT_GAP_US);
  } else if (p.protocol == "pronto") {
    ProntoData d{p.pronto, -1};
    ProntoProtocol().encode(dst, d);
  } else {  // raw
    dst->set_carrier_frequency(p.carrier_hz);
    for (int32_t t : p.timings) {
      if (t > 0) dst->mark(t); else dst->space(-t);
    }
    call.set_send_times(2);
    call.set_send_wait(RAW_REPEAT_WAIT_US);
  }
  call.perform();
  return "";
}

// Turns a received frame into code text, preferring a protocol over raw
// timings. Returns "" if the frame is not usable.
inline std::string learn(const std::vector<int32_t> &raw) {
  char buf[48];
  if (auto nec = NECProtocol().decode(RemoteReceiveData(raw, 25, esphome::remote_base::TOLERANCE_MODE_PERCENTAGE))) {
    snprintf(buf, sizeof(buf), "nec 0x%04X 0x%04X", nec->address, nec->command);
    return buf;
  }
  uint8_t system, command, ext;
  if (ir_codec::rc5x_decode(raw, system, command, ext)) {
    snprintf(buf, sizeof(buf), "rc5x %u %u %u", system, command, ext);
    return buf;
  }
  if (auto rc5 = RC5Protocol().decode(RemoteReceiveData(raw, 25, esphome::remote_base::TOLERANCE_MODE_PERCENTAGE))) {
    snprintf(buf, sizeof(buf), "rc5 %u %u", rc5->address, rc5->command);
    return buf;
  }
  if (raw.size() < MIN_RAW_LEARN_TIMINGS) return "";
  return ir_codec::raw_text(raw, LEARNED_CARRIER_HZ);
}

}  // namespace ir_codes
