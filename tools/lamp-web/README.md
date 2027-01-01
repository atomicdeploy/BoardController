# Rayan Lamp browser controls

The ESP8266 serves the app from flash. Browsers receive a compressed page with
embedded CSS and JavaScript. Text clients keep the lamp artwork and JSON
clients can request the live catalog. The [firmware guide](../../docs/LAMPCONTROLLER.md)
documents the routes, build profiles and settings.

Build the installed lamp with `--lan-only --slots 1 --artwork generic_lamp --auth-mode optional`.
This profile has no account on first use. Settings → Accounts lets the owner
choose a username and password if they decide to enable sign-in. All clients
use the same BoardSession cookie or account credential. The browser's optional
token copy is governed by `--token-storage cookie|memory|session|local`.
Changing appearance does not change the device configuration.

The lamp uses an explicit on or off command and waits for confirmation.
WebSockets carry updates and BroadcastChannel keeps open tabs in sync.
The worker caches only the offline page and static presentation resources.
An offline tab never queues a relay change. Service workers need a browser
secure context, such as HTTPS or localhost. Direct HTTP on the lamp still
serves the controls, manifest and icons.

## Generation and verification

Run from the repository root. Commit the source assets and both generated
headers together. The check command reads files without rewriting them.

```sh
node tools/lamp-web/generate.mjs
node tools/lamp-web/generate.mjs --check
node tests/lamp_web_test.mjs
```

The optional Chromium test requires Playwright. Set `CHROME` to an installed
browser if needed. The test serves a synthetic controller on loopback,
checks two-tab updates, login, logout and offline navigation, and records
matching light and dark states at phone and desktop sizes. Supply a prior
decompressed firmware page as the second argument for before-and-after
captures, or omit both arguments to run without captures.

```sh
node tools/lamp-web/browser.mjs build/lamp-browser-review build/previous.html
node tools/lamp-web/preview.mjs build/lamp-browser-review
```

Open the saved [animated comparison](../../docs/lampcontroller/web-comparison.html)
locally. Its images use synthetic state and contain no live network or user
data. Browser tests do not measure free heap on a physical ESP8266.

## Attribution

The earlier Rayan Lamp visual design and theme behavior drew on
`webui/src/components/lamp-visual.tsx`, `webui/src/styles/app.css` and
`webui/src/theme.ts` at `b5847a0c86f9931a86048d418ff8ff5045f52b0a`
under the [MIT license](LICENSE). The new lamp artwork, theme choices
and companion icon assets are maintained in this directory.

The alternate `--artwork desk_lamp` selects a desk icon at compile time. To preview it in the loopback browser tests, set `LAMP_ARTWORK=desk_lamp`. The catalog holds each physical finish, including the red Rayan Lamp. The accent is a browser preference. Test changes with the body in both states and the four-output profile.
