# Rayan Lamp browser controls

The lampcontroller root responds to the requested media type. Browser HTML
uses one gzip resource stored in flash. A text request retains the original
lamp artwork. To use the API, request JSON explicitly.

The controller reports up to four channels. Unlocking verifies the maintenance
token by requesting the primary channel's current state. Only use this page
on a trusted network because HTTP carries the token in cleartext. The token
stays in page memory. Locking, leaving the page, a failed status check, or a
different board or boot clears it. Appearance preferences are independent of
device settings.

Each write checks the current board, boot and catalog revision first. Lamp
commands and configuration include all three values in the form body. The
buzzer endpoint accepts only `enabled`, so its target check occurs before
the request. The page never retries a write. Switching a relay uses an
explicit target state and observes the acknowledgement before repainting.
The primary relay stays on GPIO 5 and only its name is editable. Turn off an
expansion lamp before changing its wiring.

## Build and verification

Run these commands from the repository root. Generation uses Node built-ins,
the shared portable gzip helper, the Studio palette, the canonical application
SVG and the lamp's existing text artwork. It updates the generated header only
when its contents change. Commit source and generated changes together.

```sh
node tools/lamp-web/generate.mjs
node tools/lamp-web/generate.mjs --check
node tests/lamp_web_test.mjs
```

Compile and run `tests/lamp_web.cpp` as a C++17 host test for content
negotiation, headers and the flash-backed response pointer.

For optional browser verification, make Playwright available to Node and set
`CHROME` to an installed Chromium binary if needed. Use a fresh capture
directory for each run. The browser test can also run without an output
directory to skip screenshot capture.

```sh
node tools/lamp-web/browser.mjs build/lamp-browser-review
node tools/lamp-web/preview.mjs build/lamp-browser-review
```

Open [the animated comparison](../../docs/lampcontroller/web-comparison.html)
locally. All four viewport and theme combinations use the original text
response and the exact decompressed firmware page. The embedded content
policy is active. The fixture replaces HTTP responses with synthetic data,
uses no device credentials and never contacts a board. It covers command
and settings responses, interrupted status reads, credential rejection, stale
edits, changed boot identity, pin conflicts, UTF-8 byte limits and hidden-tab
polling. Separate narrow-screen runs use 320 CSS pixels at 1.25 device scale.
These tests do not measure free heap on a physical ESP8266.

## Reuse

The bulb geometry and lighting treatments adapt RayanLamp's
`webui/src/components/lamp-visual.tsx` and `webui/src/styles/app.css` from
`b5847a0c86f9931a86048d418ff8ff5045f52b0a` under the [MIT license](LICENSE).
The single accessible control label replaces a second image label. Shared
SVG gradients replace per-channel definitions. Theme resolution follows
`webui/src/theme.ts` and BoardController's `assets/themes/browser-appearance.js`.
Only the theme preference is updated. Other BoardController preferences
are retained. The standalone page avoids a second runtime or remote asset
requests on this ESP8266 target.
