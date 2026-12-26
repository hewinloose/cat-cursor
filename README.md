<div align="center">

# Cat Cursor

**A desktop cat that follows your cursor, with separate macOS (Swift) and Windows (C++20, Win32 and Direct2D) apps.**

<p>
  <a href="README.md"><strong>English</strong></a>
  &nbsp;&middot;&nbsp;
  <a href="README_CN.md">简体中文</a>
  &nbsp;&middot;&nbsp;
  <a href="macOS/">macOS source</a>
  &nbsp;&middot;&nbsp;
  <a href="Windows/README.md">Windows guide</a>
  &nbsp;&middot;&nbsp;
  <a href="https://github.com/hewinloose/cat-cursor/releases">Releases</a>
</p>

<img src="docs/media/windows-motion.gif" alt="Windows animation preview: a Ragdoll walking, a Calico purring, a Golden Shaded cat rolling and a Black Tabby sleeping" width="960" />

</div>

---

## Build by platform

Run these commands from the repository root. Both apps use the 14 recordings in `Shared/Sounds/`. Neither requires the other platform's toolchain.

| Platform | Build command | Launch |
| --- | --- | --- |
| [Windows 10/11 x64](Windows/README.md) | `powershell -NoProfile -ExecutionPolicy Bypass -File .\Windows\build.ps1` | `build\windows\CatCursor.exe` |
| [macOS 14+](macOS/) | `./macOS/scripts/build-app.sh` | `build/CatCursor.app` |

## 🧶 Desktop yarn ball (Windows only)

Want company without a cat chasing your pointer? Press **`Alt+M`** or right-click the tray icon and choose **玩毛线球** (Play with yarn). The first time you turn it on, your cat runs to the bottom-right corner of the screen your pointer is on and sits down to play.

![A calico taps the yarn ball with alternating paws, chases it as you drag it away, then sits down to play again](docs/media/windows-yarn.gif)

- **Two taps at a time.** The cat taps twice with one paw, watches the ball slow down for about two seconds, then switches paws.
- **Drag the ball to play.** Hold the left mouse button and drag the ball. The cat follows, and the app remembers where you let go, even after a restart.
- **Keep working.** Moving the pointer, clicking and scrolling elsewhere won't interrupt play. `Ctrl+Alt+P` still pauses and resumes the app.

Press `Alt+M` again or choose **回到鼠标** (Follow cursor) from the tray menu to resume pointer tracking.

## ⚙️ Windows preferences and updates

Click the gear in the bottom-left corner of the Windows main window to open **偏好设置** (Preferences). To change the default `Alt+M` shortcut, choose a combination under **玩毛线球快捷键** (Yarn shortcut) and click **应用** (Apply).

- **开机自动启动 (Launch at startup)** — off by default. When enabled, it adds the `CatCursor` value under the current user's `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` key; no administrator rights are required.
- **自动更新 (Automatic updates)** — off by default. When enabled, the app checks the latest release of `hewinloose/cat-cursor` on GitHub in the background at every startup, verifies `CatCursor-vX.Y.Z-windows-x64.exe` against the release's `SHA256SUMS.txt`, and restarts to install only after you confirm. The directory containing `CatCursor.exe` must be writable so the update can replace it; otherwise the current version remains unchanged.
- **Uninstalling** — turn off **开机自动启动** in this popup first, quit from the tray menu, then delete `CatCursor.exe` and `%LOCALAPPDATA%\CatCursor`.

## Coats and animations

All images on this page were rendered by the Windows app in this repository. Both apps include Black, Orange, Tuxedo, Snow and Tabby. Windows adds Ragdoll, Calico, Golden Shaded, Silver Shaded, Siamese, Abyssinian and Black Tabby for a total of 12 coats.

![Front and side views of all 12 Windows coats](docs/media/windows-coats.png)

Open Settings from the Windows system tray to step through the 17 animations below. The last panel shows the skeleton overlay. See the [Windows guide](Windows/README.md) for more controls.

![The 17 cat animations, from walking and paw swats to rolling and sleeping, plus the skeleton view](docs/media/windows-clips.png)

---

The features, shortcuts and development notes below describe the macOS app.

## macOS Highlights

