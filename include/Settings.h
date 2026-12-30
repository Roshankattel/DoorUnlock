#pragma once
#include <ArduinoJson.h>
struct Settings {
  int relayPin = 14, pulseTm = 100, ledPin = 2;
  bool idle = false, unlock = false, sta = false, dash = true;
  String ssid, pass, apName, token;
};
inline bool validPin(int n) {
  return n == 2 || n == 4 || n == 5 || n == 12 || n == 13 || n == 14 || n == 16;
}
inline bool valid(const Settings& s) {
  if (!validPin(s.relayPin) || !validPin(s.ledPin) || s.relayPin == s.ledPin ||
      s.pulseTm < 50 || s.pulseTm > 10000)
    return false;
  if ((s.sta && !s.ssid.length()) || s.ssid.length() > 32 ||
      s.pass.length() > 63 || (s.pass.length() && s.pass.length() < 8))
    return false;
  if (!s.apName.length() || s.apName.length() > 32 || s.token.length() > 192)
    return false;
  for (unsigned i = 0; i < s.token.length(); ++i)
    if (s.token[i] < '!' || s.token[i] > '~') return false;
  return true;
}
inline void encode(JsonObject o, const Settings& s, bool secrets = false) {
  auto h = o.createNestedObject("hardware");
  h["relayPin"] = s.relayPin;
  h["ledPin"] = s.ledPin;
  h["pulseTm"] = s.pulseTm;
  h["initialRelayStat"] = s.idle;
  h["unlock"] = s.unlock;
  auto w = o.createNestedObject("wifi");
  auto a = w.createNestedObject("ap");
  a["ssid"] = s.apName;
  a["enable"] = true;
  a["ip"] = "192.168.4.1";
  auto t = w.createNestedObject("sta");
  t["enable"] = s.sta;
  t["ssid"] = s.ssid;
  auto d = o.createNestedObject("dash");
  d["enable"] = s.dash;
  if (secrets) {
    t["pass"] = s.pass;
    d["token"] = s.token;
  }
}
// Validate the entire patch before updating the staged configuration.
inline bool patch(Settings& dest, JsonObject o, bool disk = false) {
  if (!o || !o.size()) return false;
  Settings s = dest;
  for (JsonPair section : o) {
    String k = section.key().c_str();
    if (disk && k == "admin") {
      // Ignore the retired portal login in v4.0 settings.
      continue;
    }
    if (!section.value().is<JsonObject>()) return false;
    for (JsonPair f : section.value().as<JsonObject>()) {
      String n = f.key().c_str();
      JsonVariant v = f.value();
      if (k == "hardware") {
        if (n == "pulseTm" && v.is<int>())
          s.pulseTm = v.as<int>();
        else if (n == "relayPin" && v.is<int>())
          s.relayPin = v.as<int>();
        else if (n == "ledPin" && v.is<int>())
          s.ledPin = v.as<int>();
        else if (n == "unlock" && v.is<bool>())
          s.unlock = v.as<bool>();
        else if (n == "initialRelayStat" && v.is<bool>())
          s.idle = v.as<bool>();
        else
          return false;
      } else if (k == "wifi" && (n == "sta" || n == "ap") && v.is<JsonObject>()) {
        bool ap = n == "ap";
        for (JsonPair z : v.as<JsonObject>()) {
          String key = z.key().c_str();
          JsonVariant val = z.value();
          if (ap && (key == "pass" || key == "enable")) {
            // Old flash settings cannot disable the AP or replace the build secret.
            if (disk || (key == "enable" && val.is<bool>() && val.as<bool>())) continue;
            return false;
          }
          if (key == "enable" && val.is<bool>())
            s.sta = val.as<bool>();
          else if (key == "ssid" && val.is<const char*>())
            (ap ? s.apName : s.ssid) = val.as<String>();
          else if (key == "pass" && val.is<const char*>())
            s.pass = val.as<String>();
          else if (!(ap && key == "ip" && val == "192.168.4.1"))
            return false;
        }
      } else if (k == "dash" && n == "enable" && v.is<bool>())
        s.dash = v.as<bool>();
      else if (k == "dash" && n == "token" && v.is<const char*>())
        s.token = v.as<String>();
      else
        return false;
    }
  }
  if (!valid(s)) return false;
  dest = s;
  return true;
}
struct Outage {
  bool seen = false, lost = false;
  uint32_t at = 0;
  bool due(bool connected, uint32_t now) {
    if (connected) {
      seen = true;
      lost = false;
    } else if (seen && !lost) {
      lost = true;
      at = now;
    }
    return lost && uint32_t(now - at) >= 300000;
  }
};
