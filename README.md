<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset=".github/assets/banner-telemetry-dark.svg">
    <img src=".github/assets/banner-telemetry-light.svg" width="760" alt="Better Speedometer">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/Yannam-Builds/better-speedometer/releases/tag/v1.1.0"><img src="https://img.shields.io/badge/download-v1.1.0-f2f4f6?style=for-the-badge" alt="Download Better Speedometer"></a>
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
  <a href="#designs">Designs</a> ·
  <a href="#settings">Settings</a> ·
  <a href="#gear-and-rpm">Gear and RPM</a> ·
  <a href="#build">Build</a> ·
  <a href="#credits">Credits</a>
</p>

Better Speedometer replaces Kerosene's plain speed box with a speedometer drawn on your graphics card, fed by your vehicle's own gear, engine speed, fuel or battery, and boost. Version 1.1 has **20 designs**: ten new ones for cars, motorcycles, trucks, bicycles, boats, planes and helicopters, and the ten looks from 1.0. Every part of every design can be moved, resized, restyled or hidden from the menu. One file, `BetterSpeedometer.asi`.

| | |
|---|---|
| <img src="docs/designs/riptide.png" width="100%" alt="Riptide: blades of light climbing a wave, the speed under its crest"><br>**Riptide**, cars | <img src="docs/designs/katana.png" width="100%" alt="Katana: a tall thin blade that fills with the revs beside the speed"><br>**Katana**, cars |
| <img src="docs/designs/clearview.png" width="100%" alt="Clearview: floating numbers over one thin rev curve"><br>**Clearview**, cars | <img src="docs/designs/knee-down.png" width="100%" alt="Knee Down: a rider who leans as you do, with the angle"><br>**Knee Down**, motorcycles |
| <img src="docs/designs/longhaul.png" width="100%" alt="Longhaul: a wide rev bar with a green band, big speed and gear, slope and range"><br>**Longhaul**, trucks | <img src="docs/designs/freewheel.png" width="100%" alt="Freewheel: a spoked wheel that rolls with you, trip, average and slope"><br>**Freewheel**, bicycles |
| <img src="docs/designs/tidewater.png" width="100%" alt="Tidewater: a porthole of water inside a turning compass"><br>**Tidewater**, boats | <img src="docs/designs/swashplate.png" width="100%" alt="Swashplate: the main rotor from above, speed left, height right"><br>**Swashplate**, helicopters |
| <img src="docs/designs/skyline.png" width="100%" alt="Skyline: sky and ground in a hard bank, speed left, height right, compass below"><br>**Skyline**, planes | <img src="docs/designs/spar.png" width="100%" alt="Spar: a swept wing that lights up over a small horizon"><br>**Spar**, planes |

<sub>Drawn by the add-on's own code, with made-up values.</sub>

## Install

