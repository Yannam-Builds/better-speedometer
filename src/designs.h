// The speedometer designs in the menu: picking one for each kind of vehicle, and changing its parts.
#pragma once
#include <string>
#include "kerosene_addon.h"

namespace designs {

enum Kind { Car, Bike, Truck, Bicycle, Boat, Plane, Heli, KindCount };

struct Before { float x = 97, y = 95, size = 100, dial = 100, speed = 100, gear = 100, lamps = 100; };   // 1.0's own settings, in percent

struct Host {
    void (*preview)(int kind);                    // show it for a few seconds if nothing is on screen
    int (*kindNow)();                             // the kind of vehicle the player sits in, -1 on foot
    bool (*keepForVehicle)(const std::string& id);// true: remembered for this one vehicle instead of its kind
    void (*say)(const std::string& line);
};

void load(const std::wstring& folder, const Host& host, const Before& before = {});   // the built-in designs, the player's files, and saved changes
void addMenus(const KeroseneApiV1* api, KeroMenu page);
std::string choice(int kind);                               // the design picked for this kind of vehicle
void show(const std::string& id);                           // the one on screen now
void tick();                                                // saves changes a moment after the last one
void close();

}  // namespace designs
