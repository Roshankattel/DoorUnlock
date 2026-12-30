#include <string>
#include <cassert>
using String = std::string;
#include "Settings.h"
int main() {
  Settings a, b;
  a.apName = "Bruno_112233";

  assert(valid(a) && a.pulseTm == 100 && a.relayPin == 14 && !a.idle);
  DynamicJsonDocument j(4096);
  auto apply = [&](const char* p) {
    assert(!deserializeJson(j, p));
    return patch(a, j.as<JsonObject>());
  };
  assert(apply(
      R"({"wifi":{"sta":{"enable":true,"ssid":"Lab","pass":"abcdefgh"}},"hardware":{"pulseTm":250},"dash":{"token":"sample"}})"));
  assert(!apply(R"({"hardware":{"pulseTm":0}})"));
  assert(!apply(R"({"hardware":{"pulseTm":600,"relayPin":2}})"));
  assert(a.pulseTm == 250);
  assert(!apply(R"({"dash":{"token":"abc\r\n"}})"));
  assert(!apply(R"({"wifi":{"ap":{"enable":false}}})"));
  assert(!apply(R"({"wifi":{"ap":{"pass":"overwrite"}}})"));
  assert(apply(R"({"wifi":{"ap":{"enable":true}}})"));
  encode(j.to<JsonObject>(), a, true);
  assert(!j["wifi"]["ap"].containsKey("pass"));
  j["admin"]="old";j["wifi"]["ap"]["enable"]=false;j["wifi"]["ap"]["pass"]="old";
  assert(patch(b, j.as<JsonObject>(), true) && b.token == "sample" && b.pass == "abcdefgh");
  encode(j.to<JsonObject>(), b);
  assert(j["wifi"]["ap"]["enable"]==true);
  assert(!j.containsKey("admin") && !j["wifi"]["sta"].containsKey("pass") &&
         !j["dash"].containsKey("token"));
  Outage x;
  assert(!x.due(false, 600000));
  assert(!x.due(true, 700000));
  assert(!x.due(false, 0xffffff00));
  assert(!x.due(false, 299743));
  assert(x.due(false, 299744));
  assert(!x.due(true, 300000));
}
