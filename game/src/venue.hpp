// The places he tumbles in. The big arena (hall.cpp) is the World final's; the
// gym he trains in, the town's sports hall and the national arena are in
// venues.cpp. All share the hall frame of env.hpp: track, mat and cameras are
// at the same place in each, |y| < 3.2 and y 3.2 .. 7.5 are kept clear.
#pragma once
#include <vector>
#include "env.hpp"

enum Venue { kGym = 0, kTownHall, kNational, kWorlds, kVenues };

// Light and colours that go with a venue (scene.cpp).
struct VenueLook {
    const char* name;          // in menus and for --venue
    gfx::V3 light[3];          // the three light groups on the floor
    float hallLight;           // the hall's own light on things
    float bodyLight;           // ... and on the athlete
    // the lamps are aimed at the floor: full light up to y0 (across) and z0 (up), down to ...Min at y1 and z1
    float y0, y1, yMin, z0, z1, zMin;
    gfx::V3 haze; float hazePerMetre;
    float exposure;            // of the picture
    gfx::V3 safetyMats, matBlocks, matSides;   // beside the track; round the landing mat; its sides
};
const VenueLook& venueLook(int v);

// The walls of a venue, or the boards round its floor: what the floor mirrors lies on them, and their foot is darker (hall frame).
struct RoomBox { gfx::V3 lo, hi; };
RoomBox roomBox(int v);

// A row of equal windows high up in both long walls; the sun comes in through those at -y.
struct WindowRow {
    int n;                     // 0: no windows
    float first, pitch, wide;  // left edge of the first one from the end of the wall behind the mat, pitch, width
    float z0, z1;
    gfx::V3 toSun;             // direction; steep enough that no sun reaches the track (|y| < 3.2)
    gfx::V3 sun;               // its light
    int panes() const;         // side by side in one window
};
WindowRow windowRow(int v);

// Rows for spectators along one long side. Row r has its floor at z0 + r * rise,
// its front edge at y0 + r * depth away from the track.
struct Bleacher {
    int side;                  // -1 or +1: which side of the track
    float x0, x1, y0, z0;
    int rows;
    float depth, rise, pitch;  // pitch: person to person
    float full;                // share of the places taken
    std::vector<float> aisles; // centres (x), 1.2 m wide
    float rowY(int r) const { return float(side) * (y0 + depth * float(r)); }
    float rowZ(int r) const { return z0 + rise * float(r); }
    std::vector<std::pair<float, float>> sections() const;   // x from, to
    std::vector<float> places() const;                       // x of each place in a row
};
const std::vector<Bleacher>& bleachers(int v);               // not for kWorlds: see hall.hpp

// Judges' chairs in the smaller venues (they face +y).
struct JudgesRow { float x0, step, y; int n; };
JudgesRow judgesRow(int v);    // n = 0: none

// Builds the whole still hall of a venue, in the hall frame.
void buildVenue(int v, std::vector<EnvPiece>& out);
