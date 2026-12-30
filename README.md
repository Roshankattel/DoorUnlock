# DoorUnlock 4.1.0 for Wemos D1 mini

Arduino / PlatformIO port of [Roshankattel/DoorUnlock master](https://github.com/Roshankattel/DoorUnlock/tree/0121882a3bffa052cb4458a4f56b01cd1467a847). Target is the ESP8266 D1 mini with 4 MB flash and 1 MB LittleFS. No Mongoose OS, Docker, mos tool or separate web filesystem upload is needed.

## Easy access over the hotspot

The device runs a password-protected **Bruno_XXXXXX** Wi-Fi hotspot while connecting to your router. Join once and let the phone remember the password. There is no separate portal username or password. The hotspot is available offline and stays enabled after a successful station connection. Reboots, updates, scanning and Wi-Fi channel changes can briefly interrupt access.

**Treat the hotspot password like a door key.** Everyone connected can unlock, change settings, reset the controller and send firmware updates. Keep the ZIP and binary private. Using one firmware image for several doors gives them the same password. Build a separate image per door if you want separate access. The portal uses local HTTP. Never expose it through a router or proxy.

### Set or change the fixed password

The private ZIP includes a generated password in `include/secrets.h`. Read the value of `HOTSPOT_PASSWORD`. The supplied BIN uses this exact value. For a Git checkout, copy `include/secrets.example.h` to `include/secrets.h` and fill in a strong unique 12–63 byte password. A simple generator is `openssl rand -hex 10`. The password stays fixed until you edit the file, rebuild and flash the new image. A factory reset cannot rotate it. Forget the old network on your phone if necessary.

Git ignores the private header, binary, ELF and build directory. Never commit those files or paste real keys into the README. The v4.1 loader ignores old portal passwords and disabled AP settings during migration from v4.0. Serial logs show the SSID without revealing the password.

## First installation

1. Back up the old firmware, credentials and device configuration. This uses a different flash layout and cannot import Mongoose OS configuration. A first boot may format the LittleFS region. Use USB for migration. Keep the door load disconnected during commissioning and retain independent access.
2. Check the relay input on D5 (GPIO14). The default idle level is LOW, HIGH pulse is 100 ms. Confirm the actual module polarity, including reset and power loss, before attaching the lock. Use an appropriate relay driver with a hardware bias to keep the relay inactive while the ESP resets. The built-in LED is active LOW on D4 (GPIO2). Change defaults in include/Settings.h before first flash if needed. Stored values take priority thereafter.
3. Open the folder containing platformio.ini. In the PlatformIO terminal run

       pio run -e d1_mini
       pio run -e d1_mini -t upload
       pio device monitor -b 115200

4. Join **Bruno_XXXXXX** with the password from `include/secrets.h`. Stay connected if the phone reports no internet. The device answers captive DNS queries and redirects HTTP connectivity checks. If the system suppresses the sign-in sheet, tap the network's sign-in prompt or open [http://192.168.4.1/](http://192.168.4.1/). HTTPS sites are never intercepted.
5. Choose a 2.4 GHz Wi-Fi network, enter its password, choose a pulse duration (50–10000 ms), enter the optional mDash device password and save. Rejoin after the restart. A blank token keeps the existing one. For an unchanged SSID a blank password retains the old password. A new SSID with a blank password selects an open network. Blank SSID disables station mode. Use a home network subnet other than 192.168.4.0/24 to avoid overlapping addresses.
6. Test with the load disconnected. Check the pulse and return to idle, then disconnect the router and verify the hotspot still works. From another device on your home network confirm that the station IP does not serve the portal or local RPCs. A successful unlock response confirms a pulse request only. There is no door sensor.

## Custom mDash ACL key and remote unlocking

The three credentials have different roles.

| Credential | Where it belongs |
|---|---|
| Hotspot password | `include/secrets.h` and trusted phones joining the hotspot |
| mDash device password | The portal's **Device token** field. The ESP8266 uses it for its TLS connection |
| Custom ACL key | mDash device ACL and authorized remote clients. It grants the RPC access below |

1. In [mDash](https://mdash.net/) create or select your device. Copy its device password into the portal and save. Confirm the device appears online. Leave your account master key out of the firmware and app.
2. Generate a separate random key on your Mac, then store it in a password manager.

   ```sh
   openssl rand -hex 32
   ```

3. In the device management page open **ACL**. Merge these fields into the ACL object, replacing the placeholder with the 64 hex characters. Save and verify that only `Wifi.Unlock` is allowed for RPC. Review other shadow or data permissions separately. Changing an existing key affects all clients using it.

   ```json
   {
     "public_key": "REPLACE_WITH_THE_GENERATED_KEY",
     "rpc": "Wifi.Unlock"
   }
   ```

4. From an internet-connected client use the [mDash customer API](https://mdash.net/docs/). The key selects the device, so no device ID is needed. In Postman use POST, Bearer Token, and a raw JSON body of `{}`. In macOS Terminal (zsh), enter the ACL key at the hidden prompt. The first request reads the device without operating the relay.

   ```zsh
   read -rs 'DOOR_KEY?Door ACL key: '; echo
   printf 'Authorization: Bearer %s\n' "$DOOR_KEY" | curl -sS -H @- https://mdash.net/api/m/device
   ```

5. **This next request operates the relay.** Use a bench device or an authorized door when safe. Run in the same terminal.

   ```zsh
   printf 'Authorization: Bearer %s\n' "$DOOR_KEY" | curl -sS -H @- -H 'Content-Type: application/json' -d '{}' https://mdash.net/api/m/device/rpc/Wifi.Unlock
   unset DOOR_KEY
   ```

Although named public_key, this is a bearer secret. Anyone with a copy can invoke the allowed method. Keep it out of APK source, URLs, screenshots and logs. If a phone is lost, replace the ACL key and update trusted clients. No reflash is needed for an ACL rotation. This does not change local access. Rotate the hotspot password separately if it was also shared. Check the key and ACL on authorization errors. If the device is offline, check the station Wi-Fi, time synchronization and device password.

## Runtime

- Wi-Fi offline means 500 ms on and 500 ms off. With a station IP the LED is off even if mDash is offline. During an unlock pulse it stays on. A Ticker returns the relay to idle. Concurrent pulses return 409.
- The embedded web UI preserves the original layout and moves from Zepto to native fetch. Unlock sends Wifi.Unlock directly with the displayed duration, without a restart. The original Config.Set → Config.Save one-shot flow is also supported. The portal is at the AP address. Local control works without internet.
- The mDash adapter uses a TLS WebSocket to wss://mdash.net/api/v2/rpc with bearer authentication, ISRG Root X1 and SNTP time. Allow DNS, NTP and outbound TCP 443. Check the portal and serial log for mDash connected. Only a loss after a successful cloud connection starts the five-minute reboot timer. Reconnection cancels it.
- For physical configuration reset, after normal boot hold D3/GPIO0 LOW for five seconds, then release. Do not hold it during power-up. Some boards have no FLASH button. Factory.reset clears application settings including router credentials and the device token, retains the fixed hotspot password and restarts. User files are retained. This is not a secure erase.
- The supplied Android APK and enclosure models are unchanged and remain in the upstream repository. No Android source was present. The APK has not been tested. Local clients need the hotspot password and must POST application/json to the hotspot IP.

## RPC reference

Join the hotspot first. POST JSON to /rpc/METHOD without a separate login. The first call lists methods. The second operates the relay.

    curl -H 'Content-Type: application/json' -d '{}' http://192.168.4.1/rpc/RPC.List
    curl -H 'Content-Type: application/json' -d '{}' http://192.168.4.1/rpc/Wifi.Unlock

For mDash, invoke the same method name with its parameters. Only the following RPC surface is implemented. This is not a general Mongoose OS runtime.

| Method | Parameters and behavior |
|---|---|
| RPC.List, Sys.GetInfo, Wifi.Status | {} for methods, device or connection state |
| Wifi.Scan | {} for up to 16 results with SSID, RSSI, channel and auth |
| Wifi.Unlock | {} or {"pulseTm":250} for one pulse |
| Config.Get | {} or {"key":"hardware.pulseTm"}. Secrets are omitted |
| Config.Set | {"config":{"hardware":{"pulseTm":350}}} stages a patch in RAM |
| Config.Save | {"reboot":true} persists and restarts. Without restart only the pulse duration applies immediately |
| Sys.Reboot, Factory.reset | {} to restart or clear application configuration |
| FS.List, FS.Get, FS.Put, FS.Remove, FS.Rename | User files only under /user. Use filename, Base64 data and optional append on put, offset and len up to 768 on get, src/dst on rename |
| OTA.Begin, OTA.Write, OTA.End, OTA.Abort | Firmware stream as described below |

Config.Set accepts hardware.relayPin, ledPin, initialRelayStat, pulseTm and unlock, wifi.sta enable/ssid/pass, wifi.ap.ssid, fixed AP IP 192.168.4.1 and enable=true, and dash.enable/token. Use nested objects. To request a pulse on next boot, stage {"config":{"hardware":{"unlock":true}}} and save with reboot. The firmware clears the flag before pulsing. Keep only one configuration writer at a time. Mutating network or pin settings can make a device inaccessible or operate the wrong pin. Validate on a spare board.

## Updates

Use .pio/build/d1_mini/firmware.bin built for this target. Do not use the ESP32 binary, a merged image, a ZIP or an original Mongoose OS update. The portal is compiled into the image by tools/embed.py. Keep the flash layout unchanged. Verify your firmware source. This port has no mandatory image signature or automatic rollback.

Send OTA.Begin with {"size":N} where N is the exact binary length. Send consecutive OTA.Write requests with {"offset":0,"data":"BASE64"} and advance offset by the decoded byte count. Use 512-byte chunks on ESP8266. Confirm each queued response. Finish with OTA.End and {} to commit and reboot. OTA.Abort with {} cancels the transfer. A 90-second transfer timeout also cancels it. Use the same transport throughout. An update blocks door pulses. The adapter supports single text RPC frames. A cloud dashboard using another transfer protocol or large fragmented messages needs separate verification.

## Verification

    g++ -std=c++17 -Iinclude -Ilib/ArduinoJson-6.21.5/src checks/settings.cpp -o /tmp/settings && /tmp/settings
    g++ -std=c++17 -Iinclude checks/captive.cpp -o /tmp/captive && /tmp/captive
    python3 checks/protocol.py
    python3 checks/redirect.py
    python3 checks/portal.py

The last check requires Python Playwright and Chromium (optionally set CHROME to its executable). Host tests cover configuration, credential omission, timeout rollover, JSON envelopes and a simulated updater. The portal tests mock the endpoints. They do not establish hardware, live cloud, or production readiness.

Dependencies bundled under lib include ArduinoJson 6.21.5 and arduinoWebSockets 2.6.1 with their licenses. Original project license in LICENSE. The root certificate is bundled in include/ISRG_Root_X1.pem.
