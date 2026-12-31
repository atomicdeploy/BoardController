# Rayan Lamp on ESP8266

Use the standalone `lampcontroller` role for the original lamp. The network product remains `rayanlamp`. An existing valid hostname survives the upgrade, including its case. A blank installation defaults to `rayanlamp.local`. The presentation name is Rayan Lamp. BoardController describes the firmware, never a replacement DHCP name. This role has no AVR, weighing, receipt or LED-matrix duties.

## Build and update

The build uses [AtomicDeploy/ESPAsyncWebServer](https://github.com/atomicdeploy/ESPAsyncWebServer)
at the exact commit recorded by the Git submodule in `external/ESPAsyncWebServer`.
Use Git and clone with `--recurse-submodules` for offline builds. A normal first
build initializes the dependency if missing. After a branch or pin change,
inspect local changes and run `git submodule update --init -- external/ESPAsyncWebServer`.
Avoid `--remote` because it bypasses the selected revision. For direct Arduino
profile builds and host tests, initialize the submodule first. Run
`python3 -B tests/test_upnp_methods.py` to check the shared parser and adapters.

Use the repository wrapper. It checks the shared contract and binds the dedicated storage boundary. The Arduino profile alone does not set the required linker flags. From the repository root on Windows run

```powershell
.\board.cmd firmware --target esp8266 --game-mode lampcontroller --lan-only --slots 1
.\board.cmd lamp --action Status --run
.\board.cmd lamp-upload
.\board.cmd lamp-upload --recovery-directory C:\Protected\Lamp --expected-hash <running-md5> --run
```

On Linux use `node tools/board.mjs` with the same build arguments. Use Node 22.4 or newer for live WebSocket progress, PowerShell 7.2+, Arduino CLI, ESP8266 3.1.2 and the libraries in the lamp sketch profile. The standalone target selects the shared HTTP server and reserves one TCP segment per response. Other controllers retain their existing library and buffer settings. Standard builds use incremental compilation. Supply `--clean` for a fresh build. Supply `--plan` to see the invocation. `NO_COLOR`, redirected logs and a dumb terminal select plain output.

The upload command checks the package offline unless you add the expected hash, recovery directory and explicit write switch. It verifies the original device, current application, lamp state and space. After a single multipart request it verifies the complete running sketch by SHA-256. If acknowledgements are lost, inspect the device before another attempt. The one-time migration from the earlier maintenance build accepts `--migrate-legacy` with its existing sealed record. The replacement must omit that secret. Subsequent keyless updates omit this option.

Firmware transfer uses the same optional account credential as the controls. When sign-in is enabled, supply `--token-file` with that account's DPAPI-protected session file. On devices reporting less than 8 KiB of available heap the uploader uses a single connection, checks the outputs again over HTTP and paces the transfer in smaller chunks. Other devices stream progress over WebSocket. Both paths check the acknowledgement, running hash, settings and full sketch readback.

## Profiles and accounts

Build the single-output Rayan Lamp with `--lan-only --slots 1`. Its dashboard, API, WebSocket controls and shell expose only the wired relay. Other boards may select one through four slots. Existing catalog bytes are preserved across changes of profile.

| Option | Effect |
|---|---|
| `--auth-mode optional` | Default. No preconfigured account or key. Sign-in remains off unless explicitly enabled under Settings → Accounts. |
| `--auth-mode off` | Omits account management and sign-in handlers. No controls or login prompt. |
| `--auth-mode on` | A new installation starts with credentials provided in the ignored header. Do not build these into the single-output installation. |
| `--token-storage local` | Default. Persist the login token in localStorage on a signed-in device. |
| `--token-storage session` | Keep a token in sessionStorage for the tab. |
| `--token-storage memory` | Keep the browser copy in memory. |
| `--token-storage cookie` | Omit the browser-readable token. The HttpOnly BoardSession cookie is sufficient. |

Use `GET /api/auth/info` to discover availability, enablement and the browser policy. When enabled, sign in with `POST /login` using form fields `username` and `password`. Basic or Bearer can be presented to the same endpoint. The browser receives a BoardSession cookie scoped to / with HttpOnly and SameSite Strict. Machine clients that need a token even in cookie-only mode set `X-Board-Client: machine`. One token per account is reused until expiry, revocation or reboot. Dynamic sessions expire after 30 minutes idle. A static token belongs to that account until replaced or removed. Signing out clears the cookie and browser copy. Replacing the static token or removing the account revokes static access. The cookie remains a separate browser transport in each storage mode.

Clients can use the cookie, Authorization Basic, Authorization Bearer, X-Session-Key, X-Access-Key or X-Auth-Token. Explicit Authorization takes precedence. Do not put tokens in URLs. Use `POST /logout` to sign out and `GET /api/auth` for account and session status. The first owner can create, edit and remove additional accounts and clear dynamic sessions. Account writes use form fields `action`, `id`, `username`, `password` and `key`. Actions are save, remove, revoke and disable. An empty key selects dynamic issuance. There are three account positions including owner slot zero. Telnet accepts the same credentials when enabled. Leave the username blank to use an existing token at the masked prompt.

Anyone able to reach the keyless device can change settings, create the first account or update firmware. HTTP and Telnet carry data in cleartext. Keep this installation on its intended LAN. Stored device configuration, private headers and authenticated images require the same physical custody as Wi-Fi settings.

## Web and settings

The animated lamp and power button submit explicit on or off commands. The web app uses WebSocket events and BroadcastChannel, with no deferred offline switching. A service worker on a secure browser origin caches the manifest, icons and offline page only. Plain HTTP on a LAN hostname does not provide that browser capability. The local controls work without a worker.

| Settings page | HTTP interface |
|---|---|
| Info, client Wi-Fi, access point, connections | GET `/api/settings`. No saved password is returned. |
| Wi-Fi, hostname and access point | POST `/api/network` with hostname, mode, ssid, password, ap_ssid, ap_password, forget_sta and forget_ap. A failed client connection reverts after 35 seconds. |
| Wi-Fi scan, network discovery | POST then GET `/api/network/scan` or `/api/network/discover`. Discovery uses bounded UPnP advertisements. |
| Services, sessions, commands | POST `/api/settings` with action and value. Supports telnet, disconnect, save, reconnect, restart and mqtt when compiled. |
| Appearance, haptics | Per-browser settings synchronized across tabs. The default semantic palette follows the lamp state. |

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
| `lamp 2 on`, `lamp 2 off` | POST `/api/lamps/control`, WS `lamp:2:on:REVISION` | Additional outputs only. The WebSocket uses the same session at upgrade |
| `lamp 2 name Desk`, `lamp 2 pin 12`, `lamp 2 active_low 1`, `lamp 2 enabled 1` | POST `/api/lamps/config` | UART or a complete slot. Switch off before changing the wiring |
| `beep 1`, `buzzer`, `buzzer off` | `/beep?count=1`, GET or POST `/api/buzzer` | Muting persists. POST JSON uses a boolean enabled field, form data uses 0 or 1 |
| `status`, `get Hostname`, `get Uptime`, `get Firmware_Hash` | `/info`, `/debug/info`, `/update/info`, `/wifi/status` | Diagnostics. Use the update metadata for the running raw hash |
| `get Station_SSID`, `get AP_SSID` | `/config/st`, `/config/ap` | Network reads redact passwords |
| `set Station_Password`, `set AP_Password` | POST `/api/network` | Use the masked entry or write-only network form |
| `set Hostname NAME`, `save`, `restore`, `connect`, `reboot` | Device administration | Restore reloads saved settings, separate from a firmware rollback |
| `art`, `tui`, `controls`, `edit` | GET `/` or the device terminal | Original artwork and the available PortableShell pages |
| No direct command | POST `/update`, GET or HEAD `/firmware/download` | Sketch transfers under the selected account policy, single byte ranges and conditional downloads |

Read `board_id`, `boot_id`, and `revision` from the current status. Include all three with every channel POST. Control adds integer `id` and string `action` (get, on, off, toggle). Configuration adds `id`, `name`, integer `pin`, boolean `enabled` and boolean `active_low`. A stale target returns 409. Refresh before editing. Names accept 1–32 bytes of valid UTF-8. A write cannot reassign an active output or introduce a pin conflict. Acknowledgement reflects controller state. Physical illumination needs a separate observation.

Use UART0 at 115200 baud, 8N1. A USB-to-UART adapter and direct UART share this port. Avoid concurrent electrical drivers. The ESP8266 has no independent native USB CDC peripheral. Two Telnet sessions may run alongside UART, each with a separate editor and output queue. Use `view ansi`, `view ascii` or `view plain`, `layout horizontal` or `layout vertical`, and `theme default|cyan|violet|red|onedark`. In the panel, Tab changes page, Enter edits, F2 opens a choice and Esc returns. The Cloud and Clock pages follow the build capabilities. Telnet can control the primary lamp and change session presentation. Network and expansion edits belong to UART or the corresponding HTTP settings.

## Hardware and recovery

The first pair of reserved flash sectors holds the relay catalog. The second pair holds service preferences and, only when provisioned, account data. Each pair alternates successful writes independently. Credentials on an enabled controller are stored in the flash record, so keep its contents out of exports. The user can disable sign-in and remove accounts under Settings → Accounts. This removes them from the active configuration. It does not erase historical sectors or previous recovery archives.

Channel 1 remains active-high on GPIO5, the switch uses GPIO4, and the buzzer uses GPIO15. Expansion channels ship disabled and are omitted on a one-slot build. Commission only connected relays on GPIO12, GPIO13 and GPIO14. No expansion GPIO is enabled automatically. The 1 MiB QIO layout reserves 16 KiB beginning at 0xf7000. Two alternating catalog sectors have independent checksums, sequence numbers and read-after-write verification. EEPROM remains at 0xfb000. No filesystem is mounted or formatted.

The one-slot LAN image can replace itself. Larger TLS builds require a two-step update. Build the LAN-only image first and retain its gzip and manifest in `build/lampcontroller-lan`. Provision the native broker and build the appropriate profile. The packager checks that both directions fit. The uploader checks the return image and the access profile. Return to the smaller image before the next large transfer. Each write requires its own current hash and explicit invocation. Export the catalog and disable any secondary relays before reverting to the single-lamp application. Older OTA staging can overwrite the catalog sectors. Sketch recovery preserves EEPROM and cannot repair erased settings or replace a full physical backup.

## Verification

Run `python3 -B tests/lamp_suite.py --arduino-json /path/to/ArduinoJson/src` with a C++17 compiler and the tools above. It covers the actual parsers, shell, two Telnet sessions, access rules, relay catalog, display formats, UI, transfer integrity and broker admission. The host broker harness uses a simulated TLS client. Hardware acceptance must separately cover the deployed broker path, reboot, a byte-for-byte readback, preserved network settings, actual light changes and any commissioned expansion hardware.

See the [web comparison](lampcontroller/web-comparison.html) and [terminal replay](lampcontroller/shell-comparison.html). Download the HTML files and open them locally to run the synthetic comparisons.
