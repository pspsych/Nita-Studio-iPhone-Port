# Nita Studio iOS Port

iPhone and iPad version of **Nita's Studio**, the mod editor for Snake Engine (3DS).
Built for **iOS / iPadOS 15 and up** (64-bit devices).

- Your mods live in **Files → On My iPhone → NitaStudio**.
- FFmpeg is built into the app, so there is nothing else to install.
- Also available for [Android](https://github.com/pspsych/Nita-Studio-Android-Port).

> This is an early version and it has not been widely tested on real devices. If something fails, please open an issue with your device model and iOS version.

---

## Install

Apple only allows apps from outside the App Store if they are signed with your own Apple ID, so the `.ipa` has to be installed with one of these tools:

- [Sideloadly](https://sideloadly.io) (Windows or Mac)
- [AltStore](https://altstore.io) (Windows or Mac)
- [SideStore](https://sidestore.io)

1. Download `NitaStudio-iOS.ipa`.
2. Open it with one of those tools and sign in with your Apple ID.
3. On the device, go to **Settings → General → VPN & Device Management** and trust your Apple ID.
4. On iOS 16 or later, also turn on **Settings → Privacy & Security → Developer Mode**.

With a free Apple ID the app stops opening after 7 days until you sign it again. Your mods are kept as long as you install over the existing app. **Deleting the app deletes the `NitaStudio` folder**, so export your mods first.

## Your mods

- **Add a mod:** copy its folder to **Files → On My iPhone → NitaStudio**, or tap **+ Add Mod** and pick the folder. If you have a `.zip`, tap it in Files to unzip it first.
- **Take a mod out:** open it and use **Export → Export Mod (.zip)...** to share it, save it or send it to your computer.
- Images and videos can also be picked from **Photos**.

iOS needs no file permission for this folder, so the app never asks for one.

## Touch controls

| Gesture | Action |
|---|---|
| Tap | Select / press |
| Long press | Menu (same as right click) |
| Drag a number sideways | Change its value |
| Double-tap a number | Type a value |
| Two fingers on the canvas | Pan and zoom |
| On-screen arrows (`x1` / `x10`) | Move by 1 or by 10 |
| `[ ]` | Full-screen canvas |
| `Obj` / `Off` / `Pos` / `Mov` | Choose what dragging moves |

A mouse or trackpad and a physical keyboard are also supported.
If everything looks too big or too small, go to **IDE Settings → HUD Scale**.

## Differences from the Windows version

- *Windows Tools* does not exist here. **iOS Tools** takes its place.
- *Run with Citra / Azahar* is replaced by **Export**, because iOS does not let one app write into another app's folder.
- On small screens, the file explorer fills the whole work area instead of sitting at the bottom.
- There is no window blur.
- When you edit a base game, week and album images are saved as separate files instead of being packed back into their atlas.
- 3D mode, "Eye" and Tween Slop were rebuilt and are not identical to the original.
- Some messages are in Spanish.

---

## Building

### With GitHub Actions
Every push to `main` runs the **Build IPA** workflow on a GitHub Mac. When it finishes, open it in the **Actions** tab and download **NitaStudio-iOS** under *Artifacts*. The first run is slower because it also builds FFmpeg; later runs reuse it.

Pushing a tag that starts with `v` also creates a release with the `.ipa`:
```bash
git tag v1.0.0 && git push origin v1.0.0
```

### On a Mac
Install Xcode, then:
```bash
bash build-ios.sh
```
The result is `salida/NitaStudio-iOS.ipa`.

```
ios/               window, touch, keyboard and files (UIKit)
src/core/          formats (T3X, RawTex, ADP, SNAKY), drawing, sound
src/core/fflib.cpp FFmpeg inside the app
src/ui/            editor screens
assets/            Nita's Studio assets
build-ffmpeg.sh    downloads and builds FFmpeg, x264, Ogg and Vorbis
build-ios.sh       builds the app and the .ipa
```

---

## Licenses

This port is distributed under the **GPL v3** (see `LICENSE`) because it includes FFmpeg with x264 and code from tex3ds. Nita's Studio assets and images belong to their author.

| Component | License |
|---|---|
| [FFmpeg 7.1.1](https://ffmpeg.org) (with x264, Ogg, Vorbis) | GPL v3 |
| [tex3ds](https://github.com/devkitPro/tex3ds) (T3X/ETC1 compression) | GPL v3 |
| [Dear ImGui 1.93.1](https://github.com/ocornut/imgui) | MIT |
| [miniaudio](https://miniaud.io), [stb_image](https://github.com/nothings/stb) | Public domain / MIT |
| [nlohmann/json 3.11.3](https://github.com/nlohmann/json) | MIT |
| rg_etc1 | zlib |
| DejaVu Sans and Open Sans fonts | Free (Bitstream Vera / OFL or Apache 2.0) |
