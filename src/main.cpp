#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <WiFiUdp.h>
#include "Captive.h"
#include "secrets.h"
#include <ESP8266WebServer.h>
#include <LittleFS.h>
#include <WebSocketsClient.h>
#include <Ticker.h>
#include <Updater.h>
#include <base64.h>
#include <time.h>
#include "Settings.h"
#include "Embedded.h"

static_assert(sizeof(HOTSPOT_PASSWORD) >= 8 && sizeof(HOTSPOT_PASSWORD) <= 64,
              "Choose a 12 to 63 byte hotspot password in include/secrets.h");
const IPAddress apIP(192, 168, 4, 1);
ESP8266WebServer http(apIP, 80);
WiFiUDP dns;
bool apReady = false, dnsReady = false;
uint32_t apRetry = 0;
WebSocketsClient ws;
Settings live, pending;
Outage outage;
Ticker pulse;
volatile bool active = false;
bool cloud = false, begun = false, reboot = false;
uint32_t restartAt, otaAt;
size_t total = 0, received = 0;
bool cloudUpdate = false;
String apId;
const char *methods[] = {"RPC.List", "Sys.GetInfo", "Sys.Reboot", "Wifi.Unlock",
                         "Factory.reset", "Config.Get", "Config.Set", "Config.Save",
                         "Wifi.Scan", "Wifi.Status", "OTA.Begin", "OTA.Write",
                         "OTA.End", "OTA.Abort", "FS.List", "FS.Get",
                         "FS.Put", "FS.Rename", "FS.Remove"};

bool persist(const Settings &s)
{
  DynamicJsonDocument doc(2304);
  encode(doc.to<JsonObject>(), s, true);
  if (doc.overflowed())
    return false;
  String str;
  size_t len = measureJson(doc);
  if (serializeJson(doc, str) != len)
    return false;
  File f = LittleFS.open("/pending", "w");
  if (!f)
    return false;
  bool ok = f.print(str) == len;
  f.close();
  return ok && LittleFS.rename("/pending", "/config");
}
bool restore()
{
  if (!LittleFS.exists("/config"))
  {
    live.apName = apId;
    return persist(live);
  }
  File f = LittleFS.open("/config", "r");
  DynamicJsonDocument doc(2304);
  return f && !deserializeJson(doc, f) && patch(live, doc.as<JsonObject>(), true);
}
bool online() { return WiFi.status() == WL_CONNECTED && uint32_t(WiFi.localIP()) != 0; }
void led()
{
  digitalWrite(live.ledPin, active || (!online() && ((millis() / 500) % 2 == 0)) ? LOW : HIGH);
}
void lockRelay()
{
  digitalWrite(live.relayPin, live.idle);
  active = false;
}
void unlock(int ms)
{
  active = true;
  digitalWrite(live.relayPin, !live.idle);
  digitalWrite(live.ledPin, LOW);
  pulse.once_ms(ms, lockRelay);
}
void restartSoon()
{
  reboot = true;
  restartAt = millis();
}
bool wipe()
{
  if (!LittleFS.remove("/config"))
    return false;
  restartSoon();
  return true;
}

