// SPDX-License-Identifier: MIT
// ir_codec.h - Text form of IR codes, and the Marantz extended RC-5 coder.
//
// Plain C++ with no ESPHome dependencies, so it can be tested on the host.
// ir_codes.h connects it to ESPHome's remote transmitter and receiver.
//
// Code text formats (fields separated by spaces or commas):
//   nec <address> <command>     ESPHome NEC values, e.g. "nec 0x916E 0xDF20"
//   rc5 <address> <command>     Philips RC-5, command 0-127, e.g. "rc5 20 63"
//   rc5x <system> <cmd> <ext>   Marantz extended RC-5, e.g. "rc5x 16 12 1"
//   pronto <hex words...>       Pronto hex, as found on remotecentral.com etc.
//   raw <carrier_hz> <us...>    Timings in microseconds: marks positive,
//                               spaces negative, e.g. "raw 38000 9000 -4500 ..."
// Numbers accept decimal or 0x hex.
#pragma once
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace ir_codec {

// Matches the receiver's text entities; longer codes cannot be stored.
static const size_t MAX_CODE_LENGTH = 255;

struct Parsed {
  std::string protocol;          // nec, rc5, rc5x, pronto, raw
  std::vector<uint32_t> values;  // numeric fields for nec, rc5, rc5x
  std::string pronto;            // the hex words for pronto
  uint32_t carrier_hz{0};        // raw only
  std::vector<int32_t> timings;  // raw only
};

inline std::vector<std::string> tokens(const std::string &text) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : text) {
    if (c == ' ' || c == ',' || c == '\t' || c == '\n' || c == '\r') {
      if (!cur.empty()) out.push_back(cur), cur.clear();
    } else {
      cur += c;
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

inline bool parse_number(const std::string &s, long &out) {
  if (s.empty()) return false;
  char *end = nullptr;
  out = std::strtol(s.c_str(), &end, 0);
  return end != nullptr && *end == '\0';
}

// Returns an empty string on success, otherwise a short reason.
inline std::string parse(const std::string &text, Parsed &out) {
  out = Parsed{};
  auto t = tokens(text);
  if (t.empty()) return "no code set";
  std::string proto = t[0];
  for (auto &c : proto) c = (char) std::tolower((unsigned char) c);
  out.protocol = proto;

  auto numbers = [&](size_t count, const long *max) -> std::string {
    if (t.size() != count + 1) return proto + " needs " + std::to_string(count) + " numbers";
    for (size_t i = 0; i < count; i++) {
      long v;
      if (!parse_number(t[i + 1], v)) return "not a number: " + t[i + 1];
      if (v < 0 || v > max[i]) return t[i + 1] + " is out of range (0-" + std::to_string(max[i]) + ")";
      out.values.push_back((uint32_t) v);
    }
    return "";
  };

  if (proto == "nec") {
    static const long max[] = {0xFFFF, 0xFFFF};
    return numbers(2, max);
  }
  if (proto == "rc5") {
    static const long max[] = {31, 127};
    return numbers(2, max);
  }
  if (proto == "rc5x") {
    static const long max[] = {31, 127, 63};
    return numbers(3, max);
  }
  if (proto == "pronto") {
    if (t.size() < 5) return "pronto code is too short";
    for (size_t i = 1; i < t.size(); i++) {
      if (t[i].size() != 4) return "pronto words are 4 hex digits: " + t[i];
      for (char c : t[i])
        if (!std::isxdigit((unsigned char) c)) return "not hex: " + t[i];
      out.pronto += (i > 1 ? " " : "") + t[i];
    }
    return "";
  }
  if (proto == "raw") {
    long v;
    if (t.size() < 4) return "raw needs a carrier and timings";
    if (!parse_number(t[1], v) || v < 0 || v > 500000) return "bad carrier frequency: " + t[1];
    out.carrier_hz = (uint32_t) v;
    for (size_t i = 2; i < t.size(); i++) {
      if (!parse_number(t[i], v) || v == 0 || v > 100000 || v < -100000) return "bad timing: " + t[i];
      bool want_mark = (i - 2) % 2 == 0;
      if ((v > 0) != want_mark) return "timings must alternate mark (+) and space (-)";
      out.timings.push_back((int32_t) v);
    }
    if (out.timings.back() < 0) out.timings.pop_back();  // a trailing space is just idle
    return "";
  }
  return "unknown protocol: " + t[0];
}

// ---- Marantz extended RC-5 ---------------------------------------------------
// Frame: start (1), field (1 when command < 64), toggle, 5-bit system, a pause
// of two bit times, then 6-bit command and 6-bit extension. Bits are
// Manchester coded: 1 = space then mark, 0 = mark then space.

static const int32_t RC5_HALF_US = 889;
static const uint32_t RC5X_REPEAT_GAP_US = 74449;  // gap seen in the LIRC capture

inline std::vector<int32_t> rc5x_encode(uint8_t system, uint8_t command, uint8_t ext, bool toggle) {
  std::vector<bool> half;
  auto bit = [&](bool b) {
    half.push_back(!b);
    half.push_back(b);
  };
  bit(true);
  bit(command < 64);
  bit(toggle);
  for (int i = 4; i >= 0; i--) bit((system >> i) & 1);
  for (int i = 0; i < 4; i++) half.push_back(false);  // pause
  for (int i = 5; i >= 0; i--) bit((command >> i) & 1);
  for (int i = 5; i >= 0; i--) bit((ext >> i) & 1);

  half.erase(half.begin());                             // leading half is idle
  while (!half.empty() && !half.back()) half.pop_back();  // so is the tail
  std::vector<int32_t> out;
  bool level = half.front();
  int32_t run = 0;
  for (bool h : half) {
    if (h == level) {
      run++;
    } else {
      out.push_back(level ? run * RC5_HALF_US : -run * RC5_HALF_US);
      level = h;
      run = 1;
    }
  }
  out.push_back(level ? run * RC5_HALF_US : -run * RC5_HALF_US);
  return out;
}

// Decodes a received frame (marks positive, spaces negative). Returns false if
// it is not Marantz extended RC-5.
inline bool rc5x_decode(const std::vector<int32_t> &raw, uint8_t &system, uint8_t &command, uint8_t &ext) {
  std::vector<bool> half{false};  // the start bit's idle first half
  for (int32_t d : raw) {
    int32_t len = d < 0 ? -d : d;
    int32_t n = (len + RC5_HALF_US / 2) / RC5_HALF_US;
    if (n < 1 || n > 6) break;  // the inter-frame gap or noise ends the frame
    if (len < n * RC5_HALF_US - RC5_HALF_US * 35 / 100 || len > n * RC5_HALF_US + RC5_HALF_US * 35 / 100) return false;
    for (int32_t i = 0; i < n; i++) half.push_back(d > 0);
  }
  const size_t FRAME_HALVES = 16 + 4 + 24;
  if (half.size() == FRAME_HALVES - 1) half.push_back(false);  // trailing half merged into idle
  if (half.size() != FRAME_HALVES) return false;

  auto bits = [&](size_t from, size_t count, uint32_t &value) {
    value = 0;
    for (size_t i = 0; i < count; i++) {
      bool a = half[from + 2 * i], b = half[from + 2 * i + 1];
      if (a == b) return false;
      value = (value << 1) | (b ? 1 : 0);
    }
    return true;
  };
  uint32_t head, tail;
  if (!bits(0, 8, head) || !bits(20, 12, tail)) return false;
  for (size_t i = 16; i < 20; i++)
    if (half[i]) return false;  // the pause must be silent
  if (!(head & 0x80)) return false;  // start bit
  bool field = head & 0x40;
  system = head & 0x1F;
  command = ((tail >> 6) & 0x3F) + (field ? 0 : 64);
  ext = tail & 0x3F;
  return true;
}

// Raw code text for a received frame, or "" if it does not fit.
inline std::string raw_text(const std::vector<int32_t> &raw, uint32_t carrier_hz) {
  std::string out = "raw " + std::to_string(carrier_hz);
  for (int32_t d : raw) out += " " + std::to_string(d);
  return out.size() <= MAX_CODE_LENGTH ? out : "";
}

}  // namespace ir_codec
