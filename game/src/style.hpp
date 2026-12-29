// The tumbler's own style, put on the drawn body only: a deeper arch, a tighter
// pike, knees apart. The physics, the marks and the timing do not know of it (one
// exception, made in game.cpp: how high the whips go is asked of the engine).
//
// It is worked out from the picture alone (joint angles and the flight of the centre
// of mass), so live passes, replays and old recordings all get it. It fades
// in after the takeoff and is gone before the feet or hands come down; the
// centre of mass stays where it is, and hands that hold the legs keep their hold.
#pragma once
#include "game.hpp"
#include "tumbler.hpp"

namespace style {

// How much of each shape he is in, 0..1 (for tests and the preview).
struct Shape {
    double air = 0, open = 0, pike = 0, tuck = 0, whip = 0;
    double left = 0;     // seconds until his feet are down
    double behind = 0;   // a tuck he holds behind his knees
};
Shape shapeOf(const Sample& s);

Sample apply(const Sample& s, const Style& st);
// How far the toes curl along with a pointed foot (radians; `foot` = FootL or FootR).
double toeCurl(const Sample& s, int foot);

// The woman's arms, drawn only: shorter than the engine's (kWomanArm), hands still on the floor and on the legs, and
// hanging closer to the body. Put on after apply().
Sample womanArms(const Sample& s);

// `s.form` is put on as well: below 1 his feet, knees and arms are looser (upgrade "Style").
// Every tuck, the plain style's too, is drawn with the knees a little apart, and every
// straight salto with a twist without an arch, the shoulders forward and the chin down.
double kneesOut(const Style& st);   // degrees each thigh is out to the side in a tuck
// Height of the whips for the engine ("whipHeight", 1 = as usual).
double whipHeight(const Style& st);

}  // namespace style
