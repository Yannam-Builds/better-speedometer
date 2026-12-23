<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/banner-telemetry-dark.svg">
    <img src=".github/assets/banner-telemetry-light.svg" width="760" alt="Better Speedometer">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/better-speedometer/releases/tag/v1.0.0"><img src="https://img.shields.io/badge/download-v1.0.0-f2f4f6?style=for-the-badge" alt="Download Better Speedometer"></a>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/better-speedometer/releases"><img src="https://img.shields.io/github/downloads/Yannam-Builds/better-speedometer/total?color=ff2d7a&label=downloads" alt="Total downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-3C8D72" alt="GPL-3.0 license"></a>
  <a href="#install"><img src="https://img.shields.io/badge/Windows-x64-4d8edb" alt="Windows x64"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Kerosene-add--on-6c647a" alt="Kerosene add-on"></a>
  <a href="#install"><img src="https://img.shields.io/badge/one%20file-BetterSpeedometer.asi-ff2d7a" alt="One file"></a>
</p>

<p align="center">
  <a href="#install">Install</a> ·
  <a href="#themes">Themes</a> ·
  <a href="#settings">Settings</a> ·
  <a href="#gear-and-rpm">Gear and RPM</a> ·
  <a href="#build">Build</a> ·
  <a href="#credits">Credits</a>
</p>

Better Speedometer replaces Kerosene's plain speed box with a GPU-accelerated racing HUD drawn in Direct2D + DirectComposition. Five looks (**Gran Turismo**, **Cyber**, **Street**, **Minimal**, **Midnight**), Analog or Digital, with your car's real gear, engine speed, driven wheel speed, fuel/EV power, N₂O/ERS boost, progressive crash-shattered gear glass, G-force inertia sway, native turn signals, 0–100 / 0–60 launch timer, aircraft ALT/VS telemetry, and Kerosene vehicle-index integration. One file, `BetterSpeedometer.asi`, living in Kerosene's menu.

<p align="center">
  <img src="docs/preview-analog.gif" width="100%" alt="All five themes, analog, through a launch: ignition sweep, shifts, redline">
</p>
<p align="center">
  <img src="docs/preview-digital.gif" width="100%" alt="All five themes, digital, through the same launch">
</p>

<sub>Gran Turismo, Cyber, Street, Minimal and Midnight, left to right, through the same launch: get in, rev, first to second, redline, brake. Rendered by the add-on's own drawing code.</sub>

<p align="center">
  <img src="docs/sheet-features.png" width="100%" alt="Feature showcase: Midnight dial, crashed gear & warning lamps, EV mode + 0-100 launch timer, and Aviation Glass-Cockpit PFD">
</p>

## Install

