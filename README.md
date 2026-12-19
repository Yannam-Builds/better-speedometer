# Better Speedometer

A Kerosene add-on for GTA VI: an animated speedometer in four looks (Apex, Night Sprint, Reference, Telemetry),
analog or digital, drawn on the GPU in its own window over the game (windowed or borderless mode).

On game build 1.0.2.1 it shows your vehicle's real gear and engine speed, read from the game's own vehicle
components (the path Kerosene 0.14's Drivetrain & Sound found, MIT). Nothing is hooked. Elsewhere the dial follows speed. The gearbox layout comes from
jackonick's Manual-6 notes (GPL-3.0); the code here is our own. Anywhere else the dial follows your speed.

Build: run src\build.bat, copy src\BetterSpeedometer.asi next to Kerosene.asi in the mods folder.


