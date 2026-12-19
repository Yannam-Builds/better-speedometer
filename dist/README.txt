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
  Reading           What it's getting from your vehicle right now.

GEAR AND RPM
------------
Game build 1.0.2.1 only. Every other build shows speed, with the dial following it.

Gear, engine speed, idle and redline are read straight from your vehicle's own engine
and gearbox data the moment you get in. Nothing in the game is patched or hooked, so it
works alongside Kerosene's Drivetrain & Sound and other gearbox mods. Electric cars,
CVTs and anything without gears show RPM or speed without a gear.

It hides in the pause menu, while loading, in character switches, on foot, and in
Kerosene's clean mode.

PROBLEMS
--------
Look for lines starting with "better speedometer:" in ViceHook.log next to the ASI.
The Reading line in the menu says whether it found your gearbox.

CREDITS
-------
Where the game keeps a vehicle's engine and gearbox: Kerosene 0.14's Drivetrain & Sound
(MIT; Daniel210191, with VIper's research) and jackonick's Manual-6 notes. Runs on
Kerosene and ViceHook.
