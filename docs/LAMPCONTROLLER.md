# Rayan Lamp on ESP8266

Use the standalone `lampcontroller` role for the original lamp. The network product remains `rayanlamp`. An existing valid hostname survives the upgrade, including its case. A blank installation defaults to `rayanlamp.local`. The presentation name is Rayan Lamp. BoardController describes the firmware, never a replacement DHCP name. This role has no AVR, weighing, receipt or LED-matrix duties.

## Build and update

Use the repository wrapper. It checks the shared contract and binds the dedicated storage boundary. The Arduino profile alone does not set the required linker flags. From the repository root on Windows run

```powershell
.\board.cmd firmware --target esp8266 --game-mode lampcontroller --lan-only
.\board.cmd lamp --action Status --run
.\board.cmd lamp-upload
.\board.cmd lamp-upload --recovery-directory C:\Protected\Lamp --expected-hash <running-md5> --run
```

On Linux use `node tools/board.mjs` with the same build arguments. Use Node 22.4 or newer for live WebSocket progress, PowerShell 7.2+, Arduino CLI, ESP8266 3.1.2 and the libraries in the lamp sketch profile. The wrapper selects the patched ESP Async WebServer 3.12.1. Standard builds use incremental compilation. Supply `--clean` for a fresh build. Supply `--plan` to see the invocation. `NO_COLOR`, redirected logs and a dumb terminal select plain output.

The upload command defaults to an offline manifest check. Its explicit write path is for an existing Rayan Lamp with maintenance access and a Windows CurrentUser DPAPI recovery set. It checks the original device, current hash, channel state, credentials and return space. It submits one multipart POST. It requires the exact acknowledgement and verifies the entire running sketch by SHA-256 after reboot. After a lost connection check the reported hash before another attempt. The older unauthenticated first-install route is outside this updater.

Provision `FW_OTA_BEARER_TOKEN` in the ignored `firmware/lampcontroller/~secrets.h` using an independent random value of at least 32 characters. Without it, configuration writes and image transfers are closed. Never publish a provisioned binary or header. Plain HTTP and Telnet belong on an isolated trusted LAN. The bearer travels over that network. The original primary lamp commands remain available to LAN integrations without a token.

## Network options

| Build option | Behavior |
|---|---|
| `--lan-only` | No native broker or public NTP requests. Local discovery and the external HTTP gateway still work. |
| Neither flag | Network time enabled. If provisioned, the native broker uses TLS 1.2 with trust-anchor and hostname verification. |
| `--no-mqtt-verify` | Explicit isolated test. TLS remains enabled. Certificate validation is skipped for a private or loopback IPv4 literal only. Uses NTP on the broker IP unless a private `BOARD_NTP_SERVER` is set. Requires native broker provisioning. Use test credentials. |

The two flags conflict. They apply to the standalone ESP8266 role. LAN-only is an application policy. Enforce egress isolation separately at the router. See [MQTT admission and provisioning](LAMP-MQTT.md). The external gateway and native client need distinct command topics. Existing gateway users can keep the smaller LAN image. Native TLS requires adequate free heap and a synchronized clock. A compiled image alone cannot establish that the board has negotiated a TLS session.

## Owner and protocol map

Open the saved hostname in a browser. HTML uses a self-contained compressed page. A terminal requesting text at the same path still receives the original ON/OFF artwork. The API accepts JSON or URL-encoded fields for configuration. Send `Accept: application/json` or `Accept: text/plain` to select an available representation. Without a specific preference, the simple routes return text and the management routes return JSON. Unsupported response formats are rejected before the lamp changes.