- **Real-Time 3D Procedural Rig & SDF Sticker Renderer**: No pre-baked video sprites. Every frame is solved from an analytic 3D skeleton with 2-bone leg IK, a 12-segment tail, and 9-part Signed Distance Field (SDF) metaball blending, extracted via Marching Squares into a crisp Retina die-cut white sticker silhouette.
- **17 Expressive Animations**: `Idle`, `Walk`, `Run`, `Sit`, `Loading`, `Lie down`, `Sleep`, `Wake up`, `Left paw`, `Right paw`, `Both paws`, `Drag`, `Spin and fall`, `Purr and turn`, `Stretch`, `Meow`, and `Roll`.
- **Rich Real-Time Desktop Physics**: Smooth 360° cursor pursuit with Walk/Run hysteresis and turn banking, far-click dash lunges, planted laser head-tracking + pounce, 3-stage scroll rolling inertia, system volume `MEOW!`, canonical upper-right perch settling, and idle nap progression with asymmetric desk-bump deadzones.
- **5 Coat Palettes & Pitch-Scaled Audio**: Switch between `Black`, `Orange`, `Tuxedo`, `Snow`, and `Tabby`, each paired with coat-tuned playback pitch across 14 bundled cat MP3 recordings on `AVAudioEngine`.
- **Native Menu Bar & Mechanism Inspector**: Lives quietly in the macOS Menu Bar (`⌘⌥P` to pause/resume anytime) and includes a full 3-tab **Mechanism & Sprites** window with an interactive yarn-ball Playground, 17-clip Sprite Sheet browser, and 360° orbitable bone inspector.

---

## Live Desktop Reactions

| Input / System Event | Cat Behavior | Visual FX & Audio |
| :--- | :--- | :--- |
| **Move Cursor** | Elastic chase transitioning smoothly between `Walk` and `Run` with turn banking; circles to canonical `-45°` perch when still | Dynamic ground shadow & smooth 360° yaw |
| **Left / Right / Middle Click** | Instant `Left paw`, `Right paw`, or `Both paws` swat (dashes to target first if clicked far away) | Radial paw-strike impact lines · `pat` / `pats` |
| **Click & Drag** | Clutches pointer into continuous velocity-scaled `Drag` motion | State-edge `rub` & `drop` cues |
| **Scroll Wheel / Trackpad** | Curls into a 3-stage physics-driven 3D rolling furball with angular inertia & upright uncurl bounce | Seamless `roll` audio loop |
| **Gentle Rub / Wide Tease / Hard Shake** | Tight rub triggers `Purr and turn`; wide oscillation locks planted head-tracking then pounces on stop; vigorous shake triggers `Spin and fall` | Rising golden hearts + purr arcs / orbiting 3D dizzy stars · `purr` / `fall` |
| **macOS System Volume Change** | Monitored in real time via `CoreAudio` (volume keys, Control Center, or mute) -> turns and `Meow`s | Hand-drawn `MEOW!` comic speech bubble · non-repeating `meow1–4` / `mew1–2` |
| **Idle Time** | Progresses naturally through `Sit` -> drowsy half-lidded sit -> `Lie down` -> `Sleep`, ignoring tiny desk bumps (`< 8.5 pt`) and waking with a play-bow `Wake up` stretch | Floating `Zzz` · fade-in `sleep` loop & wake trill |

---

## Five Coat Palettes

- **Coats**: `Black` (amber ring eyes), `Orange` (warm tabby stripes), `Tuxedo` (midnight coat), `Snow` (ice blue eyes), and `Tabby` (silver stripes).
- **Scale & Positioning**: Continuous size slider from `60%` to `160%`, `On cursor` paw-hotspot pinning or `Companion` offset mode, and an independent zero-lag target pointer dot (`Off`, `Dot`, or glowing red `Laser`).
- **Coat-Tuned Voice Pitch**: `AVAudioEngine` scales varispeed playback rate per coat (`Black 1.06x`, `Orange 0.88x`, `Tuxedo 1.04x`, `Snow 1.08x`, `Tabby 0.96x`) with natural pitch jitter and smooth exponential loop crossfades.

---

## Under the Hood: 3D Articulated Rig & SDF Renderer

Unlike conventional cursor replacements that swap flat bitmap sheets, `CatCursorCore` synthesizes every frame procedurally on CPU via `CoreGraphics`:

1. **Analytic 3D Skeleton & 2-Bone IK (`CatSkeleton.swift`)**: Solves pelvis, spine, chest, neck, head, articulated ears, 4 two-bone IK limbs, and a 12-segment spring-like tail projected through a 22° elevated orthographic 3/4 camera.
2. **9-Part SDF Silhouette & Marching Squares (`CatRenderer.swift`)**: Projects body, limbs, tail, skull, and ears as oriented 3D ellipsoids, smooth-blends them across a 9-part Signed Distance Field with sharp ear-tip preservation and crouch belly fill, then traces clean vector contours for the unified die-cut white sticker outline and rim highlights.
3. **Depth-Aware Comic FX**: Renders back-layer purr arcs, front/back depth-split orbiting 3D dizzy stars, hand-lettered boiling-line `MEOW!` bubbles, rising hearts, floating `Zzz`, and radial paw impact lines.

---

## Menu Bar & Mechanism Inspector