// Decode a padded Base64 string in its own mutable JSON input buffer.
int unpack(char *p)
{
  if (!p)
    return -1;
  size_t len = strlen(p);
  if (!len || len % 4 || len > 8192)
    return -1;
  int bits = 0, n = 0;
  uint32_t acc = 0;
  for (size_t i = 0; i < len; i++)
  {
    char c = p[i];
    if (c == '=')
    {
      if (i + 2 == len && p[i + 1] == '=' && bits == 4)
        break;
      if (i + 1 == len && bits == 2)
        break;
      return -1;
    }
    int v = c >= 'A' && c <= 'Z'   ? c - 'A'
            : c >= 'a' && c <= 'z' ? c - 'a' + 26
            : c >= '0' && c <= '9' ? c - '0' + 52
            : c == '+'             ? 62
            : c == '/'             ? 63
                                   : -1;
    if (v < 0)
      return -1;
    acc = acc * 64 + v;
    bits += 6;
    if (bits >= 8)
    {
      bits -= 8;
      p[n++] = char(acc >> bits);
    }
  }
  return n;
}
void stopUpdate()
{
  // Keep the last byte out of the updater until OTA.End, so an aborted
  // transfer cannot be committed by end(false).
  if (total)
    Update.end(false);
  total = received = 0;
}
uint8_t lastByte;
int ota(String m, JsonObject p, JsonVariant result, bool remote)
{
  if (m == "OTA.Begin")
  {
    if (total || active || pending.unlock)
      return 409;
    size_t size = p["size"] | 0U;
    if (size < 1024 || size > ESP.getFreeSketchSpace())
      return 400;
    if (!Update.begin(size, U_FLASH))
      return 500;
    total = size;
    received = 0;
    cloudUpdate = remote;
    otaAt = millis();
    result.set(true);
    return 0;
  }
  if (!total || remote != cloudUpdate)
    return 409;
  if (m == "OTA.Abort")
  {
    stopUpdate();
    result.set(true);
    return 0;
  }
  if (m == "OTA.Write")
  {
    if (p.containsKey("offset") && p["offset"].as<size_t>() != received)
      return 409;
    char *data = const_cast<char *>(p["data"].as<const char *>());
    int n = unpack(data);
    if (n <= 0 || size_t(n) > total - received || (!received && uint8_t(data[0]) != 0xe9))
      return 400;
    size_t count = n;
    if (received + count == total)
      lastByte = data[--count];
    if (count && Update.write((uint8_t *)data, count) != count)
    {
      stopUpdate();
      return 500;
    }
    received += n;
    otaAt = millis();
    result.to<JsonObject>()["queued"] = n;
    return 0;
  }
  if (m != "OTA.End")
    return 404;
  if (received != total)
    return 409;
  if (Update.write(&lastByte, 1) != 1 || !Update.end(false))
  {
    stopUpdate();
    return 500;
  }
  total = received = 0;
  result.set(true);
  restartSoon();
  return 0;
}
String pathFor(String name)
{
  if (name.startsWith("/"))
    name.remove(0, 1);
  if (!name.length() || name.length() > 28 || name.indexOf('/') >= 0 ||
      name.indexOf('\\') >= 0 || name.startsWith("."))
    return "";
  return "/user/" + name;
}
int files(String m, JsonObject p, JsonVariant r)
{
  if (m == "FS.List")
  {
    auto a = r.to<JsonArray>();
    Dir dir = LittleFS.openDir("/user");
    while (dir.next())
    {
      auto e = a.createNestedObject();
      e["name"] = dir.fileName();
      e["size"] = dir.fileSize();
    }
    return 0;
  }
  if (m == "FS.Rename")
  {
    String src = pathFor(p["src"] | ""), dst = pathFor(p["dst"] | "");
    if (!src.length() || !dst.length())
      return 400;
    if (!LittleFS.rename(src, dst))
      return 500;
    r.set(true);
    return 0;
  }
  String name = p["filename"] | "", path = pathFor(name);
  if (!path.length())
    return 400;
  if (m == "FS.Remove")
  {
    if (!LittleFS.remove(path))
      return 404;
    r.set(true);
    return 0;
  }
  if (m == "FS.Get")
  {
    File f = LittleFS.open(path, "r");
    if (!f)
      return 404;
    unsigned offset = p["offset"] | 0U, len = p["len"] | 512U;
    if (offset > f.size() || len > 768 || !f.seek(offset, SeekSet))
      return 400;
    std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[768]);
    if (!buf)
      return 503;
    size_t n = f.read(buf.get(), len);
    auto o = r.to<JsonObject>();
    o["filename"] = name;
    o["offset"] = offset;
    o["left"] = f.size() - offset - n;
    o["data"] = base64::encode(buf.get(), n, false);
    return 0;
  }
  if (m == "FS.Put")
  {
    char *data = const_cast<char *>(p["data"].as<const char *>());
    int n = unpack(data);
    if (n < 1)
      return 400;
    FSInfo info;
    if (!LittleFS.info(info) || info.totalBytes - info.usedBytes < 32768U)
      return 507;
    File f = LittleFS.open(path, (p["append"] | false) ? "a" : "w");
    if (!f || f.write((uint8_t *)data, n) != size_t(n))
      return 500;
    auto o = r.to<JsonObject>();
    o["filename"] = name;
    o["written"] = n;
    return 0;
  }
  return 404;
}
int dispatch(const String &m, JsonObject p, JsonVariant r, bool remote)
{
  if (reboot)
    return 409;
  if (m == "RPC.List")
  {
    auto a = r.to<JsonArray>();
    for (auto s : methods)
      a.add(s);
    return 0;
  }
  if (m == "Wifi.Status" || m == "Sys.GetInfo")
  {
    auto o = r.to<JsonObject>();
    o["status"] = 0;
    o["connected"] = online();
    o["ip"] = WiFi.localIP().toString();
    o["rssi"] = WiFi.RSSI();
    o["cloud"] = cloud;
    o["configured"] = live.dash && live.token.length();
    o["id"] = apId;
    o["app"] = "DoorUnlock";
    o["arch"] = "esp8266";
    o["fw_version"] = "4.1.0";
    o["fw_id"] = __DATE__ "-" __TIME__;
    o["ram_free"] = ESP.getFreeHeap();
    o["uptime"] = millis() / 1000;
    o["reboot_reason"] = ESP.getResetReason();
    o["active"] = bool(active);
    o["ota_bytes"] = received;
    return 0;
  }
  if (m.startsWith("OTA."))
    return ota(m, p, r, remote);
  if (total || active)
    return 409;
  if (m == "Wifi.Unlock")
  {
    int ms = p.containsKey("pulseTm") ? p["pulseTm"].as<int>() : live.pulseTm;
    if (ms < 50 || ms > 10000)
      return 400;
    auto o = r.to<JsonObject>();
    o["success"] = true;
    o["message"] = "Door Opened";
    unlock(ms);
    return 0;
  }
  if (m == "Config.Get")
  {
    auto obj = r.to<JsonObject>();
    encode(obj, pending);
    String key = p["key"] | "";
    if (key.length())
    {
      int i = key.indexOf('.');
      JsonVariant v = obj;
      while (i >= 0)
      {
        v = v[key.substring(0, i)].as<JsonVariant>();
        key.remove(0, i + 1);
        i = key.indexOf('.');
      }
      DynamicJsonDocument copy(1408);
      if (v[key].isNull() || !copy.set(v[key]))
        return 404;
      r.set(copy.as<JsonVariant>());
    }
    return 0;
  }
  if (m == "Config.Set")
  {
    if (!patch(pending, p["config"].as<JsonObject>()))
      return 400;
    r.to<JsonObject>()["saved"] = false;
    return 0;
  }
  if (m == "Config.Save")
  {
    if (!persist(pending))
      return 500;
    live.pulseTm = pending.pulseTm;
    if (p["reboot"] | false)
      restartSoon();
    r.set(true);
    return 0;
  }
  if (m == "Factory.reset")
  {
    if (!wipe())
      return 500;
    r.set(true);
    return 0;
  }
  if (m == "Sys.Reboot")
  {
    restartSoon();
    r.set(true);
    return 0;
  }
  if (m.startsWith("FS."))
    return files(m, p, r);
  if (m == "Wifi.Scan")
  {
    int n = WiFi.scanNetworks(false, false);
    auto list = r.to<JsonArray>();
    for (int i = 0; i < n && i < 16; i++)
    {
      auto a = list.createNestedObject();
      a["ssid"] = WiFi.SSID(i);
      a["rssi"] = WiFi.RSSI(i);
      a["channel"] = WiFi.channel(i);
      a["auth"] = WiFi.encryptionType(i);
    }
    WiFi.scanDelete();
    return n < 0 ? 503 : 0;
  }
  return 404;
}