1. Close the game.
2. Download `BetterSpeedometer.asi` from the [latest release](https://github.com/Yannam-Builds/better-speedometer/releases/tag/v1.1.0) and drop it into your runner's `mods` folder, next to `Kerosene.asi`.
3. Start the game and open **Kerosene > Better Speedometer**. It's on by default.

Play in **windowed or borderless** mode: the speedometer is drawn in its own small window over the game, so exclusive fullscreen hides it.

Kerosene has a basic speedometer of its own (**Vehicle > Speedometer**) and, from 0.14, a tachometer under **Drivetrain & Sound**. Turn those off so you don't see two.

**Updating from 1.0:** put the new file over the old one. Size, position and your other settings stay. Cars start on Riptide; your old look is under **Old**.

To remove it, delete `BetterSpeedometer.asi`.

## Designs

**Kerosene > Better Speedometer** has:

- **1.1**: the ten new designs above.
- **Old**: Gran Turismo, Cyber, Street, Minimal and Midnight from 1.0, each analog and digital, with new fuel and boost bars.
- **Design for Each Vehicle**: what cars, motorcycles, trucks, bicycles, boats, planes and helicopters use. Any design works on any of them. The game itself says what flies and what floats, so police and military helicopters, planes and boats count too.
- **Parts**: a page for every part of the design on screen. Move it in steps or tenths, stretch it, turn it, slant it, recolor it or hide it. The gear has eleven styles, the bars three shapes, and any part can have a shadow, a dark plate or a ring behind it.

<p align="center">
  <img src="docs/preview-analog.gif" width="100%" alt="The five analog looks from 1.0 through a launch: ignition sweep, shifts, redline">
</p>
<p align="center">
  <img src="docs/preview-digital.gif" width="100%" alt="The five digital looks from 1.0 through the same launch">
</p>

<sub>The looks from 1.0, recorded in 1.0: Gran Turismo, Cyber, Street, Minimal and Midnight.</sub>

Changes are kept per design as `edited-*.json` in `mods\Kerosene\addons\local.pranav.better-speedometer\designs`. Other design files in that folder show up under **My Designs** the next time the game starts.

## Settings

Everything is in **Kerosene > Better Speedometer** and saved.

| Setting | What it does |
|---|---|
| **Position / Move / Size** | Where the design sits and how big it is, kept for each design. 100% is the size it comes with. |
| **Units / Auto Knots** | MPH, KM/H, M/S or knots; knots by themselves in boats and aircraft. |
| **Dial Shows / Speed Source** | Engine speed or road speed on the gauge; speed over the ground or of the driven wheels. |
| **Highlight Color / Opacity** | Your own accent color, and how solid everything is. |
| **Stronger Shadows by Day** | Deeper shadows in daylight. |
| **Move for Calls** | Gets out of the way of the phone, and moves up over a call's card. |
| **Fade When Parked** | Half faded after standing still for a few seconds. |
| **Hide in First Person / Hide Key** | Off by default. |
| **Ignition Sweep / Shift Lights / Perfect Shift Flash / Crash Flash / Top Speed Flicker / G-Force Strength** | What moves, and how much. |
| **Waypoint** | An arrow and distance to your waypoint, on designs that have one (Clearview). |
| **Turn Signals / Assist Labels** | Follow the vehicle's own lights: signals, high beams, handbrake, sliding, engine and more. |
| **Fuel / EV Gauge, N2O / ERS Gauge** | Fuel or battery, nitrous or KERS charge. |
| **N2O Boost** | Left Shift or LB fires a boost in cars without their own. |
| **Vehicle Name Banner / Launch Timer** | The name when you get in, and your 0-100 km/h or 0-60 mph time; both slide in from the left. |
| **Per-Vehicle Look** | Remembers the design you pick for that one vehicle. |
| **Reading** | What it's getting from your vehicle right now. |

It hides on foot, in the pause menu and loading screens, during character switches, and in Kerosene's clean mode.

## Gear and RPM

On VC build **1.0.2.1**, gear, engine speed, idle and redline come straight from your vehicle's own engine and gearbox data, the moment you get in. The red zone starts at the last tenth before your car's own redline, so every car's dial is its own.

Nothing in the game is patched or hooked. The add-on only reads, apart from its own N2O Boost, which pushes the car and can be turned off. It runs alongside Kerosene's Drivetrain & Sound, Manual-6 or any other gearbox mod. Electric cars, CVTs and single-speed vehicles show RPM without a gear; vehicles with no engine data show speed. On any other game build the dial follows your speed.

## Requirements

- Windows 10 or 11, x64.
- VC Xbox build 1.0.2.1 on a runner with ViceHook and [Kerosene](https://github.com/ACDevkit/Kerosene) (add-on ABI 1.1).
- Windowed or borderless mode.

1.1 is tested on VODKA with ViceHook 0.31.0, VISE 0.9.9 and Kerosene 0.14.5-alpha.

## Problems

Lines starting with `better speedometer:` in `ViceHook.log` (next to the ASI) say what it found: the dial's start, and one line per vehicle with its gears, idle and redline. The **Reading** line in the menu shows the same live. Attach the log to an [issue](https://github.com/Yannam-Builds/better-speedometer/issues).

## Build

Run `src\build.bat` with the Visual Studio C++ tools. It expects Kerosene's `include` folder and the ViceHook SDK two folders up (`..\..\Kerosene\include`, `..\..\Kerosene\sdk\vicehook`); set `KEROSENE_INCLUDE` and `VICEHOOK_SDK` to point elsewhere.

`tools\build_demo.bat` builds two test programs: `speedfx_demo.exe` shows the designs in a pretend game window with a simulated car (`--frames <folder>` writes them all as pictures), and `menu_test.exe` works through every menu.

## Credits

- **Pranav Yannam** ([@Yannam-Builds](https://github.com/Yannam-Builds)) and **Claude** (Anthropic), who wrote it together.
- [Kerosene](https://github.com/ACDevkit/Kerosene) 0.14's Drivetrain & Sound (MIT) by **Daniel210191**, with **VIper**'s research, for where the game keeps a vehicle's engine and gearbox.
- **jackonick**'s [Manual-6](https://github.com/jackonick/Manual-6) notes for the gearbox layout.
- Kerosene and ViceHook for the add-on menu and runtime.
- The new designs use [Geist](https://github.com/vercel/geist-font) by Vercel and Basement.studio (SIL Open Font License, see `src/LICENSE-Geist.txt`).
- The banner is set in [Barlow Condensed](https://github.com/jpt/barlow) (SIL Open Font License).

Not affiliated with Rockstar Games or Take-Two. The release contains no game files.

## License

[GPL-3.0-or-later](LICENSE).