- **Menu Bar Popover**: Toggle active/pause (`⌘⌥P`), pick coats, resize (`60%–160%`), choose `On cursor` / `Companion` and `Off` / `Dot` / `Laser`, adjust audio volume and individual reaction chips, or trigger personality actions (`Meow`, `Purr`, `Spin`, `Stretch`, `Roll`, `Sleep`) on demand.
- **Mechanism & Sprites Inspector** (3-tab native window):
  - **Mechanism**: Interactive 360° drag-to-orbit turntable, 8-direction compass pad, 17-clip selector, frame-by-frame scrubber, `0.25x` / `0.5x` / `1x` playback speeds, and 5-color `Show bones` skeleton overlay.
  - **Sprite sheet**: Overview grid of all 17 clips with frame-by-frame drill-down; tap any frame to jump straight to it in Mechanism.
  - **Playground**: Cursor-hidden sandbox with a draggable physics yarn ball and interactive vertical volume bar to test reactions safely.

---

## Download & Build

### Installing the macOS app

Check [this repository’s releases](https://github.com/hewinloose/cat-cursor/releases) for available downloads. If there is no macOS package for your version, follow the source build instructions below.

1. Download the `.dmg` or `.zip` file for macOS.
2. Open the disk image or extract the archive, then drag **`CatCursor.app`** into **`Applications`**.
3. Because the app is ad-hoc signed (not notarized with a paid Apple Developer ID), if macOS Gatekeeper blocks the first launch, clear the quarantine attribute once:

```bash
xattr -dr com.apple.quarantine /Applications/CatCursor.app
open /Applications/CatCursor.app
```

### Build from Source

Requires **macOS 14.0 (Sonoma)** or later and **Swift 6.0+** / Xcode Command Line Tools.

```bash
# Clone the repository
git clone https://github.com/hewinloose/cat-cursor.git
cd cat-cursor

# Run unit tests (16 tests covering all 17 clips, state machine, IK, and offscreen rendering)
swift test --package-path macOS

# Build release binary, generate AppIcon.icns, bundle audio assets, and ad-hoc sign build/CatCursor.app
./macOS/scripts/build-app.sh

# Or build a Universal Binary (arm64 + x86_64)
./macOS/scripts/build-app.sh --universal

# Launch the Menu Bar app
open build/CatCursor.app
```

### Utility & Verification CLI Flags

```bash
# Verify all 14 bundled MP3 cat sound assets decode cleanly
build/CatCursor.app/Contents/MacOS/CatCursor --verify-audio

# Export a 1024x1024 die-cut vector app icon PNG
build/CatCursor.app/Contents/MacOS/CatCursor --export-icon icon.png 1024

# Render a 4x5 visual QA contact sheet across coats, FX, and Show bones
build/CatCursor.app/Contents/MacOS/CatCursor --render-qa-sheet qa-sheet.png
```

---

## Permissions & Shortcuts

- **Global Pause / Resume Shortcut**: `⌘⌥P` (works globally and locally while running).
- **Zero-Permission Features**: Cursor tracking, shake/tease tricks, idle sleep, and macOS system volume meows work out of the box with no special permissions.
- **Global Click & Scroll Reactions**: To observe mouse clicks, drags, and scrolls inside third-party apps, macOS requires **Accessibility** permission (`System Settings -> Privacy & Security -> Accessibility`). The Menu Bar popover displays a direct shortcut button whenever Accessibility is not yet granted.

---

## Project Structure

```text
cat-cursor/
├── macOS/
│   ├── Package.swift             # Swift package entry point
│   ├── Sources/
│   │   ├── CatCursor/            # Menu bar, input, audio and windows
│   │   └── CatCursorCore/        # Rig, animation, state machine and rendering
│   ├── Tests/                    # Swift unit tests
│   └── scripts/build-app.sh      # Build, bundle and sign the app
├── Windows/
│   ├── Core/                     # Skeleton, procedural animation and behavior
│   ├── Graphics/                 # SDF, contours, decals and Direct2D drawing
│   ├── App/                      # Win32 overlay, tray, settings and audio
│   ├── Tests/                    # Geometry and interaction regression checks
│   ├── build.ps1                 # Build the standalone EXE
│   └── README.md                 # Windows usage and build guide
├── Shared/
│   ├── Sounds/                   # MP3 recordings used by both apps
│   ├── Package.swift             # Local SwiftPM resource package
│   └── CatSounds.swift           # SwiftPM sound lookup
└── docs/media/                   # Project renders and demos
```

---

## Acknowledgements and license

Thank you to [wxwxOk](https://github.com/wxwxOk/) for open-sourcing [Cat Cursor](https://github.com/wxwxOk/cat-cursor). This project builds on that macOS app and adds an independent Windows implementation.

- Official Cat Cursor website: [https://www.catcursor.space/](https://www.catcursor.space/)
- Original inspiration: [Cat cursor](https://cat-cursor-xi.vercel.app/) on the web

Released under the [MIT License](LICENSE).

## Friends

### Community · 社区

This open-source project links to and endorses the [LINUX DO community](https://linux.do/).

本开源项目已链接并认可 [LINUX DO 社区](https://linux.do/)。