| Device shell | HTTP and WebSocket | Access |
|---|---|---|
| `get Lamp` | GET `/lamp/get`, WS `get`, SwitchPower GetStatus | Primary channel, ON or OFF |
| `set Lamp ON`, `set Lamp OFF` | GET or POST `/lamp/on`, `/lamp/off`, WS `on`, `off` | Primary relay. Text acknowledgement is exactly `ok!` |
| `lamp 1 toggle` | GET or POST `/lamp/toggle`, WS `toggle` | Never automatically retry a toggle |
| `lamps`, `lamp 2 get` | GET `/api/lamps` or `/api/status`, WS `lamps` | Current identity, slots, available storage, network policy and revision |
| `lamp 2 on`, `lamp 2 off` | POST `/api/lamps/control`, WS `lamp:2:on:REVISION` | UART or authenticated request. WS uses the bearer at upgrade |
| `lamp 2 name Desk`, `lamp 2 pin 12`, `lamp 2 active_low 1`, `lamp 2 enabled 1` | POST `/api/lamps/config` | UART or authenticated complete slot. Switch off before changing the wiring |
| `beep 1`, `buzzer`, `buzzer off` | `/beep?count=1`, GET or POST `/api/buzzer` | Muting persists. Writes need UART or bearer. POST JSON uses a boolean enabled field, form data uses 0 or 1 |
| `status`, `get Hostname`, `get Uptime`, `get Firmware_Hash` | `/info`, `/debug/info`, `/update/info`, `/wifi/status` | Diagnostics. Use the update metadata for the running raw hash |
| `get Station_SSID`, `get AP_SSID` | `/config/st`, `/config/ap` | Network reads redact passwords |
| `set Station_Password`, `set AP_Password` | No network password-write route | Physical UART. Use the masked prompt, never inline credentials |
| `set Hostname NAME`, `save`, `restore`, `connect`, `reboot` | Physical administration only | Restore reloads saved settings, separate from a firmware rollback |
| `art`, `tui`, `controls`, `edit` | GET `/` or the device terminal | Original artwork and five PortableShell pages |
| No direct command | POST `/update`, GET or HEAD `/firmware/download` | Protected sketch transfers, single byte ranges and conditional downloads |

Read `board_id`, `boot_id`, and `revision` from the current status. Include all three with every channel POST. Control adds integer `id` and string `action` (get, on, off, toggle). Configuration adds `id`, `name`, integer `pin`, boolean `enabled` and boolean `active_low`. A stale target returns 409. Refresh before editing. Names accept 1–32 bytes of valid UTF-8. A write cannot reassign an active output or introduce a pin conflict. Acknowledgement reflects controller state. Physical illumination needs a separate observation.

Use UART0 at 115200 baud, 8N1. A USB-to-UART adapter and direct UART share this port. Avoid concurrent electrical drivers. The ESP8266 has no independent native USB CDC peripheral. Two Telnet sessions may run alongside UART, each with a separate editor and output queue. Use `view ansi`, `view ascii` or `view plain`, `layout horizontal` or `layout vertical`, and `theme default|cyan|violet|red|onedark`. In the panel, Tab changes page, Enter edits, F2 opens a choice and Esc returns. The five pages are Device, Network, Terminal, Cloud and Clock. Telnet can control the primary lamp and change session presentation. Network and expansion edits belong to UART or supported authenticated HTTP calls.

## Hardware and recovery

Channel 1 remains active-high on GPIO5, the switch uses GPIO4, and the buzzer uses GPIO15. Channels 2–4 ship disabled. Commission only connected relays on GPIO12, GPIO13 and GPIO14. No expansion GPIO is enabled automatically. The 1 MiB QIO layout reserves 16 KiB beginning at 0xf7000. Two alternating catalog sectors have independent checksums, sequence numbers and read-after-write verification. EEPROM remains at 0xfb000. No filesystem is mounted or formatted.

The normal image can replace itself. Larger TLS builds require a two-step update. Build the LAN-only image first and retain its gzip and manifest in `build/lampcontroller-lan`. Provision the native broker and build the appropriate profile. The packager checks that both directions fit. The uploader checks the maintenance key in the return image. Return to the smaller image before the next large transfer. Each write requires its own current hash and explicit invocation. Export the catalog and disable any secondary relays before reverting to the single-lamp application. Older OTA staging can overwrite the catalog sectors. Sketch recovery preserves EEPROM and cannot repair erased settings or replace a full physical backup.

## Verification

Run `python3 -B tests/lamp_suite.py --arduino-json /path/to/ArduinoJson/src` with a C++17 compiler and the tools above. It covers the actual parsers, shell, two Telnet sessions, access rules, relay catalog, display formats, UI, transfer integrity and broker admission. The host broker harness uses a simulated TLS client. Hardware acceptance must separately cover the deployed broker path, reboot, a byte-for-byte readback, preserved network settings, actual light changes and any commissioned expansion hardware.

See the [web comparison](lampcontroller/web-comparison.html) and [terminal replay](lampcontroller/shell-comparison.html). Download the HTML files and open them locally to run the synthetic comparisons.
