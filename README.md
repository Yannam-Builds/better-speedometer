<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/banner-telemetry-dark.svg">
    <img src=".github/assets/banner-telemetry-light.svg" width="760" alt="Better Speedometer">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/better-speedometer/releases/tag/v0.1.0"><img src="https://img.shields.io/badge/download-v0.1.0-f2f4f6?style=for-the-badge" alt="Download Better Speedometer"></a>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-3C8D72" alt="GPL-3.0 license"></a>
  <a href="#install"><img src="https://img.shields.io/badge/Windows-x64-4d8edb" alt="Windows x64"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Kerosene-add--on-6c647a" alt="Kerosene add-on"></a>
  <a href="#install"><img src="https://img.shields.io/badge/one%20file-BetterSpeedometer.asi-ff2d7a" alt="One file"></a>
</p>

<p align="center">
  <a href="#install">Install</a> Â·
  <a href="#themes">Themes</a> Â·
  <a href="#settings">Settings</a> Â·
  <a href="#gear-and-rpm">Gear and RPM</a> Â·
  <a href="#build">Build</a> Â·
  <a href="#credits">Credits</a>
</p>

Better Speedometer replaces Kerosene's plain speed box with a speedometer that moves like a racing game's. Four looks, analog or digital, with your car's real gear and engine speed. The needle sweeps when you get in, settles instead of snapping, and shivers on the rev limiter. The gear pops in on every shift. The red zone glows at the redline. It's one file, `BetterSpeedometer.asi`, and it lives in Kerosene's menu like any other add-on.

<p align="center">
  <img src="docs/preview-analog.gif" width="100%" alt="All four themes, analog, through a launch: ignition sweep, shifts, redline">
</p>
<p align="center">
  <img src="docs/preview-digital.gif" width="100%" alt="All four themes, digital, through the same launch">
</p>

<sub>Apex, Night Sprint, Reference and Telemetry, left to right, through the same launch: get in, rev, first to second, redline, brake. Rendered by the add-on's own drawing code.</sub>

## Install

1. Close the game.
2. Download `BetterSpeedometer.asi` from the [latest release](https://github.com/Yannam-Builds/better-speedometer/releases/tag/v0.1.0) and drop it into your runner's `mods` folder, next to `Kerosene.asi`.
3. Start the game and open **Kerosene > Better Speedometer**. It's on by default.

Play in **windowed or borderless** mode: the speedometer is drawn in its own small window over the game, so exclusive fullscreen hides it.

Kerosene has a basic speedometer of its own (**Vehicle > Speedometer**) and, from 0.14, a tachometer under **Drivetrain & Sound**. Turn those off so you don't see two.

To remove it, delete `BetterSpeedometer.asi`.

## Themes

| | |
|---|---|
| **Apex**<br>Hairline ticks, a faint double ring, light semi-condensed digits. | <img src="docs/sheet-apex.png" width="420" alt="Apex"> |
| **Night Sprint**<br>Heavy dashes for the thousands and two loose rings drifting round the gear. | <img src="docs/sheet-night-sprint.png" width="420" alt="Night Sprint"> |
| **Reference**<br>One clean ring under the ticks. Nothing else. | <img src="docs/sheet-reference.png" width="420" alt="Reference"> |
| **Telemetry**<br>A silver ring that lights up to the needle, condensed digits, an RPM bar in groups. | <img src="docs/sheet-telemetry.png" width="420" alt="Telemetry"> |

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
| **Theme** | Apex, Night Sprint, Reference or Telemetry. |
| **Units** | MPH, KM/H or M/S. Starts on your Windows region's choice. |
| **Dial Shows** | RPM when available, or always speed. |
| **Accent** | Pink, red, orange, gold, lime, cyan, blue, purple or white, for the red zone, gear ring and shift arc. |
| **Opacity** | 20 to 100%. |
| **Position** | Bottom right, bottom centre, bottom left, top right, top left, or custom. |
| **X, Y, Size** | Fine placement and scale. Previews while you adjust. |
| **Preview** | A pretend launch through the gears, also on foot. |
| **Ignition Sweep** | The needle sweep when you get in. |
| **Assist Labels** | The small ABS / TCS / STM labels. |
| **Reading** | What it's getting from your vehicle right now. |

It hides on foot, in the pause menu and loading screens, during character switches, and in Kerosene's clean mode.

## Gear and RPM

On GTA VI build **1.0.2.1**, gear, engine speed, idle and redline come straight from your vehicle's own engine and gearbox data, the moment you get in. The red zone starts at the last tenth before your car's own redline, so every car's dial is its own.

Nothing in the game is patched or hooked: the add-on only reads. It runs alongside Kerosene's Drivetrain & Sound, Manual-6 or any other gearbox mod. Electric cars, CVTs and single-speed vehicles show RPM without a gear; vehicles with no engine data show speed. On any other game build the dial follows your speed.

## Requirements

- Windows 10 or 11, x64.
- GTA VI Xbox build 1.0.2.1 on a runner with ViceHook and [Kerosene](https://github.com/ACDevkit/Kerosene) (add-on ABI 1.1; tested with 0.13.0-alpha).
- Windowed or borderless mode.

Tested on VODKA with VISE 0.7.0 and Kerosene 0.13.0-alpha.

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