// Both transports use the same command handlers. Parse mutable buffers to
// avoid copying Base64 firmware chunks on the ESP8266.
String process(const String &localMethod, char *data, size_t length, bool remote,
               int &status)
{
  DynamicJsonDocument in(1280);
  if (length && deserializeJson(in, data, length))
  {
    status = 400;
    return "{\"message\":\"Malformed JSON\"}";
  }
  String m = remote ? String(in["method"] | "") : localMethod;
  if (remote && (!in.containsKey("id") || !m.length()))
    return "";
  JsonObject params = remote ? in["params"].as<JsonObject>() : in.as<JsonObject>();
  DynamicJsonDocument out((m == "Wifi.Scan" || m == "FS.List")   ? 3072
                          : (m == "Config.Get" || m == "FS.Get") ? 2304
                                                                 : 1024);
  if (!out.capacity())
  {
    status = 503;
    return "{\"message\":\"Low memory\"}";
  }
  JsonVariant result = out.to<JsonVariant>();
  if (remote)
  {
    auto o = out.to<JsonObject>();
    o["id"] = in["id"];
    o["result"] = nullptr;
    result = o["result"].as<JsonVariant>();
  }
  int code = dispatch(m, params, result, remote);
  if (out.overflowed())
    code = 507;
  if (code)
  {
    if (!remote)
      out.clear();
    else
      out.remove("result");
    JsonObject err = remote ? out.createNestedObject("error") : out.to<JsonObject>();
    err["code"] = code;
    err["message"] = code == 400   ? "Invalid parameters"
                     : code == 404 ? "Unknown method or key"
                     : code == 409 ? "Busy or wrong update state"
                                   : "Device operation failed";
  }
  status = code ? code : 200;
  String response;
  serializeJson(out, response);
  return response;
}
// Serve requests only on the hotspot, even when station Wi-Fi is online.
bool hotspotPeer(IPAddress ip)
{
  return ip[0] == 192 && ip[1] == 168 && ip[2] == 4 && ip[3] > 1 && ip[3] < 255;
}
bool portalRequest()
{
  if (!apReady || http.client().localIP() != apIP || !hotspotPeer(http.client().remoteIP()) ||
      (online() && WiFi.localIP() == apIP))
  {
    http.send(403);
    return false;
  }
  const String host = http.hostHeader();
  const bool canonical = host == "192.168.4.1" || host == "192.168.4.1:80";
  if (http.method() == HTTP_GET && (!canonical || (http.uri() != "/" && http.uri() != "/index.html")))
  {
    http.sendHeader("Cache-Control", "no-store");
    http.sendHeader("Location", "http://192.168.4.1/");
    http.send(302, "text/plain", "Open http://192.168.4.1/");
    return false;
  }
  if (!canonical)
  {
    http.send(403);
    return false;
  }
  return true;
}
void serve()
{
  if (!portalRequest())
    return;
  http.sendHeader("Cache-Control", "no-store");
  http.sendHeader("X-Frame-Options", "DENY");
  http.sendHeader("Content-Encoding", "gzip");
  http.send_P(200, PSTR("text/html; charset=utf-8"), (PGM_P)page, sizeof(page));
}
void handleRpc()
{
  if (!portalRequest())
    return;
  if (!http.uri().startsWith("/rpc/") || http.method() != HTTP_POST)
  {
    http.send(404);
    return;
  }
  String origin = http.header("Origin");
  if (origin.length() && origin != "http://" + http.hostHeader())
  {
    http.send(403);
    return;
  }
  if (!http.header("Content-Type").startsWith("application/json"))
  {
    http.send(415, "application/json", "{\"message\":\"Use application/json\"}");
    return;
  }
  if (http.arg("plain").length() == 0 && http.args() > 0)
  {
    http.send(400, "application/json", "{\"message\":\"Use application/json\"}");
    return;
  }
  String body = http.arg("plain");
  if (body.length() > 12000)
  {
    http.send(413);
    return;
  }
  int code = 200;
  String response = process(http.uri().substring(5), body.length() ? &body[0] : nullptr,
                            body.length(), false, code);
  http.sendHeader("Cache-Control", "no-store");
  http.send(code, "application/json", response);
}
void event(WStype_t type, uint8_t *buf, size_t n)
{
  if (type == WStype_CONNECTED)
  {
    cloud = true;
    Serial.println("mDash connected");
  }
  if (type == WStype_DISCONNECTED)
  {
    cloud = false;
    if (total && cloudUpdate)
      stopUpdate();
  }
  if (type == WStype_TEXT)
  {
    int code = 200;
    String message = process("", (char *)buf, n, true, code);
    if (message.length())
      ws.sendTXT(message);
  }
}
void hotspot()
{
  apRetry = millis();
  if (!apReady)
  {
    WiFi.mode(WIFI_AP_STA);
    apReady = WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0)) &&
              WiFi.softAP(live.apName.c_str(), HOTSPOT_PASSWORD);
    if (!apReady)
    {
      WiFi.softAPdisconnect(true);
      Serial.println("Hotspot failed, retrying");
      return;
    }
    Serial.printf("AP: %s  Portal: http://192.168.4.1/\n", live.apName.c_str());
  }
  if (!dnsReady)
    dnsReady = dns.begin(53);
}
void servicePortal()
{
  if ((!apReady || !dnsReady) && millis() - apRetry >= 10000)
    hotspot();
  if (dnsReady)
  {
    int n = dns.parsePacket();
    if (n > 0)
    {
      IPAddress client = dns.remoteIP();
      uint16_t port = dns.remotePort();
      static uint8_t packet[512];
      if (n <= int(sizeof(packet)) && dns.destinationIP() == apIP && hotspotPeer(client) &&
          dns.read(packet, n) == n)
      {
        size_t count = captiveAnswer(packet, n, sizeof(packet));
        if (count && dns.beginPacket(client, port))
        {
          dns.write(packet, count);
          dns.endPacket();
        }
      }
      else
      {
        while (dns.available())
          dns.read(packet, sizeof(packet));
      }
    }
  }
  http.handleClient();
}
void fatal()
{
  Serial.println("Configuration error. Relay disabled. Check LittleFS.");
  for (;;)
    delay(1000);
}
void setup()
{
  Serial.begin(115200);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  char id[20];
  snprintf(id, sizeof id, "Bruno_%06X", ESP.getChipId());
  apId = id;
  if (!LittleFS.begin() || !restore())
    fatal();
  bool once = live.unlock;
  if (once)
  {
    live.unlock = false;
    if (!persist(live))
      fatal();
  }
  pending = live;
  digitalWrite(live.relayPin, live.idle);
  pinMode(live.relayPin, OUTPUT);
  lockRelay();
  pinMode(live.ledPin, OUTPUT);
  pinMode(0, INPUT_PULLUP);
  hotspot();
  if (live.sta)
  {
    WiFi.setAutoReconnect(true);
    WiFi.begin(live.ssid.c_str(), live.pass.c_str());
    configTime(0, 0, "pool.ntp.org", "time.google.com");
  }
  http.collectHeaders("Origin", "Content-Type");
  http.on("/", HTTP_GET, serve);
  http.on("/index.html", HTTP_GET, serve);
  http.onNotFound(handleRpc);
  http.begin();
  if (once)
    unlock(live.pulseTm);
}
void loop()
{
  led();
  if (reboot)
  {
    if (!active && millis() - restartAt > 800)
      ESP.restart();
    delay(2);
    return;
  }
  static uint32_t held = 0;
  if (!digitalRead(0))
  {
    if (!held)
      held = millis();
    if (!active && !total && millis() - held >= 5000)
    {
      // Wait for release so GPIO0 is high at reboot.
      Serial.println("Release D3 to reset");
      while (!digitalRead(0))
        delay(10);
      wipe();
      return;
    }
  }
  else
    held = 0;
  if (total && millis() - otaAt > 90000)
    stopUpdate();
  if (!online())
  {
    static uint32_t retryAt = 0;
    if (live.sta && millis() - retryAt >= 30000 && !total && !active)
    {
      retryAt = millis();
      WiFi.reconnect();
    }
    if (cloud)
    {
      cloud = false;
      ws.disconnect();
    }
  }
  servicePortal();
  if (!reboot && online() && live.dash && live.token.length() && time(nullptr) > 1700000000)
  {
    if (!begun)
    {
      ws.beginSslWithCA("mdash.net", 443, "/api/v2/rpc", ca, "");
      ws.setExtraHeaders("Origin: wss://mdash.net/api/v2/rpc");
      ws.setAuthorization(("Bearer " + live.token).c_str());
      ws.setReconnectInterval(10000);
      ws.enableHeartbeat(25000, 5000, 2);
      ws.onEvent(event);
      begun = true;
    }
    if (!active || cloud)
      ws.loop();
  }
  if (outage.due(cloud, millis()) && !total && !active)
    restartSoon();
  delay(2);
}
