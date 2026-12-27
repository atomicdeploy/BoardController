# BoardController installation identity

The canonical source is [atomicdeploy/BoardController](https://github.com/atomicdeploy/BoardController).
An existing clone can keep its branches, working files and history.

```sh
git remote set-url origin https://github.com/atomicdeploy/BoardController.git
git fetch origin
```

## Choose the installation before building

Normal builds use the new application ID, user profile and storage namespaces.
For an existing installation use a full checkout and open a **dedicated
PowerShell session**. Load the published identity before running the normal
build wrappers. These examples only print plans.

```powershell
. ./tools/use-existing-installation.ps1
./tools/build-desktop.ps1 -Plan
./tools/build-mobile.ps1 -Mode ApkPreview -BuildOnly -BoardProductionHold -Plan
./tools/build-firmware.ps1 -Target esp32s3 -Plan
```

The helper reads only the public product name at the last pre-rename commit.
It sets process variables in this shell. It does not read secrets or write to
devices. Close the shell before preparing a clean installation. Keep the same
profile for every subsequent update to a given installation. Label and store
the two sets of build outputs separately.

| Surface | In-place upgrade requirements |
|---|---|
| Android | Use the original signing key, installed package ID and a higher version code for an update. Use the wrapper so Gradle and Dart receive the same package and settings keys. Confirm the installed ID and signer before offering an APK. Never uninstall first. |
| Windows | Stop the old client normally, retain the previous executable and owner marker, and place BoardController.exe in the same directory. The upgrade build reads the original preferences path and Credential Manager namespace. Keep the management base unchanged. Initializing a managed upgrade requires the same profile and verified owner marker. |
| ESP and AVR | Back up settings first. Keep board IDs, access records, EEPROM layouts, authentication, host keys, MQTT topics, and the original flash and wiring profile. The upgrade plan keeps the original private NVS namespaces. The rename alone gives no authority to flash a board. |
| Browser | Use the same origin. On startup, an unambiguous prior application workspace supplies missing display preferences and per-board public drafts. Existing destination entries win. Session keys and secrets are excluded. Retain the old origin for rollback. |
| Management and relay services | Before any cutover, stop writes and back up the service database, authenticated configuration, exact service owner and data permissions. Reuse that database and private configuration under the same owner. Keep previously configured base URLs routed to the same service. Do not initialize a fresh account store or publish mixed application families on one feed. |

Use the matching `BOARD_ANDROID_PACKAGE` for the management service, release
publisher and verification tools on an existing feed. Keep the original
credentials and signing material on their respective systems. If a package,
owner, settings path or signer differs, stop and retain the prior build.

## Coordinated cutover

Discovery, HTTP identity headers, application metadata, service paths and
device profiles now use BoardController. Update clients and their matching
firmware and service endpoints together in a maintenance window. Old clients
may reject the new advertisement. Retain the previous images and data until
peer identity, settings, signed updates and recovery have been verified.
The source change performs no deployment or automatic device operations.