1. Close the game.
2. Download `BetterSpeedometer.asi` from the [latest release](https://github.com/Yannam-Builds/better-speedometer/releases/tag/v1.0.0) and drop it into your runner's `mods` folder, next to `Kerosene.asi`.
3. Start the game and open **Kerosene > Better Speedometer**. It's on by default.

Play in **windowed or borderless** mode: the speedometer is drawn in its own small window over the game, so exclusive fullscreen hides it.

Kerosene has a basic speedometer of its own (**Vehicle > Speedometer**) and, from 0.14, a tachometer under **Drivetrain & Sound**. Turn those off so you don't see two.

To remove it, delete `BetterSpeedometer.asi`.

## Themes

| | |
|---|---|
| **Gran Turismo**<br>Motorsport broadcast precision: translucent sweep ribbon behind the needle, 7-LED shift strip, color-graded power-band bar. | <img src="docs/sheet-gran-turismo.png" width="420" alt="Gran Turismo"> |
| **Cyber**<br>Futuristic diegetic HUD: chamfered corner brackets, segmented cyan-to-accent arc, hexagonal gear housing, chevron RPM bar. | <img src="docs/sheet-cyber.png" width="420" alt="Cyber"> |
| **Street**<br>Underground street racer: progressive wedge ticks, heavy italic speed digits with glowing underline, escalating-height RPM ramp. | <img src="docs/sheet-street.png" width="420" alt="Street"> |
| **Minimal**<br>Hypercar track HUD: open floating arc, major-only ticks, hollow gear ring, continuous thin luminous RPM bar. | <img src="docs/sheet-minimal.png" width="420" alt="Minimal"> |
| **Midnight**<br>NFS Underground backlit glow: pure floating ice-blue & crimson dial, neon red needle, backlit glowing speed digits, and glowing N₂O/ERS bar. | <img src="docs/sheet-midnight.png" width="420" alt="Midnight"> |

Every theme comes in **Analog** (dial, needle, the speed beside it) and **Digital** (big rolling numbers and a 30-segment RPM bar).

### What moves

| Moment | What you see |
|---|---|
| Getting in | The needle sweeps to the top and back; the marks light up behind it |
| Accelerating | The needle lands with a small settle; ticks under it brighten; the tens and hundreds roll like an odometer |
| Shifting | The new gear pops in and bounces; the old one shrinks into the corner; an accent arc whips round the badge (one way up, the other down) |
| Redline | The badge turns from teal to deep red; the red zone and the end of the RPM bar glow |
| Rev limiter | The needle shivers and the red zone throbs |
| Lifting off | RPM segments fall with a short trail; the highest one holds a moment |
| No gear data | The gear circle fades out and the needle turns on a small hub |
| Getting out, pause menu | It fades and shrinks away |

## Settings

Everything is in **Kerosene > Better Speedometer** and saved by Kerosene.

| Setting | What it does |
|---|---|
| **Enabled** | Shown whenever you're in a vehicle. |
| **Style** | Analog or Digital. |
| **Theme** | Gran Turismo, Cyber, Street, Minimal, or Midnight. |
| **Units** | MPH, KM/H, M/S, or KT (Knots). Starts on your Windows region's choice. |
| **Dial Shows** | RPM when available, or always speed. |
| **Speed Source** | Ground Speed (GPS) or Wheel Speed (driven wheel speed with wheelspin on launches/burnouts). |
| **Accent** | Pink, red, orange, gold, lime, cyan, blue, purple or white, for the red zone, gear ring and shift arc. |
| **Opacity** | 20 to 100%. |
| **Position / X / Y / Size** | Presets or custom placement, master scale, plus individual **Element Sizes** (Dial/Bar, Speed, Gear, Icons, Gauges). |
| **Preview** | A pretend launch through the gears, also on foot. |
| **Ignition Sweep / Shift Lights / Perfect Shift Flash** | Needle sweep on entry, sequential shift-light LEDs, and emerald gear-ring flash on optimal 87–97% upshifts. |
| **G-Force Strength / Adaptive Contrast** | Physical HUD sway under accel/braking/cornering (0–250%) and time-of-day vignette contrast. |
| **Turn Signals / Assist Labels** | Native turn-signal arrows synced to the car's blinkers, plus circular `(P)`, `(ABS)`, Skid/TCS, Off-Road, and Check Engine lamps. |
| **Fuel / EV & N₂O / ERS Gauges** | Real VC petrol gauge (emerald `EV PWR` for electric cars, blinking amber `< 15%`), plus glowing `N₂O` / `ERS` boost bar (`L-Shift` / `LB`). |
| **Vehicle Name Banner / Auto Knots / Auto Theme / Per-Vehicle Look** | Reads Kerosene's `vehicles.txt` for vehicle titles, air/sea Knots, optional class-based themes, and per-car saved looks. |
| **Launch Timer / Flight Telemetry** | Auto-armed 0–100 km/h (0–60 mph) sprint timer and aircraft `ALT / VS` micro-readout. |
| **Reading** | What it's getting from your vehicle right now. |

It hides on foot, in the pause menu and loading screens, during character switches, and in Kerosene's clean mode.

## Gear and RPM

On VC build **1.0.2.1**, gear, engine speed, idle and redline come straight from your vehicle's own engine and gearbox data, the moment you get in. The red zone starts at the last tenth before your car's own redline, so every car's dial is its own.

Nothing in the game is patched or hooked: the add-on only reads. It runs alongside Kerosene's Drivetrain & Sound, Manual-6 or any other gearbox mod. Electric cars, CVTs and single-speed vehicles show RPM without a gear; vehicles with no engine data show speed. On any other game build the dial follows your speed.

## Requirements

- Windows 10 or 11, x64.
- VC Xbox build 1.0.2.1 on a runner with ViceHook and [Kerosene](https://github.com/ACDevkit/Kerosene) (add-on ABI 1.1; tested with 0.13.0-alpha).
- Windowed or borderless mode.

Tested on VODKA with VISE 0.7.0 / 0.9.1 and Kerosene 0.13.0-alpha / 0.14.0-alpha.

## Problems

Lines starting with `better speedometer:` in `ViceHook.log` (next to the ASI) say what it found: the dial's start, and one line per vehicle with its gears, idle and redline. The **Reading** line in the menu shows the same live. Attach the log to an [issue](https://github.com/Yannam-Builds/better-speedometer/issues).

## Build

Run `src\build.bat` with the Visual Studio C++ tools. It expects Kerosene's `include` folder and the ViceHook SDK two folders up (`..\..\Kerosene\include`, `..\..\Kerosene\sdk\vicehook`); set `KEROSENE_INCLUDE` and `VICEHOOK_SDK` to point elsewhere.

`tools/speedfx_demo.cpp` runs the dial in a fake game window with a simulated car (T: theme, S: style, H: hide), writes the theme sheets (`--sheet`), and records the previews (`--record`).

## Credits

- **Pranav Yannam** ([@Yannam-Builds](https://github.com/Yannam-Builds)) and **Claude** (Anthropic), who wrote it together.
- [Kerosene](https://github.com/ACDevkit/Kerosene) 0.14's Drivetrain & Sound (MIT) by **Daniel210191**, with **VIper**'s research, for where the game keeps a vehicle's engine and gearbox.
- **jackonick**'s [Manual-6](https://github.com/jackonick/Manual-6) notes for the gearbox layout.
- Kerosene and ViceHook for the add-on menu and runtime.
- The banner is set in [Barlow Condensed](https://github.com/jpt/barlow) (SIL Open Font License).

Not affiliated with Rockstar Games or Take-Two. The release contains no game files.

## License

[GPL-3.0-or-later](LICENSE).
