BETTER SPEEDOMETER 1.0
======================

An animated speedometer for GTA VI, as a Kerosene add-on. Four looks (Apex, Night
Sprint, Reference, Telemetry), each analog or digital, with your car's real gear and
engine speed.

INSTALL
-------
1. Close the game.
2. Copy BetterSpeedometer.asi into your runner's mods folder, next to Kerosene.asi.
3. Start the game. Open Kerosene (F4) > Better Speedometer.

Play in windowed or borderless mode: the speedometer is drawn in its own window over
the game, so exclusive fullscreen hides it.

Kerosene has a basic speedometer of its own (Vehicle Options > Speedometer). Turn that
one off so you don't see two.

To remove it, delete BetterSpeedometer.asi. Your settings are kept with Kerosene's.

SETTINGS
--------
Speedometer
  Enabled        Shown whenever you're in a vehicle.
  Style          Analog (dial and needle) or Digital (big numbers and an RPM bar).
  Theme          Apex, Night Sprint, Reference or Telemetry.
  Units          MPH, KM/H or M/S. Starts on your Windows region's choice.
  Dial Shows     RPM when available, or always speed.
  Accent         Colour of the red zone, gear ring and shift arc.
  Opacity        How solid it is over the game.
Placement
  Position       Bottom right, bottom centre, bottom left, top right, top left or custom.
  X / Y / Size   Fine placement and scale. Previews while you adjust.
  Preview        Shows a pretend launch through the gears, also on foot.
Details
  Ignition Sweep    The needle sweeps to the top and back when you get in.
  Assist Labels     The small ABS / TCS / STM labels (decoration only).
  Read Engine Speed A small hook on the game's gearbox update (see below).
  Reading           What it's getting from your vehicle right now.

GEAR AND RPM
------------
Game build 1.0.2.1 only. Every other build shows speed, with the dial following it.

A new car starts on speed only. Drive off: within about a second of your speed
changing, the speedometer works out which of the gearboxes the game is updating is
yours, and the gear and RPM appear. Cars you've already driven this session show them
straight away. Electric cars, boats and aircraft have no gearbox and stay on speed.

How: a small hook on the game's gearbox update notes each gearbox's engine speed. Yours
is the one whose engine speed, divided by its gear ratio, keeps step with your speed.
The gearbox layout comes from jackonick's Manual-6 notes (GPL-3.0). Another mod that
hooks the same function (Manual-6, for one) may not get along with this; turn off Read
Engine Speed if you use one.

It hides in the pause menu, while loading, in character switches, on foot, and in
Kerosene's clean mode.

PROBLEMS
--------
Look for lines starting with "better speedometer:" in ViceHook.log next to the ASI.
The Reading line in the menu says whether it found your gearbox.

CREDITS
-------
Gearbox research: jackonick (Manual-6). Hooking: MinHook by Tsuda Kageyu (BSD 2-clause,
LICENSE-MinHook.txt). Runs on Kerosene and ViceHook.
