# Packaging and releases

## What gets built

| Platform | Packages | Contents |
|----------|----------|----------|
| Windows x64 | `Instaprobe-<ver>-windows-x64.exe` (NSIS installer), `.zip` | `bin/instaprobe.exe` + Qt (windeployqt) + MSVC runtime, Start-menu entry, uninstaller |
| macOS (universal, 13+) | `Instaprobe-<ver>-macos-universal.dmg` | `Instaprobe.app` (macdeployqt), drag to Applications |
| Linux x86_64 | `Instaprobe-<ver>-linux-x86_64.AppImage`, `.tar.gz` | `bin/`, `lib/`, `plugins/`, `qml/` (Qt deployment), desktop entry, icon, AppStream metadata |
| KiCad plugin | `instaprobe-kicad-plugin-<ver>.zip` | KiCad *Plugin and Content Manager ▸ Install from File…* |

Every package also contains the licence, the API and protocol docs, and the
KiCad plugin with its `install.py`.

## How it works

* `cmake --install` bundles Qt with Qt's own deployment API
  (`qt_generate_deploy_qml_app_script`): windeployqt on Windows, macdeployqt
  on macOS, and a relocatable tree with `qt.conf` and `$ORIGIN` rpath on Linux.
  Turn it off with `-DINSTAPROBE_DEPLOY_QT=OFF`, e.g. for distribution
  packages built against the system Qt.
* CPack turns the install tree into the packages above. The Linux AppImage
  is wrapped around the same tree by `packaging/linux/make-appimage.sh`.
* macOS: the bundle is signed as the very last install step. It is signed
  ad-hoc by default, or with `CODESIGN_IDENTITY` (a Developer ID) when that
  environment variable is set. The camera entitlement is in
  `packaging/macos/entitlements.plist`.
* Icons: `packaging/icons/instaprobe.png` (Linux), `packaging/windows/instaprobe.ico`,
  `packaging/macos/instaprobe.icns`. They are generated from `icons/orange/scan-circle.svg`.

## Building packages locally

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<Qt>/6.10.2/<platform>
cmake --build build
cmake --build build --target package           # NSIS+zip / DMG / tar.gz
packaging/linux/make-appimage.sh build         # Linux only
python3 kicad_plugin/package_pcm.py --version 0.2.0 --output dist
```

Universal macOS binary: add `"-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0`.

Requirements: Qt 6.10 with Multimedia, SerialPort, HttpServer, WebSockets and
gRPC/Protobuf; `protoc`; Ninja; NSIS on Windows.

## CI and releases

* `.github/workflows/ci.yml`: every push to `main` and every pull request
  builds and runs all tests on Linux, Windows and macOS, plus the KiCad plugin
  tests.
* `.github/workflows/release.yml`: a tag `vX.Y.Z` builds and tests on all
  three platforms, builds the packages and the KiCad plugin package, and
  publishes a GitHub release with `SHA256SUMS.txt`. The tag must match
  `project(instaprobe VERSION X.Y.Z)` in `CMakeLists.txt`.
  `vX.Y.Z-<suffix>` (e.g. `-rc1`) is published as a pre-release, which the
  in-app update check ignores.
* Both use `.github/actions/setup-build` (Qt 6.10.2 with the required
  modules, protoc, Ninja, compiler environment).

### Optional secrets

| Secret | Purpose |
|--------|---------|
| `MACOS_CERTIFICATE` | base64 of the *Developer ID Application* certificate (.p12) |
| `MACOS_CERTIFICATE_PASSWORD` | its password |
| `MACOS_SIGNING_IDENTITY` | e.g. `Developer ID Application: Bitcrush QA FlexCo (TEAMID)` |
| `APPLE_ID`, `APPLE_TEAM_ID`, `APPLE_APP_PASSWORD` | notarization (app-specific password) |

Without them the DMG is signed ad-hoc. macOS then asks users to confirm the
first start (right-click ▸ Open). Windows builds are unsigned, so SmartScreen
warns on first start; adding Authenticode signing needs a certificate.

## Sources shared with the firmware

`external/common/` holds copies of two directories from the firmware
repository's `common/`: `ip_frame/` (the serial frame codec) and `can_proto/`
(the CAN protocol header). The firmware repository is private, so they are
copied, not linked as a submodule. When the host protocol changes, copy
both directories again; `external/common/README.md` explains how.

* A firmware checkout next to this repository (`../common`) is used
  automatically when `external/common` is missing, or set
  `-DINSTAPROBE_COMMON_DIR=<path>`.
* `tst_firmware` runs the CAN updater against the real gantry bootloader
  sources. It is built only with `-DINSTAPROBE_GANTRY_FW_DIR=<firmware>/instaprobe_gantry`;
  otherwise it is skipped.
