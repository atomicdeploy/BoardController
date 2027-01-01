# Lampcontroller MQTT

The standard lamp build has native MQTT disabled. Local lamp HTTP, WebSocket and the existing external MQTT-to-HTTP bridge work independently. Native MQTT is a separate, optional outbound connection. Never provision this board on the bridge's command topic.

## Provisioning a private build

Use the ignored `firmware/lampcontroller/~secrets.h`. Define the settings before including `LampMqtt.h`. Keep private values out of the compiler command line and review material. A provisioned binary contains recoverable credentials. Keep that binary private and retain the firmware transfer authorization check.

| Macro | Value |
|---|---|
| `LAMP_MQTT_ENABLED` | `1` for the private build |
| `BOARD_LAN_ONLY` | Board CLI `--lan-only` prohibits native MQTT at compile time |
| `BOARD_INSECURE_MQTT_NO_VERIFY` | Defaults to `0`. The isolated bench profile requires Board CLI `--no-mqtt-verify` and a private or loopback IPv4 literal. |
| `BOARD_NTP_SERVER` | Optional quoted time server. For an isolated broker test, use a private IPv4 address such as a LAN router serving NTP. The default for that test is the broker IP. Public servers and hostnames are refused in the isolated profile. |
| `LAMP_MQTT_HOST` | Quoted broker DNS hostname matching its certificate |
| `LAMP_MQTT_PORT` | TLS port, defaults to 8883 |
| `LAMP_MQTT_CA_PEM` | Quoted multiline PEM trust anchor with newline escapes |
| `LAMP_MQTT_USER`, `LAMP_MQTT_PASSWORD` | Unique broker credentials for this device |
| `LAMP_MQTT_TOPIC` | Quoted private prefix, 1–63 letters, digits, hyphens, underscores or slashes, without empty segments |

The base topic is `<prefix>/<board_id>`. Restrict this device to reading its own `/command` and writing its own `/availability`, `/status` and `/event`. Authorize only trusted senders to publish commands. Prohibit retained commands at the broker and clear any old retained command before enrollment. PubSubClient does not expose the retain flag to its callback. The device checks the boot identity and deadline independently.

BearSSL requires TLS 1.2 and verifies the configured trust anchor, time and host. Allow a 4096-byte receive fragment and 512-byte transmit fragment. A broker requiring larger incoming records may fail to connect. The device waits for Wi-Fi and a usable UTC clock, then requires at least 18000 free heap bytes and a 7000-byte contiguous block before connecting. Failed attempts back off for 15, 30 and then 60 seconds measured from completion. DNS, TCP and TLS handshakes are synchronous. Measure application responsiveness, memory and reconnect behavior on the intended board before enabling this profile in production.

The explicit test-only exception disables broker certificate verification. It cannot authenticate the server, so keep it on an isolated bench with synthetic credentials and no physical load. The address must be four decimal octets in RFC 1918 or loopback space. Hostnames, public addresses, leading zeros, signs and whitespace fail admission. Do not deploy the exception. A private IP alone provides no proof of identity.

## Sending commands

Read the current retained `/status` for the board and boot identities. Publish one JSON object of at most 512 bytes to `/command`. Generate the following fields for each request.

| Field | Admission |
|---|---|
| `command` | `on`, `off`, `get` or `toggle` |
| `lamp_id` | Integer 1 to 4. The lamp owner decides whether that lamp is enabled. |
| `board_id`, `boot_id` | Exact current identity from status |
| `revision` | Current unsigned catalog revision from `/status` at `state.revision`, including zero. A catalog change invalidates pending commands for the earlier assignment. |
| `client_version` | Supported sender release under the shared BoardCore policy |
| `request_id` | Fresh identifier of 1–40 alphanumerics, underscores or hyphens |
| `expires_at` | UTC Unix timestamp in seconds, strictly in the future and at most 60 seconds ahead |

Use ordinary JSON string and integer encodings. Whitespace between tokens is accepted. Duplicate keys, trailing payloads and noncanonical encodings are rejected. The shared guard reserves each admitted ID before dispatch, including rejected or disabled lamps. Its 32 live entries survive transport reconnects, and full capacity rejects new commands until a deadline expires. Invalid or repeated envelopes never invoke the lamp owner.

The retained `/availability` uses `online` and an `offline` last will. A nonretained `/event` carries a command result with the original ID and `accepted`. Retained `/status` includes the owner state on connection, after an admitted request and every 15 seconds. Delivery is QoS 0. A completed socket write does not prove broker subscription, physical light output or receipt by another client. After a lost response check state before issuing further actions, especially toggles.

## Evidence

Run the host profile matrix with a C++17 compiler and the ArduinoJson 7.4.3 source directory. Use `py -3` in place of `python3` on Windows if needed.

```sh
python3 -B tests/lamp_mqtt_profiles.py /path/to/ArduinoJson/src
```

The script runs default-off, LAN-only, verified TLS, isolated loopback and denied public-destination fixtures. It also checks that invalid flags, missing CA, LAN plus native MQTT and a test flag without MQTT fail compilation for the expected reason. These checks use a synthetic broker and perform no network requests.

`tests/lamp_mqtt_test.cpp` uses the real shared guards and ArduinoJson with the repository's simulated Wi-Fi and MQTT transport. Compile with C++17 and include the repository root, `tests/lamp_mqtt_stubs`, `tests/cloud_service_stubs` and the ArduinoJson source directory. Define `TEST_DISABLED` to check the default build without cloud dependencies.

The test covers TLS version selection, admission, stale assignments, duplicate and malformed commands, low or fragmented memory, timer wraparound, failed subscription, disconnect and replay, disabled lamp rejection, the first retained connection status and partial writes. It does not negotiate TLS or operate hardware. Live acceptance needs a private broker enrollment, rejected-CA check, authorized command and state round trip, physical verification and reconnection measurements.
