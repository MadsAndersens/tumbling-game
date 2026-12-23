#include "scene.hpp"
#include <cgltf.h>
#include <stb_image.h>
#include <cmath>
#include <map>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>

using namespace gfx;

namespace {

enum Material { MatPlain = 0, MatTrack = 1, MatLanding = 2, MatFloor = 3, MatWall = 4, MatEmissive = 5, MatSafety = 6, MatSkirt = 7, MatLED = 8, MatCrowd = 9, MatCurtain = 10 };

// ---------------------------------------------------------------- shaders
const char* kCommon = R"GLSL(
uniform vec3 uEye;
uniform vec3 uKeyDir;   // towards the light
uniform vec3 uKeyCol;
uniform vec3 uFillDir;
uniform vec3 uFillCol;
uniform vec3 uRimDir;
uniform vec3 uRimCol;
uniform vec3 uSkyCol;
uniform float uAmbScale;   // figure: less flat ambient so form and muscle read
uniform vec3 uGroundCol;
uniform sampler2DShadow uShadow;
uniform vec4 uOcc[16];  // occluder spheres (centre, radius) for contact AO on the environment
uniform int uNumOcc;

const float PI = 3.14159265;

float shadowAt(vec4 lp, vec3 N) {
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    if (p.z > 1.0 || p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0) return 1.0;
    float bias = 0.0008 + 0.0015 * (1.0 - clamp(dot(N, uKeyDir), 0.0, 1.0));
    float s = 0.0;
    vec2 texel = 1.0 / vec2(textureSize(uShadow, 0));
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x)
            s += texture(uShadow, vec3(p.xy + vec2(x, y) * texel * 1.2, p.z - bias));
    return s / 25.0;
}

float sphereAO(vec3 P, vec3 N) {
    float ao = 1.0;
    for (int i = 0; i < uNumOcc; ++i) {
        vec3 d = uOcc[i].xyz - P;
        float l = length(d);
        float r = uOcc[i].w;
        float occ = clamp(dot(N, d / l), 0.0, 1.0) * (r * r) / (l * l);
        ao *= 1.0 - clamp(occ * 1.1, 0.0, 0.9);
    }
    return ao;
}

float D_GGX(float NoH, float a) { float a2 = a * a; float d = NoH * NoH * (a2 - 1.0) + 1.0; return a2 / (PI * d * d); }
float V_SmithGGX(float NoV, float NoL, float a) {
    float k = a * 0.5;
    return 0.25 / ((NoV * (1.0 - k) + k) * (NoL * (1.0 - k) + k));
}

// wrap > 0 softens the terminator (skin, cloth); sss tints the wrapped part.
vec3 shade(vec3 P, vec3 N, vec3 albedo, float rough, float f0, float wrap, vec3 sss, float shadow, float ao, float sheen) {
    vec3 V = normalize(uEye - P);
    float NoV = max(dot(N, V), 1e-3);
    float a = max(rough * rough, 0.02);
    vec3 col = vec3(0.0);
    // key light
    {
        vec3 L = uKeyDir;
        float nl = dot(N, L);
        float plain = max(nl, 0.0);
        float wrapped = max((nl + wrap) / (1.0 + wrap), 0.0);
        vec3 diff = albedo * (plain + (wrapped - plain) * sss) / PI * PI;  // energy kept simple
        vec3 H = normalize(L + V);
        float NoL = max(nl, 0.0), NoH = max(dot(N, H), 0.0);
        float F = f0 + (1.0 - f0) * pow(1.0 - max(dot(H, V), 0.0), 5.0);
        float spec = D_GGX(NoH, a) * V_SmithGGX(NoV, NoL, a) * F * NoL;
        float sh = shadow;
        col += uKeyCol * (diff * sh + spec * sh);
        // fabric sheen at grazing angles
        col += uKeyCol * sheen * pow(1.0 - NoV, 4.0) * plain * albedo * 2.0 * sh;
    }
    // fill light (no shadow)
    {
        vec3 L = uFillDir;
        float nl = dot(N, L);
        float wrapped = max((nl + wrap) / (1.0 + wrap), 0.0);
        col += uFillCol * albedo * wrapped;
    }
    // rim light from behind/above (arena back lights), no shadow
    {
        float rl = max(dot(N, uRimDir), 0.0);
        col += uRimCol * albedo * rl * pow(1.0 - NoV, 3.0) * 0.8;
    }
    // hemisphere ambient + glossy environment
    float up = N.z * 0.5 + 0.5;
    vec3 amb = mix(uGroundCol, uSkyCol, up);
    col += albedo * amb * ao * uAmbScale;
    vec3 R = reflect(-V, N);
    vec3 env = mix(uGroundCol, uSkyCol, clamp(R.z * 0.5 + 0.5, 0.0, 1.0));
    float Fr = f0 + (max(1.0 - rough, f0) - f0) * pow(1.0 - NoV, 5.0);
    col += env * Fr * ao * (1.0 - rough * 0.7);
    return col;
}

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) { float s = 0.0, a = 0.5; for (int i = 0; i < 4; ++i) { s += a * vnoise(p); p *= 2.03; a *= 0.5; } return s; }
)GLSL";

const char* kLitVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec3 aCol;
layout(location = 5) in vec2 aUV;
uniform mat4 uVP;
uniform mat4 uLightVP;
uniform int uDeform;        // 0 none, 1 track (wide, stiff), 2 landing mat (soft foam)
uniform vec4 uPress[16];    // contact point x, y, depth (m, > 0 = pressed in), unused
uniform int uNumPress;
uniform vec4 uDish;         // landing mat: foam dish under the feet: centre x, y, depth (engine sMat), feet half-spread
out vec3 vPos; out vec3 vNrm; out vec3 vCol; out vec2 vUV; out vec4 vLight;
out float vDent; out vec2 vDentC;

float depthAt(vec2 p) {
    float core = uDeform == 1 ? 0.10 : 0.07;     // flat under the sole/hand
    float rad  = uDeform == 1 ? 0.65 : 0.38;     // rods spread the load; foam dishes locally
    float d = 0.0;
    for (int i = 0; i < uNumPress; ++i) {
        float r = length(p - uPress[i].xy);
        float f = 1.0 - smoothstep(core, rad, r);
        d = max(d, uPress[i].z * f);
    }
    if (uDeform == 2 && uDish.z > 0.0) {
        // The foam is a single depressed surface (engine state sMat) dished
        // around the feet; the vinyl cover spreads it ~0.5 m beyond them.
        vec2 q = p - uDish.xy;
        float r = length(vec2(q.x, max(abs(q.y) - uDish.w, 0.0)));
        float u = clamp(r / 0.55, 0.0, 1.0);
        d = max(d, uDish.z * (1.0 - u * u) * (1.0 - u * u));
    }
    return d;
}

void main() {
    vec3 p = aPos;
    vec3 n = aNrm;
    if (uDeform > 0 && aNrm.z > 0.5 && abs(aPos.z) < 1e-3) {
        float e = 0.02;
        float d0 = depthAt(p.xy);
        float dx = depthAt(p.xy + vec2(e, 0)) - depthAt(p.xy - vec2(e, 0));
        float dy = depthAt(p.xy + vec2(0, e)) - depthAt(p.xy - vec2(0, e));
        p.z -= d0;
        n = normalize(vec3(dx / (2.0 * e), dy / (2.0 * e), 1.0));
    }
    vPos = p; vNrm = n; vCol = aCol; vUV = aUV;
    vDent = (uDeform == 2) ? p.z - aPos.z : 0.0;
    vDentC = uDish.xy;
    vLight = uLightVP * vec4(p, 1.0);
    gl_Position = uVP * vec4(p, 1.0);
}
)GLSL";

const char* kLitFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol; in vec2 vUV; in vec4 vLight;
in float vDent; in vec2 vDentC;
uniform int uMaterial;
uniform float uRough;
uniform vec3 uFogCol;
out vec4 fragColor;
void main() {
    vec3 N = normalize(vNrm);
    vec3 albedo = vCol;
    float rough = uRough, f0 = 0.04, sheen = 0.0;
    vec3 emit = vec3(0.0);
    vec2 p = vPos.xy;
    if (uMaterial == 1 && N.z > 0.5) {            // rod floor track: needle-felt carpet
        float n = fbm(p * 38.0) * 0.5 + fbm(p * 4.0) * 0.5;
        albedo *= 0.82 + 0.3 * n;
        // Worlds 2025 look: orange-red needle felt, white centre line and two
        // side lines, darker edge band, short cross marks every 5 m on the centre
        float lane = smoothstep(0.03, 0.022, abs(abs(p.y) - 0.75));
        float centre = smoothstep(0.022, 0.016, abs(p.y));
        float cross = smoothstep(0.022, 0.016, abs(fract((vUV.x + 0.5) / 5.0) - 0.5) * 5.0) * step(abs(p.y), 0.2) * step(0.0, vUV.x);
        // panel seams every 1.2 m and a woven texture that streams past as he
        // runs, so the floor visibly moves under the feet (QA v6)
        float seamD = abs(fract(p.x / 1.2 + 0.5) - 0.5) * 1.2;
        albedo *= 1.0 - 0.35 * smoothstep(0.014, 0.004, seamD);
        float weave = 0.5 + 0.5 * sin(p.x * 260.0) * sin(p.y * 260.0);
        albedo *= 0.94 + 0.08 * weave + 0.10 * (fbm(p * vec2(3.0, 9.0)) - 0.5);
        // red side borders
        albedo = mix(albedo, vec3(0.42, 0.05, 0.05), smoothstep(0.90, 0.91, abs(p.y)));
        // printed marks along the sides every 3 m (white blocks, no text)
        vec2 mk = vec2(fract(vUV.x / 3.0) * 3.0, abs(p.y) - 0.86);
        float mark = step(1.2, mk.x) * step(mk.x, 1.8) * step(abs(mk.y), 0.025);
        albedo = mix(albedo, vec3(0.85), mark * 0.8);
        albedo = mix(albedo, vec3(0.86, 0.85, 0.82), max(max(lane, centre), cross));
        // run-up area before the track: its own colour (blue felt), so the
        // player sees where the red track starts and times the round-off there
        if (vUV.x < 0.0) {
            vec3 blue = vec3(0.10, 0.22, 0.52) * (0.82 + 0.3 * n) * (0.94 + 0.08 * weave);
            blue = mix(blue, vec3(0.06, 0.12, 0.30), smoothstep(0.66, 0.67, abs(p.y)));
            albedo = mix(blue, albedo, smoothstep(-0.02, 0.0, vUV.x));
        }
        // start line across the track where the red begins
        albedo = mix(albedo, vec3(0.92, 0.92, 0.90), smoothstep(0.05, 0.04, abs(vUV.x - 0.05)) * step(abs(p.y), 0.9));
        rough = 0.95; sheen = 0.25;
    } else if (uMaterial == 2 && N.z > 0.5) {     // landing mat: vinyl cover, landing zone marked
        float n = fbm(p * 20.0);
        albedo *= 0.93 + 0.12 * n;
        vec2 q = vUV;                              // mat-local coordinates (x along, y across)
        float zone = max(smoothstep(0.03, 0.02, abs(abs(q.x - 3.0) - 2.0)) * step(abs(q.y), 1.02),
                         smoothstep(0.03, 0.02, abs(abs(q.y) - 1.0)) * step(abs(q.x - 3.0), 2.02));
        albedo = mix(albedo, albedo * 0.88, zone);
        float seam = smoothstep(0.01, 0.0, abs(q.x - 3.0)) * 0.35;
        albedo *= 1.0 - seam;
        // Pressed-in cover: shallow creases radiating from the feet, darker
        // and less shiny in the bowl.
        float dent = clamp(-vDent / 0.04, 0.0, 1.0);
        if (dent > 0.0) {
            vec2 rq = p - vDentC;
            float a = atan(rq.y, rq.x);
            float w = sin(a * 8.0 + 2.5 * fbm(rq * 5.0)) * 0.5 + 0.5;
            float crease = smoothstep(0.55, 0.95, w) * dent * smoothstep(0.06, 0.2, length(rq)) * (1.0 - smoothstep(0.35, 0.6, length(rq)));
            albedo *= 1.0 - 0.12 * dent - 0.16 * crease;
            N = normalize(N + vec3(normalize(vec2(-sin(a), cos(a))) * (w - 0.5) * 0.35 * dent, 0.0));
        }
        rough = 0.55;
    } else if (uMaterial == 3) {                  // arena floor: competition carpet
        albedo *= 0.85 + 0.25 * fbm(p * 30.0) + 0.1 * fbm(p * 2.0);
        rough = 0.95; sheen = 0.2;
    } else if (uMaterial == 4) {                  // walls: painted block / panels
        float n = fbm(vUV * 3.0);
        albedo *= 0.92 + 0.1 * n;
        float joint = smoothstep(0.012, 0.0, abs(fract(vUV.y / 0.4) - 0.5) - 0.488) + smoothstep(0.012, 0.0, abs(fract(vUV.x / 0.8 + 0.5 * floor(vUV.y / 0.4)) - 0.5) - 0.49);
        albedo *= 1.0 - 0.12 * clamp(joint, 0.0, 1.0);
        rough = 0.9;
    } else if (uMaterial == 5) {                  // light panels / windows
        emit = vCol * 6.0;
        albedo = vec3(0.0);
    } else if (uMaterial == 6) {                  // safety mats beside the track
        albedo *= 0.9 + 0.15 * fbm(p * 25.0);
        rough = 0.7;
    } else if (uMaterial == 8) {                  // LED boards: soft colour blocks, no text
        vec2 q = vUV;
        float wv = sin(q.x * 0.18) * 0.25 + sin(q.x * 0.07 + 1.3) * 0.2;
        float band = q.y / 0.9 - 0.5 - wv;
        vec3 c1 = mix(vec3(0.35, 0.12, 0.75), vec3(0.95, 0.25, 0.25), smoothstep(-0.4, 0.3, band));
        c1 = mix(c1, vec3(1.0, 0.55, 0.25), smoothstep(0.2, 0.6, band));
        float streak = 0.75 + 0.25 * sin(q.x * 2.3 + band * 9.0);
        emit = c1 * streak * 0.9;
        albedo = vec3(0.0);
    } else if (uMaterial == 9) {                  // stands: dim, varied crowd in the dark
        float row = floor((vPos.z + 0.3) / 0.45);
        float sx = vUV.x / 0.52 + 0.5 * hash(vec2(row, 7.0));      // rows offset from each other
        vec2 cell = vec2(floor(sx), row);
        float h = hash(cell), h2 = hash(cell + 11.0), h3 = hash(cell + 23.0);
        float occupied = step(0.22, h);                          // some empty seats
        // muted clothing: mostly dark/neutral, some team colours
        vec3 team = 0.30 + 0.30 * cos(6.2831 * (h2 + vec3(0.0, 0.33, 0.67)));
        vec3 neutral = vec3(0.10 + 0.35 * h3);
        vec3 shirt = mix(neutral, team, step(0.55, h2));
        float jx = (h3 - 0.5) * 0.18, wid = 0.24 + 0.10 * h2, ht = 0.62 + 0.18 * h;   // size and lean vary
        float fx = abs(fract(sx) - 0.5 - jx);
        float fz = fract((vPos.z + 0.3) / 0.45);
        float body = occupied * smoothstep(wid + 0.04, wid - 0.03, fx) * step(0.08, fz) * step(fz, ht);
        float hy = ht + 0.11;
        float head = occupied * smoothstep(0.13, 0.09, length(vec2(fx * 1.1, (fz - hy) * 0.95)));
        vec3 skin = vec3(0.40, 0.26, 0.19) * (0.45 + 0.75 * hash(cell + 3.0));
        vec3 hair = vec3(0.05 + 0.25 * step(0.8, h3) * h2);
        float hairCap = head * step(hy + 0.02 + 0.03 * h, fz);
        float vertical = 1.0 - step(0.5, N.z);
        albedo = mix(albedo * 0.6, shirt * 0.55, body * vertical);
        albedo = mix(albedo, mix(skin, hair, hairCap), head * vertical);
        rough = 0.9;
    } else if (uMaterial == 10) {                 // black stage curtain: soft vertical folds
        float f = sin(vUV.x * 9.0 + 1.7 * sin(vUV.x * 1.3)) * 0.5 + 0.5;
        albedo = vec3(0.010, 0.010, 0.012) * (0.5 + 0.9 * f);
        rough = 0.95;
    } else if (uMaterial == 7) {                  // track side skirt (fabric)
        albedo *= 0.85 + 0.2 * fbm(vec2(vUV.x * 40.0, vUV.y * 3.0));
        rough = 1.0; sheen = 0.3;
    }
    float sh = shadowAt(vLight, N);
    sh *= mix(0.45, 1.0, 1.0 - smoothstep(3.5, 9.0, abs(vPos.y)));   // lights aimed at the track
    float ao = sphereAO(vPos, N);
    vec3 col = shade(vPos, N, albedo, rough, f0, 0.0, vec3(0.0), sh, ao, sheen) + emit;
    // distance haze
    float dist = length(uEye - vPos);
    col = mix(col, uFogCol, 1.0 - exp(-dist * 0.03));
    fragColor = vec4(col, 1.0);
}
)GLSL";

const char* kSkinVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec3 aCol;
layout(location = 3) in vec4 aJoints;
layout(location = 4) in vec4 aWeights;
layout(location = 5) in vec2 aUV;
layout(location = 6) in vec4 aTan;
layout(location = 7) in vec4 aFlat;   // hand morph deltas (bind pose), w = side (+1 left)
layout(location = 8) in vec3 aFist;
layout(location = 9) in vec3 aFlatN;
layout(location = 10) in vec3 aFistN;
uniform vec4 uHand;          // flat L, flat R, fist L, fist R weights
uniform mat4 uVP;
uniform mat4 uLightVP;
uniform float uInflate;     // push clothes out along the normal (m)
out vec3 vPos; out vec3 vNrm; out vec3 vCol; out vec4 vLight;
out vec2 vUV; out vec4 vTan;

uniform vec4 uDQ[64];       // per bone: real part (rotation quat xyzw), dual part (translation)
uniform vec4 uTurn;         // forearm turn left, right (rad), 1 / forearm length
uniform vec3 uElbow[2];     // elbows in the bind pose
uniform vec3 uForeAxis[2];  // forearm axis in the bind pose, wrist to elbow
vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
vec4 qmul(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
vec3 dqTrans(vec4 r, vec4 d) { return 2.0 * (r.w * d.xyz - d.w * r.xyz + cross(r.xyz, d.xyz)); }
// The forearm bone comes without its turn (palm up / palm down). On a real arm
// the skin follows the two forearm bones: no turn at the elbow, all of it at
// the wrist. Adds the share that belongs at bind-pose point P.
void turnForearm(int side, vec3 P, inout vec4 r, inout vec4 d) {
    float u = clamp(dot(uElbow[side] - P, uForeAxis[side]) * uTurn.z, 0.0, 1.0);
    float h = 0.5 * uTurn[side] * u;
    vec4 q = vec4(uForeAxis[side] * sin(h), cos(h));
    vec3 t = uElbow[side] - qrot(q, uElbow[side]);
    vec4 e = 0.5 * vec4(t * q.w + cross(t, q.xyz), -dot(t, q.xyz));
    d = qmul(r, e) + qmul(d, q);
    r = qmul(r, q);
}
// Dual-quaternion skinning (Kavan et al. 2007): blends rotations without the
// volume loss of linear blend skinning (shoulders with arms overhead, tucks).
void dqBlend(vec4 j, vec4 w, vec3 P, out vec4 r, out vec4 d) {
    ivec4 b = ivec4(j);
    // Hemispheres are made consistent per bone on the CPU (each bone agrees
    // with its parent along the helper chain), so no per-vertex sign test.
    r = vec4(0.0); d = vec4(0.0);
    for (int k = 0; k < 4; ++k) {
        vec4 rk = uDQ[b[k] * 2], dk = uDQ[b[k] * 2 + 1];
        if (b[k] == 5) turnForearm(0, P, rk, dk);         // forearm_l
        else if (b[k] == 8) turnForearm(1, P, rk, dk);    // forearm_r
        float wk = w[k];
        r += wk * rk; d += wk * dk;
    }
    float n = length(r);
    r /= n; d /= n;
}
uniform mat4 uBones[32];
uniform float uDQMix;       // 0 = linear blend skinning, 1 = dual quaternion
void main() {
    vec4 r, d;
    dqBlend(aJoints, aWeights, aPos, r, d);
    mat4 S = aWeights.x * uBones[int(aJoints.x)] + aWeights.y * uBones[int(aJoints.y)]
           + aWeights.z * uBones[int(aJoints.z)] + aWeights.w * uBones[int(aJoints.w)];
    bool left = aFlat.w > 0.0;
    float wf = left ? uHand.x : uHand.y, wk = left ? uHand.z : uHand.w;
    vec3 P0 = aPos + wf * aFlat.xyz + wk * aFist;
    vec3 N0 = normalize(aNrm + wf * aFlatN + wk * aFistN + 1e-6);
    vec3 n = normalize(mix(mat3(S) * N0, qrot(r, N0), uDQMix));
    vec3 p = mix((S * vec4(P0, 1.0)).xyz, qrot(r, P0) + dqTrans(r, d), uDQMix) + n * uInflate;
    vPos = p; vNrm = n; vCol = aCol; vUV = aUV;
    vTan = vec4(normalize(mix(mat3(S) * aTan.xyz, qrot(r, aTan.xyz), uDQMix) + 1e-6), aTan.w);
    vLight = uLightVP * vec4(p, 1.0);
    gl_Position = uVP * vec4(p, 1.0);
}
)GLSL";

const char* kSkinFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol; in vec4 vLight;
in vec2 vUV; in vec4 vTan;
uniform vec3 uBase;
uniform float uRough;
uniform int uKind;          // 0 skin, 1 singlet (lycra), 2 shorts, 3 hair, 4 eyes
uniform vec3 uFogCol;
// glTF textures; a flag is 0 when the file has none and the factors are used
uniform sampler2D uTexBase, uTexNormal, uTexORM;
uniform int uHasBase, uHasNormal, uHasORM;
uniform float uNormalScale, uAOStrength, uAlphaCutoff;
out vec4 fragColor;
void main() {
    vec3 Ng = normalize(vNrm);
    if (!gl_FrontFacing) Ng = -Ng;
    vec4 tb = uHasBase != 0 ? texture(uTexBase, vUV) : vec4(1.0);
    if (uAlphaCutoff >= 0.0 && tb.a < uAlphaCutoff) discard;      // hairline (alphaMode MASK)
    vec3 N = Ng;
    if (uHasNormal != 0) {
        vec3 T = normalize(vTan.xyz - Ng * dot(Ng, vTan.xyz));
        vec3 B = (gl_FrontFacing ? 1.0 : -1.0) * vTan.w * cross(Ng, T);
        vec3 tn = texture(uTexNormal, vUV).xyz * 2.0 - 1.0;
        tn.xy *= uNormalScale;
        N = normalize(T * tn.x + B * tn.y + Ng * max(tn.z, 1e-3));
    }
    vec3 albedo = uBase * (uHasBase != 0 ? tb.rgb : vCol);
    float rough = uRough, ao = 1.0;
    if (uHasORM != 0) {
        vec3 orm = texture(uTexORM, vUV).rgb;
        rough = clamp(uRough * orm.g, 0.05, 1.0);
        ao = mix(1.0, orm.r, uAOStrength);
    }
    float wrap = 0.0, sheen = 0.0, f0 = 0.04;
    vec3 sss = vec3(0.0);
    float thin = 0.0;
    if (uKind == 0) {
        // skin: wrapped diffuse tinted red where light scatters under the skin;
        // the body texture's alpha says how thin it is (ears, nose, fingers)
        thin = uHasBase != 0 ? tb.a : 0.5;
        wrap = 0.18 + 0.3 * thin; sss = vec3(1.0, 0.42, 0.28) * (0.5 + 0.5 * thin); f0 = 0.028;
    }
    else if (uKind == 1) { wrap = 0.15; sheen = 0.6; f0 = 0.05; }
    else if (uKind == 2) { wrap = 0.2; sheen = 0.5; }
    else if (uKind == 3) {
        wrap = 0.3; sheen = 0.25;
        if (uHasBase == 0) albedo *= 0.85 + 0.3 * fbm(vec2(vPos.z * 300.0, (vPos.x + vPos.y) * 40.0));
    }
    else if (uKind == 4) { f0 = 0.06; rough = min(rough, 0.15); }   // wet cornea
    float sh = shadowAt(vLight, Ng);
    ao *= 0.85 + 0.15 * clamp(N.z * 0.5 + 0.5, 0.0, 1.0);   // a little sky occlusion under the body
    vec3 col = shade(vPos, N, albedo, rough, f0, wrap, sss, sh, ao, sheen);
    if (uKind == 0 && thin > 0.0) {
        // light through thin parts (ears, fingers) when lit from behind
        vec3 V = normalize(uEye - vPos);
        float back = pow(max(dot(V, -uKeyDir), 0.0), 3.0) * max(dot(-Ng, uKeyDir), 0.0);
        float rimBack = pow(max(dot(V, -uRimDir), 0.0), 3.0);
        col += (uKeyCol * back * sh + uRimCol * rimBack * 0.5) * vec3(1.0, 0.3, 0.18) * albedo * thin * thin;
    }
    float dist = length(uEye - vPos);
    col = mix(col, uFogCol, 1.0 - exp(-dist * 0.03));
    fragColor = vec4(col, 1.0);
}
)GLSL";

const char* kShadowSkinVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 3) in vec4 aJoints;
layout(location = 4) in vec4 aWeights;
layout(location = 7) in vec4 aFlat;
layout(location = 8) in vec3 aFist;
uniform vec4 uHand;
uniform mat4 uLightVP;

uniform vec4 uDQ[64];       // per bone: real part (rotation quat xyzw), dual part (translation)
uniform vec4 uTurn;         // forearm turn left, right (rad), 1 / forearm length
uniform vec3 uElbow[2];     // elbows in the bind pose
uniform vec3 uForeAxis[2];  // forearm axis in the bind pose, wrist to elbow
vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
vec4 qmul(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
vec3 dqTrans(vec4 r, vec4 d) { return 2.0 * (r.w * d.xyz - d.w * r.xyz + cross(r.xyz, d.xyz)); }
// The forearm bone comes without its turn (palm up / palm down). On a real arm
// the skin follows the two forearm bones: no turn at the elbow, all of it at
// the wrist. Adds the share that belongs at bind-pose point P.
void turnForearm(int side, vec3 P, inout vec4 r, inout vec4 d) {
    float u = clamp(dot(uElbow[side] - P, uForeAxis[side]) * uTurn.z, 0.0, 1.0);
    float h = 0.5 * uTurn[side] * u;
    vec4 q = vec4(uForeAxis[side] * sin(h), cos(h));
    vec3 t = uElbow[side] - qrot(q, uElbow[side]);
    vec4 e = 0.5 * vec4(t * q.w + cross(t, q.xyz), -dot(t, q.xyz));
    d = qmul(r, e) + qmul(d, q);
    r = qmul(r, q);
}
// Dual-quaternion skinning (Kavan et al. 2007): blends rotations without the
// volume loss of linear blend skinning (shoulders with arms overhead, tucks).
void dqBlend(vec4 j, vec4 w, vec3 P, out vec4 r, out vec4 d) {
    ivec4 b = ivec4(j);
    // Hemispheres are made consistent per bone on the CPU (each bone agrees
    // with its parent along the helper chain), so no per-vertex sign test.
    r = vec4(0.0); d = vec4(0.0);
    for (int k = 0; k < 4; ++k) {
        vec4 rk = uDQ[b[k] * 2], dk = uDQ[b[k] * 2 + 1];
        if (b[k] == 5) turnForearm(0, P, rk, dk);         // forearm_l
        else if (b[k] == 8) turnForearm(1, P, rk, dk);    // forearm_r
        float wk = w[k];
        r += wk * rk; d += wk * dk;
    }
    float n = length(r);
    r /= n; d /= n;
}
uniform mat4 uBones[32];
uniform float uDQMix;
void main() {
    vec4 r, d;
    dqBlend(aJoints, aWeights, aPos, r, d);
    mat4 S = aWeights.x * uBones[int(aJoints.x)] + aWeights.y * uBones[int(aJoints.y)]
           + aWeights.z * uBones[int(aJoints.z)] + aWeights.w * uBones[int(aJoints.w)];
    bool left = aFlat.w > 0.0;
    vec3 P0 = aPos + (left ? uHand.x : uHand.y) * aFlat.xyz + (left ? uHand.z : uHand.w) * aFist;
    gl_Position = uLightVP * vec4(mix((S * vec4(P0, 1.0)).xyz, qrot(r, P0) + dqTrans(r, d), uDQMix), 1.0);
}
)GLSL";
const char* kShadowFS = R"GLSL(
void main() {}
)GLSL";

const char* kPostVS = R"GLSL(
out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
const char* kPostFS = R"GLSL(
in vec2 vUV;
uniform sampler2D uTex;
uniform sampler2D uDepth;
uniform float uExposure;
uniform float uFocus;       // focus distance (m)
uniform vec2 uNearFar;
uniform float uMaxCoc;      // px
out vec4 fragColor;
float linDepth(float d) { float z = d * 2.0 - 1.0; return 2.0 * uNearFar.x * uNearFar.y / (uNearFar.y + uNearFar.x - z * (uNearFar.y - uNearFar.x)); }
// The depth is one MSAA sample but the colour is resolved, so a silhouette
// pixel carries body colour with background depth. Taking the nearest depth
// of the pixel and its neighbours keeps those pixels sharp and out of the
// background blur (otherwise they smear into a bright halo round the body).
float coc(vec2 uv) {
    vec2 px = 1.0 / vec2(textureSize(uDepth, 0));
    float d = texture(uDepth, uv).r;
    d = min(d, texture(uDepth, uv + vec2(px.x, 0)).r);
    d = min(d, texture(uDepth, uv - vec2(px.x, 0)).r);
    d = min(d, texture(uDepth, uv + vec2(0, px.y)).r);
    d = min(d, texture(uDepth, uv - vec2(0, px.y)).r);
    float z = linDepth(d);
    return clamp(abs(z - uFocus) / z * 2.2, 0.0, 1.0) * uMaxCoc;
}
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
    // depth of field (broadcast lens): blur what is far from the focus distance
    vec2 px0 = 1.0 / vec2(textureSize(uTex, 0));
    float r = coc(vUV);
    vec3 c = texture(uTex, vUV).rgb;
    if (r > 0.6) {
        vec3 acc = c; float wsum = 1.0;
        for (int i = 0; i < 24; ++i) {
            float a = float(i) * 2.39996;
            float rr = sqrt(float(i) + 0.5) / sqrt(24.0);
            vec2 o = vec2(cos(a), sin(a)) * rr * r * px0;
            float rs = coc(vUV + o);
            float dist = rr * r;
            float w = smoothstep(dist - 1.0, dist + 0.5, rs);   // a sample counts only if its own blur reaches here
            
            acc += texture(uTex, vUV + o).rgb * w; wsum += w;
        }
        c = acc / wsum;
    }
    c *= uExposure;
    // cheap glow around very bright pixels (light panels)
    vec2 px = 1.0 / vec2(textureSize(uTex, 0));
    vec3 glow = vec3(0.0);
    for (int i = -3; i <= 3; ++i)
        for (int j = -3; j <= 3; ++j) {
            vec3 s = texture(uTex, vUV + vec2(i, j) * px * 3.0).rgb;
            glow += max(s - 3.0, 0.0);
        }
    c += glow / 49.0 * 0.6 * uExposure;
    c = aces(c);
    vec2 d = vUV - 0.5;
    c *= 1.0 - 0.35 * dot(d, d);
    c = pow(c, vec3(1.0 / 2.2));
    c += (fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255.0;
    fragColor = vec4(c, 1.0);
}
)GLSL";

V3 srgb(float r, float g, float b) { auto f = [](float c) { return std::pow(c, 2.2f); }; return {f(r), f(g), f(b)}; }

void setM4(GLuint p, const char* n, const M4& m) { glUniformMatrix4fv(glGetUniformLocation(p, n), 1, GL_FALSE, m.data()); }
void setV3(GLuint p, const char* n, const V3& v) { glUniform3f(glGetUniformLocation(p, n), v.x, v.y, v.z); }
void setF(GLuint p, const char* n, float v) { glUniform1f(glGetUniformLocation(p, n), v); }
void setI(GLuint p, const char* n, int v) { glUniform1i(glGetUniformLocation(p, n), v); }

V3 toV3(const tumble::Vec3& v) { return {float(v.x), float(v.y), float(v.z)}; }

}  // namespace

bool Renderer::init(std::string* err) {
    try {
        litProg_ = compileProgram(kLitVS, std::string(kCommon) + kLitFS);
        skinProg_ = compileProgram(kSkinVS, std::string(kCommon) + kSkinFS);
        shadowSkinProg_ = compileProgram(kShadowSkinVS, kShadowFS);
        postProg_ = compileProgram(kPostVS, kPostFS);
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return false;
    }
    {
        const char* glb = std::getenv("TUMBLE_FIGURE_GLB");   // test another figure
        const std::string path = glb ? glb : FIGURE_GLB;
        if (!figure_.load(path, err)) return false;
        // which figure this is (stale copies of the glb have shown an old model)
        std::string names;
        for (const auto& pt : figure_.parts) names += (names.empty() ? "" : ",") + pt.name;
        long bytes = 0;
        if (FILE* f = std::fopen(path.c_str(), "rb")) { std::fseek(f, 0, SEEK_END); bytes = std::ftell(f); std::fclose(f); }
        std::fprintf(stderr, "figure: %s (%.1f MB, %zu parts: %s)\n", path.c_str(), bytes / 1048576.0, figure_.parts.size(), names.c_str());
        std::string why;
        const std::string fix = path.substr(0, path.find_last_of("/\\") + 1) + "shoulder_correction.bin";
        if (!shoulderFix_.load(fix, figure_, &why)) std::fprintf(stderr, "no shoulder correction: %s\n", why.c_str());
    }
    bind_ = tumble_figure::bindFrames(body_);
    shadow_ = makeShadowTarget(2048);
    glGenVertexArrays(1, &fsVao_);
    buildEnvironment();
    return true;
}

void Renderer::resize(int w, int h) {
    if (w == w_ && h == h_) return;
    w_ = w; h_ = h;
    destroy(hdr_);
    destroy(resolve_);
    hdr_ = makeHdrTarget(w, h, 4);
    resolve_ = makeHdrTarget(w, h, 1);
}

// Static hall people (figure/out/props/*.glb, Rocketbox MIT): read once, the
// base-colour texture baked into vertex colours (they are seen at a distance),
// alpha-masked hair cards kept where the texture is opaque. Placed with a yaw
// about z; glb is Y-up facing +Z with feet at y = 0.
namespace {
struct PropMesh { std::vector<float> p, n, c; std::vector<unsigned> idx; bool ok = false; };
const PropMesh& loadProp(const std::string& file) {
    static std::map<std::string, PropMesh> cache;
    auto it = cache.find(file);
    if (it != cache.end()) return it->second;
    PropMesh& m = cache[file];
    const std::string path = std::string(FIGURE_GLB).substr(0, std::string(FIGURE_GLB).find_last_of('/') + 1) + "props/" + file;
    cgltf_options opt{};
    cgltf_data* d = nullptr;
    if (cgltf_parse_file(&opt, path.c_str(), &d) != cgltf_result_success) { std::fprintf(stderr, "props: cannot read %s\n", path.c_str()); return m; }
    if (cgltf_load_buffers(&opt, d, path.c_str()) != cgltf_result_success || d->meshes_count == 0) { cgltf_free(d); return m; }
    const cgltf_primitive& pr = d->meshes[0].primitives[0];
    const cgltf_accessor *pos = nullptr, *nrm = nullptr, *uv = nullptr;
    for (cgltf_size k = 0; k < pr.attributes_count; ++k) {
        const auto& at = pr.attributes[k];
        if (at.type == cgltf_attribute_type_position) pos = at.data;
        else if (at.type == cgltf_attribute_type_normal) nrm = at.data;
        else if (at.type == cgltf_attribute_type_texcoord && at.index == 0) uv = at.data;
    }
    if (!pos || !nrm || !pr.indices) { cgltf_free(d); return m; }
    int w = 0, h = 0, nc = 0;
    unsigned char* px = nullptr;
    float cutoff = -1;
    if (pr.material) {
        const auto& tv = pr.material->pbr_metallic_roughness.base_color_texture;
        if (tv.texture && tv.texture->image && tv.texture->image->buffer_view) {
            const auto* bv = tv.texture->image->buffer_view;
            px = stbi_load_from_memory(static_cast<const unsigned char*>(bv->buffer->data) + bv->offset, (int)bv->size, &w, &h, &nc, 4);
        }
        if (pr.material->alpha_mode == cgltf_alpha_mode_mask) cutoff = pr.material->alpha_cutoff;
    }
    const size_t n = pos->count;
    m.p.resize(n * 3); m.n.resize(n * 3); m.c.assign(n * 3, 0.5f);
    std::vector<float> alpha(n, 1.f);
    for (size_t i = 0; i < n; ++i) {
        float a[3], b[3], t[2] = {0, 0};
        cgltf_accessor_read_float(pos, i, a, 3);
        cgltf_accessor_read_float(nrm, i, b, 3);
        if (uv) cgltf_accessor_read_float(uv, i, t, 2);
        m.p[i * 3] = a[0]; m.p[i * 3 + 1] = -a[2]; m.p[i * 3 + 2] = a[1];   // Y-up -> Z-up
        m.n[i * 3] = b[0]; m.n[i * 3 + 1] = -b[2]; m.n[i * 3 + 2] = b[1];
        if (px) {
            const int x = std::clamp(int(t[0] * w), 0, w - 1), y = std::clamp(int(t[1] * h), 0, h - 1);
            const unsigned char* q = px + 4 * (size_t(y) * w + x);
            for (int k = 0; k < 3; ++k) { const float v = q[k] / 255.f; m.c[i * 3 + k] = v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
            alpha[i] = q[3] / 255.f;
        }
    }
    for (cgltf_size k = 0; k + 2 < pr.indices->count; k += 3) {
        unsigned t[3];
        for (int j = 0; j < 3; ++j) t[j] = (unsigned)cgltf_accessor_read_index(pr.indices, k + j);
        if (cutoff >= 0 && (alpha[t[0]] + alpha[t[1]] + alpha[t[2]]) / 3 < cutoff) continue;
        m.idx.insert(m.idx.end(), t, t + 3);
    }
    if (px) stbi_image_free(px);
    cgltf_free(d);
    m.ok = true;
    return m;
}
void addProp(gfx::MeshBuilder& b, const std::string& file, gfx::V3 at, float yaw) {
    const PropMesh& m = loadProp(file);
    if (!m.ok) return;
    // the glb faces +Z (Y-up) = -Y here; yaw 0 faces -y, rotate about z
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const unsigned base = (unsigned)b.v.size();
    for (size_t i = 0; i < m.p.size() / 3; ++i) {
        gfx::Vertex v{};
        const float x = m.p[i * 3], y = m.p[i * 3 + 1], nx = m.n[i * 3], ny = m.n[i * 3 + 1];
        v.p[0] = at.x + cy * x - sy * y; v.p[1] = at.y + sy * x + cy * y; v.p[2] = at.z + m.p[i * 3 + 2];
        v.n[0] = cy * nx - sy * ny; v.n[1] = sy * nx + cy * ny; v.n[2] = m.n[i * 3 + 2];
        for (int k = 0; k < 3; ++k) v.c[k] = m.c[i * 3 + k];
        b.v.push_back(v);
    }
    for (unsigned t : m.idx) b.i.push_back(base + t);
}
}   // namespace

void Renderer::buildEnvironment() {
    for (auto& p : env_) { glDeleteVertexArrays(1, &p.mesh.vao); glDeleteBuffers(1, &p.mesh.vbo); glDeleteBuffers(1, &p.mesh.ebo); }
    env_.clear();
    const Layout& L = layout;
    const float x0 = L.trackEnd - L.trackLen - L.runUp, x1 = L.trackEnd, xm = L.trackEnd + L.matLen;
    const float floorZ = -L.platform;
    const float hallX0 = x0 - 12, hallX1 = xm + 16, hallY = 22, hallH = 14;

    // Track + run-up top surface: fine grid so it can dip under the feet. The
    // run-up strip is narrower than the track (it is only run on) and has its
    // own colour in the shader (uv.x < 0).
    const float xs = x1 - L.trackLen, rw = L.runUpWid / 2;
    {
        MeshBuilder b;
        b.gridZ(xs, x1, -1.0f, 1.0f, 0.0f, int((x1 - xs) / 0.05f), 40, srgb(0.80f, 0.27f, 0.14f));
        b.gridZ(x0, xs, -rw, rw, 0.0f, int((xs - x0) / 0.05f), 32, srgb(0.80f, 0.27f, 0.14f));
        for (auto& v : b.v) { v.uv[0] = v.p[0] - xs; v.uv[1] = v.p[1]; }
        env_.push_back({b.build(), MatTrack, 0.9f});
    }
    {   // track skirt (sides and start), red fabric; the run-up's in dark blue
        MeshBuilder b;
        const V3 c = srgb(0.55f, 0.12f, 0.10f);
        b.quad({xs, -1, floorZ}, {x1, -1, floorZ}, {x1, -1, 0}, {xs, -1, 0}, c);
        b.quad({x1, 1, floorZ}, {xs, 1, floorZ}, {xs, 1, 0}, {x1, 1, 0}, c);
        b.quad({xs, 1, floorZ}, {xs, rw, floorZ}, {xs, rw, 0}, {xs, 1, 0}, c);
        b.quad({xs, -rw, floorZ}, {xs, -1, floorZ}, {xs, -1, 0}, {xs, -rw, 0}, c);
        const V3 cb = srgb(0.08f, 0.14f, 0.32f);
        b.quad({x0, -rw, floorZ}, {xs, -rw, floorZ}, {xs, -rw, 0}, {x0, -rw, 0}, cb);
        b.quad({xs, rw, floorZ}, {x0, rw, floorZ}, {x0, rw, 0}, {xs, rw, 0}, cb);
        b.quad({x0, rw, floorZ}, {x0, -rw, floorZ}, {x0, -rw, 0}, {x0, rw, 0}, cb);
        env_.push_back({b.build(), MatSkirt, 1.0f});
    }
    // Landing mat: top grid in mat-local uv (x from the track end, y across).
    {
        MeshBuilder b;
        const int nx = int(L.matLen / 0.03f), ny = int(L.matWid / 0.03f);
        b.gridZ(x1, xm, -L.matWid / 2, L.matWid / 2, 0.0f, nx, ny, srgb(0.92f, 0.87f, 0.70f));
        for (auto& v : b.v) { v.uv[0] = v.p[0] - x1; v.uv[1] = v.p[1]; }
        env_.push_back({b.build(), MatLanding, 0.55f});
        MeshBuilder s;   // sides: vinyl, slightly rounded look via darker band
        const V3 c = srgb(0.70f, 0.14f, 0.12f);
        const float w = L.matWid / 2;
        s.quad({x1, -w, floorZ}, {xm, -w, floorZ}, {xm, -w, 0}, {x1, -w, 0}, c);
        s.quad({xm, w, floorZ}, {x1, w, floorZ}, {x1, w, 0}, {xm, w, 0}, c);
        s.quad({xm, -w, floorZ}, {xm, w, floorZ}, {xm, w, 0}, {xm, -w, 0}, c);
        env_.push_back({s.build(), MatPlain, 0.45f});
    }
    // Safety mats beside the track (FIG safety zone): light grey, 5 cm on the floor.
    {
        MeshBuilder b;
        const V3 c = srgb(0.55f, 0.55f, 0.58f);
        for (float side : {-1.f, 1.f}) {
            const float ya = side < 0 ? -3.0f : 1.0f, yb = side < 0 ? -1.0f : 3.0f;
            for (float x = x0 + 4; x < x1 - 0.1f; x += 2.0f)
                b.box({x + 0.005f, ya + 0.005f, floorZ}, {std::min(x + 2.0f, x1) - 0.005f, yb - 0.005f, floorZ + 0.05f}, c);
        }
        env_.push_back({b.build(), MatSafety, 0.7f});
    }
    // Surround mats round the landing mat: red and white blocks.
    {
        MeshBuilder b;
        const float w = L.matWid / 2;
        int k = 0;
        for (float x = x1 - 2.0f; x < xm + 2.0f - 0.01f; x += 1.0f, ++k)
            for (float side : {-1.f, 1.f}) {
                const V3 c = (k % 2) ? srgb(0.70f, 0.11f, 0.11f) : srgb(0.75f, 0.12f, 0.12f);   // solid red blocks (QA v6)
                const float h = x < x1 ? 0.12f : 0.22f;
                const float ya = side < 0 ? -w - 1.0f : w, yb = side < 0 ? -w : w + 1.0f;
                b.box({x + 0.01f, ya + 0.01f, floorZ}, {x + 0.99f, yb - 0.01f, floorZ + h}, c);
            }
        for (float y = -w - 1.0f; y < w + 1.0f - 0.01f; y += 1.0f, ++k) {
            const V3 c = (k % 2) ? srgb(0.70f, 0.11f, 0.11f) : srgb(0.75f, 0.12f, 0.12f);   // solid red blocks (QA v6)
            b.box({xm + 0.01f, y + 0.01f, floorZ}, {xm + 1.2f, y + 0.99f, floorZ + 0.22f}, c);
        }
        env_.push_back({b.build(), MatSafety, 0.7f});
    }
    // Arena floor: competition carpet
    {
        MeshBuilder b;
        b.gridZ(hallX0, hallX1, -hallY, hallY, floorZ, 8, 8, srgb(0.46f, 0.46f, 0.48f));
        env_.push_back({b.build(), MatFloor, 0.9f});
    }
    // LED advertising boards behind the track (far side) - emissive, abstract pattern
    {
        MeshBuilder b;
        const float y = -7.5f, h = 0.8f;
        b.quad({x0 - 2, y, floorZ}, {xm + 8, y, floorZ}, {xm + 8, y, floorZ + h}, {x0 - 2, y, floorZ + h}, srgb(0.15f, 0.45f, 0.95f));
        for (auto& v : b.v) { v.uv[0] = v.p[0]; v.uv[1] = v.p[2] - floorZ; }
        env_.push_back({b.build(), MatLED, 1.0f});
        MeshBuilder f;   // board frames / backs
        f.box({x0 - 2, y - 0.25f, floorZ}, {xm + 8, y - 0.01f, floorZ + h + 0.02f}, srgb(0.03f, 0.03f, 0.04f));
        env_.push_back({f.build(), MatPlain, 0.6f});
    }
    // Stands with a dim crowd behind the boards, and walls/ceiling in darkness.
    {
        MeshBuilder b;
        const V3 st = srgb(0.22f, 0.23f, 0.27f);
        for (int r = 0; r < 14; ++r) {
            const float yA = -9.0f - 0.85f * r, z = floorZ + 1.0f + 0.45f * r;
            b.box({hallX0 + 4, yA - 0.85f, floorZ}, {hallX1 - 4, yA, z}, st);
        }
        for (auto& v : b.v) { v.uv[0] = v.p[0]; v.uv[1] = v.p[2]; }
        env_.push_back({b.build(), MatCrowd, 0.9f});
        MeshBuilder w;
        const V3 wc = srgb(0.07f, 0.07f, 0.10f);
        const float zt = floorZ + hallH, zb = floorZ;
        w.quad({hallX0, -hallY, zb}, {hallX1, -hallY, zb}, {hallX1, -hallY, zt}, {hallX0, -hallY, zt}, wc);
        w.quad({hallX1, hallY, zb}, {hallX0, hallY, zb}, {hallX0, hallY, zt}, {hallX1, hallY, zt}, wc);
        w.quad({hallX0, hallY, zb}, {hallX0, -hallY, zb}, {hallX0, -hallY, zt}, {hallX0, hallY, zt}, wc);
        w.quad({hallX1, -hallY, zb}, {hallX1, hallY, zb}, {hallX1, hallY, zt}, {hallX1, -hallY, zt}, wc);
        w.quad({hallX0, -hallY, zt}, {hallX0, hallY, zt}, {hallX1, hallY, zt}, {hallX1, -hallY, zt}, srgb(0.12f, 0.12f, 0.14f));
        env_.push_back({w.build(), MatWall, 0.9f});
    }
    // Back of the hall behind the run-up: black stage curtain with a wide
    // generic wave banner across its foot (no text or logos).
    {
        MeshBuilder c;
        const float xc = x0 - 9.0f;   // behind the down-the-track camera at the start
        c.quad({xc, hallY, floorZ}, {xc, -hallY, floorZ}, {xc, -hallY, floorZ + 11}, {xc, hallY, floorZ + 11}, srgb(0.03f, 0.03f, 0.03f));
        for (auto& v : c.v) { v.uv[0] = v.p[1]; v.uv[1] = v.p[2]; }
        env_.push_back({c.build(), MatCurtain, 0.95f});
        MeshBuilder w;   // banner: a gently curved strip in front of the curtain
        const int n = 40;
        for (int i = 0; i < n; ++i) {
            const float ya = -14.f + 28.f * i / n, yb = -14.f + 28.f * (i + 1) / n;
            auto top = [&](float y) { return floorZ + 2.2f + 0.9f * std::sin(y * 0.22f + 0.6f) + 0.5f * std::sin(y * 0.5f); };
            w.quad({xc + 0.3f, yb, floorZ + 0.6f}, {xc + 0.3f, ya, floorZ + 0.6f}, {xc + 0.3f, ya, top(ya)}, {xc + 0.3f, yb, top(yb)}, srgb(1, 1, 1));
        }
        for (auto& v : w.v) { v.uv[0] = -v.p[1] * 1.6f; v.uv[1] = (v.p[2] - floorZ - 0.6f) * 0.5f; }
        env_.push_back({w.build(), MatLED, 1.0f});
    }
    // Trampolines along both sides (blue frame pads, black bed, legs), the
    // way the Worlds hall shares the floor with the trampoline event.
    {
        MeshBuilder b, bed;
        const V3 blue = srgb(0.10f, 0.28f, 0.70f), steel = srgb(0.55f, 0.56f, 0.60f), black = srgb(0.03f, 0.03f, 0.035f);
        auto tramp = [&](float cx, float cy) {
            const float hx = 2.6f, hy = 1.5f, z = floorZ + 1.15f, pad = 0.38f;
            b.box({cx - hx, cy - hy, z - 0.08f}, {cx + hx, cy - hy + pad, z}, blue);
            b.box({cx - hx, cy + hy - pad, z - 0.08f}, {cx + hx, cy + hy, z}, blue);
            b.box({cx - hx, cy - hy + pad, z - 0.08f}, {cx - hx + pad, cy + hy - pad, z}, blue);
            b.box({cx + hx - pad, cy - hy + pad, z - 0.08f}, {cx + hx, cy + hy - pad, z}, blue);
            bed.box({cx - hx + pad, cy - hy + pad, z - 0.06f}, {cx + hx - pad, cy + hy - pad, z - 0.04f}, black);
            for (float sx : {-1.f, 1.f}) for (float sy : {-1.f, 1.f})
                b.box({cx + sx * (hx - 0.3f) - 0.04f, cy + sy * (hy - 0.15f) - 0.04f, floorZ}, {cx + sx * (hx - 0.3f) + 0.04f, cy + sy * (hy - 0.15f) + 0.04f, z - 0.08f}, steel);
            // end decks (blue safety platforms)
            b.box({cx - hx - 2.0f, cy - 1.0f, floorZ}, {cx - hx - 0.05f, cy + 1.0f, z - 0.1f}, blue);
            b.box({cx - hx - 2.0f, cy - 1.0f - 1.0f, floorZ}, {cx + hx + 1.0f, cy - 1.6f, floorZ + 0.2f}, srgb(0.16f, 0.36f, 0.78f));
        };
        for (float cx : {x0 + 3.5f, x0 + 11.f, x1 - 3.0f}) tramp(cx, 7.0f);
        for (float cx : {x0 + 6.f, x1 + 1.0f}) tramp(cx, -6.4f);
        env_.push_back({b.build(), MatPlain, 0.6f});
        env_.push_back({bed.build(), MatPlain, 0.85f});
    }
    // Floor prints beside the track: "TUMBLING" in grey block letters on
    // the safety mats, reading along the run (5x7 dot font).
    {
        static const char* glyph[8][7] = {
            {"11111", "00100", "00100", "00100", "00100", "00100", "00100"},   // T
            {"10001", "10001", "10001", "10001", "10001", "10001", "01110"},   // U
            {"10001", "11011", "10101", "10101", "10001", "10001", "10001"},   // M
            {"11110", "10001", "10001", "11110", "10001", "10001", "11110"},   // B
            {"10000", "10000", "10000", "10000", "10000", "10000", "11111"},   // L
            {"01110", "00100", "00100", "00100", "00100", "00100", "01110"},   // I
            {"10001", "11001", "10101", "10011", "10001", "10001", "10001"},   // N
            {"01110", "10001", "10000", "10111", "10001", "10001", "01110"},   // G
        };
        const int word[8] = {0, 1, 2, 3, 4, 5, 6, 7};
        MeshBuilder b;
        const V3 ink = srgb(0.30f, 0.30f, 0.33f);
        const float px = 0.16f, z = floorZ + 0.052f;
        for (float side : {-1.f, 1.f}) {
            const float yc = side * 2.0f;
            // letters run along +x; their "up" points away from the track
            float xs = x1 - 12.0f;
            for (int li = 0; li < 8; ++li, xs += 6 * px) {
                const auto& g = glyph[word[li]];
                for (int r = 0; r < 7; ++r) for (int c = 0; c < 5; ++c) {
                    if (g[r][c] != '1') continue;
                    const float xa = xs + c * px, ya = yc + side * (3.5f - r) * px;
                    const float yb = ya - side * px;
                    const float ylo = std::min(ya, yb), yhi = std::max(ya, yb);
                    b.quad({xa, ylo, z}, {xa + px, ylo, z}, {xa + px, yhi, z}, {xa, yhi, z}, ink);
                }
            }
        }
        env_.push_back({b.build(), MatPlain, 0.9f});
    }
    // People round the floor: officials, coaches and camera crew, as simple
    // standing figures (legs, torso, head); judges seated at a table beside
    // the landing mat; broadcast cameras on tripods.
    {
        MeshBuilder b;
        unsigned seed = 12345u;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return float((seed >> 8) & 0xffff) / 65535.f; };
        auto person = [&](float x, float y, V3 top, V3 legs, float h, bool seated) {
            const float s = h / 1.78f, w = 0.20f * s, d = 0.12f * s;
            const V3 skin = srgb(0.55f + 0.25f * rnd(), 0.38f + 0.15f * rnd(), 0.28f + 0.12f * rnd());
            const float hip = seated ? floorZ + 0.48f : floorZ + 0.90f * s;
            if (seated) b.box({x - w, y - d, floorZ}, {x + w, y + d, floorZ + 0.46f}, legs);
            else {
                b.box({x - w, y - d, floorZ}, {x - 0.02f, y + d, hip}, legs);
                b.box({x + 0.02f, y - d, floorZ}, {x + w, y + d, hip}, legs);
            }
            const float sh = hip + 0.58f * s;
            b.box({x - w - 0.03f, y - d - 0.02f, hip}, {x + w + 0.03f, y + d + 0.02f, sh}, top);
            b.box({x - 0.07f * s, y - 0.08f * s, sh + 0.02f}, {x + 0.07f * s, y + 0.08f * s, sh + 0.24f * s}, skin);
            b.box({x - 0.075f * s, y - 0.085f * s, sh + 0.20f * s}, {x + 0.075f * s, y + 0.085f * s, sh + 0.26f * s}, srgb(0.05f + 0.3f * rnd(), 0.04f, 0.03f));
        };
        const V3 navy = srgb(0.08f, 0.10f, 0.22f), dark = srgb(0.06f, 0.06f, 0.07f), royal = srgb(0.10f, 0.25f, 0.65f);
        // officials and coaches in a loose group behind the start of the run-up,
        // out of the line from the side cameras to the athlete
        for (int i = 0; i < 14; ++i) {
            const float x = x0 - 1.8f - 0.36f * i - 0.3f * rnd(), y = 2.6f + 2.6f * rnd();
            const float pick = rnd();
            const V3 top = pick < 0.3f ? royal : pick < 0.55f ? navy : pick < 0.75f ? srgb(0.85f, 0.85f, 0.85f) : srgb(0.2f + 0.6f * rnd(), 0.15f + 0.3f * rnd(), 0.1f + 0.3f * rnd());
            static const char* standing[4] = {"coach_m_blue.glb", "coach_m_red.glb", "coach_f_hoodie.glb", "official_m_suit.glb"};
            if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) addProp(b, standing[i % 4], {x, y, floorZ}, 0.6f + 0.8f * rnd());
            else person(x, y, top, dark, 1.65f + 0.2f * rnd(), false);
        }
        // a few along the far side and beside the mat
        for (int i = 0; i < 4; ++i) {   // in front of the boards, facing the track
            static const char* f[4] = {"official_m_suit.glb", "coach_m_red.glb", "coach_f_hoodie.glb", "coach_m_blue.glb"};
            const float x = x0 + 6.f + 7.0f * i + rnd(), y = -6.9f + 0.2f * rnd();
            if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) addProp(b, f[i], {x, y, floorZ}, 3.1416f + 0.3f * (rnd() - 0.5f));
            else person(x, y, i % 2 ? navy : royal, dark, 1.7f, false);
        }
        // judges' table beside the landing mat (blue skirted), five judges
        {
            const float tx0 = x1 - 3.0f, tx1 = x1 + 3.0f, ty = 5.2f;
            b.box({tx0, ty - 0.4f, floorZ}, {tx1, ty + 0.4f, floorZ + 0.66f}, srgb(0.08f, 0.20f, 0.55f));
            b.box({tx0 - 0.05f, ty - 0.45f, floorZ + 0.66f}, {tx1 + 0.05f, ty + 0.45f, floorZ + 0.70f}, srgb(0.9f, 0.9f, 0.92f));
            for (int j = 0; j < 5; ++j) {
                const float x = tx0 + 0.6f + j * 1.2f;
                if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) {
                    addProp(b, j % 2 ? "judge_m_seated.glb" : "judge_f_seated.glb", {x, ty + 0.60f, floorZ}, 0.0f);
                    b.box({x - 0.22f, ty + 0.50f, floorZ}, {x + 0.22f, ty + 0.95f, floorZ + 0.40f}, srgb(0.06f, 0.06f, 0.07f));   // chair seat
                    b.box({x - 0.22f, ty + 0.90f, floorZ + 0.40f}, {x + 0.22f, ty + 0.96f, floorZ + 0.90f}, srgb(0.06f, 0.06f, 0.07f));   // chair back
                } else person(x, ty + 0.85f, j == 2 ? royal : navy, dark, 1.75f, true);
                b.box({x - 0.18f, ty - 0.25f, floorZ + 0.70f}, {x + 0.18f, ty + 0.05f, floorZ + 0.71f}, srgb(0.15f, 0.15f, 0.17f));   // tablet
            }
        }
        // broadcast cameras on tripods
        auto tripod = [&](float x, float y, float h, float yaw) {
            const V3 m = srgb(0.08f, 0.08f, 0.09f);
            for (int k = 0; k < 3; ++k) {
                const float a = yaw + 2.094f * k, fx = x + 0.45f * std::cos(a), fy = y + 0.45f * std::sin(a);
                const float nx = -std::sin(a) * 0.02f, ny = std::cos(a) * 0.02f;
                b.quad({fx - nx, fy - ny, floorZ}, {fx + nx, fy + ny, floorZ}, {x + nx, y + ny, floorZ + h}, {x - nx, y - ny, floorZ + h}, m);
                b.quad({fx + nx, fy + ny, floorZ}, {fx - nx, fy - ny, floorZ}, {x - nx, y - ny, floorZ + h}, {x + nx, y + ny, floorZ + h}, m);
            }
            b.box({x - 0.22f, y - 0.12f, floorZ + h}, {x + 0.22f, y + 0.12f, floorZ + h + 0.26f}, srgb(0.05f, 0.05f, 0.06f));
            b.box({x - 0.32f, y - 0.07f, floorZ + h + 0.06f}, {x - 0.22f, y + 0.07f, floorZ + h + 0.2f}, srgb(0.02f, 0.02f, 0.02f));
        };
        tripod(xm + 2.6f, 2.6f, 1.3f, 0.3f);
        tripod(xm + 2.6f, -2.8f, 1.3f, -0.4f);
        tripod(x1 - 6.0f, -4.6f, 1.4f, 1.0f);   // far side: never between the broadcast camera and the athlete
        tripod(x0 + 1.0f, -4.6f, 1.2f, 2.0f);
        if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) addProp(b, "coach_m_blue.glb", {xm + 3.2f, 2.9f, floorZ}, 2.4f);   // camera operator
        else person(xm + 3.2f, 2.9f, dark, dark, 1.8f, false);
        env_.push_back({b.build(), MatPlain, 0.8f});
    }
    // Lighting rig: rows of fixtures high above the floor (emissive).
    {
        MeshBuilder b;
        const float zt = floorZ + hallH - 1.5f;
        for (float x = hallX0 + 4; x < hallX1 - 4; x += 4.0f)
            for (float y : {-10.f, -4.f, 3.f, 9.f})
                b.quad({x, y + 0.35f, zt}, {x, y - 0.35f, zt}, {x + 0.7f, y - 0.35f, zt}, {x + 0.7f, y + 0.35f, zt}, srgb(1.0f, 0.97f, 0.92f));
        env_.push_back({b.build(), MatEmissive, 1.0f});
    }
}

void Renderer::setFrameUniforms(GLuint p, const Sample& s, const Camera& c, const M4& vp, const M4& lightVP) {
    glUseProgram(p);
    setM4(p, "uVP", vp);
    setM4(p, "uLightVP", lightVP);
    setV3(p, "uEye", c.eye);
    setV3(p, "uKeyDir", keyDir);
    {
        static const char* kf = std::getenv("TUMBLE_KEYFIG");   // test: figure key light scale
        const float k = p == skinProg_ ? (kf ? float(std::atof(kf)) : 0.95f) : 1.f;
        setV3(p, "uKeyCol", V3{3.4f * k, 3.25f * k, 3.0f * k});
    }
    setV3(p, "uFillDir", normalize(V3{-0.3f, 1.0f, 0.3f}));
    {
        const float f = p == skinProg_ ? 0.6f : 1.f;   // less fill on the figure: more form (figure thread's light proposal)
        setV3(p, "uFillCol", V3{0.55f * f, 0.57f * f, 0.62f * f});
    }
    setV3(p, "uRimDir", normalize(V3{0.2f, -1.0f, 0.6f}));
    setV3(p, "uRimCol", V3{1.7f, 1.75f, 1.9f});
    setV3(p, "uSkyCol", V3{0.34f, 0.35f, 0.38f});
    setF(p, "uAmbScale", p == skinProg_ ? ambFig_ : 1.f);
    setV3(p, "uGroundCol", V3{0.10f, 0.11f, 0.15f});
    setV3(p, "uFogCol", V3{0.09f, 0.095f, 0.11f});
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, shadow_.depth);
    setI(p, "uShadow", 0);
    // occluder spheres for contact AO: one per segment at its centre
    float occ[16 * 4];
    for (int i = 0; i < tumble::kNumSeg; ++i) {
        const auto& sg = body_.segments()[i];
        const tumble::Vec3 cpos = s.o[i] + s.R[i] * sg.com;
        static const float rad[16] = {0.14f, 0.12f, 0.15f, 0.10f, 0.05f, 0.04f, 0.04f, 0.05f, 0.04f, 0.04f, 0.08f, 0.055f, 0.045f, 0.08f, 0.055f, 0.045f};
        occ[i * 4 + 0] = float(cpos.x); occ[i * 4 + 1] = float(cpos.y); occ[i * 4 + 2] = float(cpos.z); occ[i * 4 + 3] = rad[i];
    }
    glUniform4fv(glGetUniformLocation(p, "uOcc"), 16, occ);
    setI(p, "uNumOcc", 16);
}

void Renderer::draw(const Sample& s, const Camera& c) {
    // ---- bones from the physics frames
    tumble::Kinematics k;
    k.R = s.R;
    k.origin = s.o;
    // Forearm turn (elbow rot): taken off the forearm bone here and given back
    // in the vertex shader, growing from the elbow to the wrist. Palm down is
    // up to about 200 deg from palm up, so the angle is kept on that side of
    // the full circle.
    float turn[4] = {0, 0, 0, 0};
    for (int side = 0; side < 2; ++side) {
        const int ua = side ? tumble::UpperArmR : tumble::UpperArmL, fa = ua + 1;
        const auto q = tumble_figure::detail::quatOf(s.R[ua].transpose() * s.R[fa]);
        double a = 2 * std::atan2(q.z, q.w);                       // about the forearm's long axis
        const double inward = side ? 1 : -1;                       // sign of palm down
        while (a * inward < -1.2) a += inward * 2 * tumble::kPi;
        while (a * inward > 2 * tumble::kPi - 1.2) a -= inward * 2 * tumble::kPi;
        turn[side] = float(a);
        k.R[fa] = s.R[fa] * tumble::rotZ(-a);
    }
    turn[2] = float(1.0 / tumble::norm(bind_.o[tumble::HandL] - bind_.o[tumble::ForearmL]));
    const auto sk = tumble_figure::skinMatrices(k, bind_);
    // Skin matrices are rigid (rotation + translation): convert each to a unit
    // dual quaternion (real = rotation, dual = 0.5 * t * real).
    float mats[tumble_figure::kNumBones * 16];
    for (int i = 0; i < tumble_figure::kNumBones; ++i) std::memcpy(mats + i * 16, sk[i].data(), 64);
    float bones[tumble_figure::kNumBones * 8];
    for (int i = 0; i < tumble_figure::kNumBones; ++i) {
        const auto& m = sk[i];   // column-major
        tumble::Mat3 R;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) R(r, c) = m[c * 4 + r];
        const auto q = tumble_figure::detail::quatOf(R);
        const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        const double qx = q.x / n, qy = q.y / n, qz = q.z / n, qw = q.w / n;
        const double tx = m[12], ty = m[13], tz = m[14];
        // dual = 0.5 * (t, 0) * q
        const double dx = 0.5 * (tx * qw + ty * qz - tz * qy);
        const double dy = 0.5 * (-tx * qz + ty * qw + tz * qx);
        const double dz = 0.5 * (tx * qy - ty * qx + tz * qw);
        const double dw = -0.5 * (tx * qx + ty * qy + tz * qz);
        const float v[8] = {float(qx), float(qy), float(qz), float(qw), float(dx), float(dy), float(dz), float(dw)};
        std::memcpy(bones + i * 8, v, sizeof v);
    }
    {
        // Align every bone's dual quaternion with its parent's (parents first),
        // walking pelvis -> spine, thorax -> shoulder helper -> upper arm ->
        // elbow helper -> forearm -> hand, pelvis -> hip helper -> thigh -> knee
        // helper -> shank -> foot. Adjacent bones on this chain are < 90 deg apart.
        // 24, 25 = toe_l, toe_r (figure v5+, visual toe bend) under the feet.
        static const int parent[28] = {-1, 0, 1, 2, 16, 18, 5, 17, 19, 8, 20, 22, 11, 21, 23, 14,
                                       2, 2, 4, 7, 0, 0, 10, 13, tumble::FootL, tumble::FootR, tumble::Thorax, tumble::Thorax};
        static const int order[28] = {0, 1, 2, 3, 16, 17, 4, 7, 18, 19, 5, 8, 6, 9, 20, 21, 10, 13, 22, 23, 11, 14, 12, 15, 24, 25, 26, 27};
        static_assert(tumble_figure::kNumBones <= 28, "extend the DQS parent table for the new bones");
        for (int i : order) {
            if (i >= tumble_figure::kNumBones) continue;
            const int p = parent[i];
            if (p < 0) continue;
            const float* a = bones + p * 8;
            float* b = bones + i * 8;
            float full[4];
            if (i == tumble::HandL || i == tumble::HandR) {   // the hand agrees with the fully turned end of its forearm
                const int side = i == tumble::HandR;
                const tumble::Vec3 ax = bind_.R[p].col(2);
                const float h = 0.5f * turn[side], sn = std::sin(h), q[4] = {float(ax.x) * sn, float(ax.y) * sn, float(ax.z) * sn, std::cos(h)};
                full[0] = a[3] * q[0] + q[3] * a[0] + a[1] * q[2] - a[2] * q[1];
                full[1] = a[3] * q[1] + q[3] * a[1] + a[2] * q[0] - a[0] * q[2];
                full[2] = a[3] * q[2] + q[3] * a[2] + a[0] * q[1] - a[1] * q[0];
                full[3] = a[3] * q[3] - a[0] * q[0] - a[1] * q[1] - a[2] * q[2];
                a = full;
            }
            if (i == 16 || i == 17) {
                // The shoulder turns through more than 180 deg (arm from behind the back to past
                // the ears). Compared with the chest, the blend would jump to the other way round
                // as the arm passes vertical; compared with an arm held forward (flexion 1.5,
                // abduction 0.3, turn -0.6 rad, chest to shoulder helper, xyzw) it never does.
                const float m = i == 16 ? 1.f : -1.f;
                const float q[4] = {-0.05143691f * m, -0.36460352f, -0.14696713f * m, 0.91805183f};
                full[0] = a[3] * q[0] + q[3] * a[0] + a[1] * q[2] - a[2] * q[1];
                full[1] = a[3] * q[1] + q[3] * a[1] + a[2] * q[0] - a[0] * q[2];
                full[2] = a[3] * q[2] + q[3] * a[2] + a[0] * q[1] - a[1] * q[0];
                full[3] = a[3] * q[3] - a[0] * q[0] - a[1] * q[1] - a[2] * q[2];
                a = full;
            }
            if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.f)
                for (int k = 0; k < 8; ++k) b[k] = -b[k];
        }
    }

    const float aspect = float(w_) / float(h_);
    const M4 view = lookAt(c.eye, c.at, {0, 0, 1});
    const M4 proj = perspective(c.fovy, aspect, c.znear, 200.f);
    const M4 vp = proj * view;
    // Shadow camera: orthographic box around the athlete along the key light.
    const V3 centre = toV3(s.com);
    const M4 lview = lookAt(centre + keyDir * 8.f, centre, {1, 0, 0});
    const M4 lightVP = ortho(-2.6f, 2.6f, -2.6f, 2.6f, 1.f, 16.f) * lview;
    // hand shapes (figure morph targets): flat and spread as a hand comes
    // down onto the floor and through support, a loose fist in the sprint,
    // relaxed otherwise. Both follow continuous signals, so no easing state.
    float hand[4] = {0, 0, 0, 0};
    {
        auto sm = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return float(t * t * (3 - 2 * t)); };
        const float fl = 1 - sm(0.12, 0.40, s.o[tumble::HandL].z), fr = 1 - sm(0.12, 0.40, s.o[tumble::HandR].z);
        const float run = 0.8f * s.fist;
        hand[0] = fl; hand[1] = fr;
        hand[2] = run * (1 - fl); hand[3] = run * (1 - fr);
        if (std::getenv("TUMBLE_NO_HANDS")) hand[0] = hand[1] = hand[2] = hand[3] = 0;
    }

    shoulderFix_.apply(s.R[tumble::Thorax], s.R[tumble::UpperArmL], s.R[tumble::UpperArmR]);

    // ---- shadow pass
    glBindFramebuffer(GL_FRAMEBUFFER, shadow_.fbo);
    glViewport(0, 0, shadow_.w, shadow_.h);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(shadowSkinProg_);
    const tumble::Vec3 elb[2] = {bind_.o[tumble::ForearmL], bind_.o[tumble::ForearmR]};
    const tumble::Vec3 fax[2] = {bind_.R[tumble::ForearmL].col(2), bind_.R[tumble::ForearmR].col(2)};
    const float elbow[6] = {float(elb[0].x), float(elb[0].y), float(elb[0].z), float(elb[1].x), float(elb[1].y), float(elb[1].z)};
    const float foreAxis[6] = {float(fax[0].x), float(fax[0].y), float(fax[0].z), float(fax[1].x), float(fax[1].y), float(fax[1].z)};
    auto setTurn = [&](GLuint p) {
        glUniform4fv(glGetUniformLocation(p, "uTurn"), 1, turn);
        glUniform3fv(glGetUniformLocation(p, "uElbow"), 2, elbow);
        glUniform3fv(glGetUniformLocation(p, "uForeAxis"), 2, foreAxis);
    };
    setTurn(shadowSkinProg_);
    glUniform4fv(glGetUniformLocation(shadowSkinProg_, "uHand"), 1, hand);
    glUniform4fv(glGetUniformLocation(shadowSkinProg_, "uDQ"), tumble_figure::kNumBones * 2, bones);
    glUniformMatrix4fv(glGetUniformLocation(shadowSkinProg_, "uBones"), tumble_figure::kNumBones, GL_FALSE, mats);
    setF(shadowSkinProg_, "uDQMix", 1.f);   // same shape as the body, forearm turn included
    setM4(shadowSkinProg_, "uLightVP", lightVP);
    for (const auto& part : figure_.parts) {
        glBindVertexArray(part.vao);
        glDrawElements(GL_TRIANGLES, part.count, GL_UNSIGNED_INT, nullptr);
    }

    // ---- main pass (HDR, MSAA)
    glBindFramebuffer(GL_FRAMEBUFFER, hdr_.fbo);
    glViewport(0, 0, w_, h_);
    glClearColor(0.4f, 0.4f, 0.42f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    // environment
    setFrameUniforms(litProg_, s, c, vp, lightVP);
    {
        // contact points pressing into the track / mat
        float press[16 * 4] = {};
        int n = 0;
        for (size_t j = 0; j < s.cp.size() && n < 16; ++j) {
            const float depth = float(-s.cp[j].z);
            if (depth <= 0.f) continue;
            press[n * 4 + 0] = float(s.cp[j].x); press[n * 4 + 1] = float(s.cp[j].y); press[n * 4 + 2] = depth;
            ++n;
        }
        glUniform4fv(glGetUniformLocation(litProg_, "uPress"), 16, press);
        setI(litProg_, "uNumPress", n);
        // foam dish: centre between the feet, depth = engine mat depression
        float dish[4] = {0, 0, 0, 0};
        if (s.sMat > 1e-4f) {
            double sx = 0, sy = 0, ymin = 1e9, ymax = -1e9; int m = 0;
            for (size_t j = 0; j < s.cp.size(); ++j)
                if (s.cp[j].z < 0.02) { sx += s.cp[j].x; sy += s.cp[j].y; ymin = std::min(ymin, s.cp[j].y); ymax = std::max(ymax, s.cp[j].y); ++m; }
            if (m) { dish[0] = float(sx / m); dish[1] = float(sy / m); dish[2] = s.sMat; dish[3] = float(0.5 * (ymax - ymin)); }
        }
        glUniform4fv(glGetUniformLocation(litProg_, "uDish"), 1, dish);
    }
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    for (const auto& p : env_) {
        setI(litProg_, "uMaterial", p.material);
        setF(litProg_, "uRough", p.roughness);
        setI(litProg_, "uDeform", p.material == MatTrack ? 1 : (p.material == MatLanding ? 2 : 0));
        if (p.material == MatWall || p.material == MatEmissive || p.material == MatLED || p.material == MatCurtain || p.material == MatPlain) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
        p.mesh.draw();
    }

    // figure
    setFrameUniforms(skinProg_, s, c, vp, lightVP);
    glUniform4fv(glGetUniformLocation(skinProg_, "uDQ"), tumble_figure::kNumBones * 2, bones);
    glUniform4fv(glGetUniformLocation(skinProg_, "uHand"), 1, hand);
    setTurn(skinProg_);
    glUniformMatrix4fv(glGetUniformLocation(skinProg_, "uBones"), tumble_figure::kNumBones, GL_FALSE, mats);
    for (const auto& part : figure_.parts) {
        int kind = 0;
        if (part.name == "singlet") kind = 1;
        else if (part.name == "shorts") kind = 2;
        else if (part.name == "hair") kind = 3;
        else if (part.name == "eyes") kind = 4;
        setI(skinProg_, "uKind", kind);
        setV3(skinProg_, "uBase", part.base);
        setF(skinProg_, "uRough", part.roughness);
        setF(skinProg_, "uInflate", 0.f);
        {
            const GLuint tex[3] = {part.texBase, part.texNormal, part.texORM};
            const char* sam[3] = {"uTexBase", "uTexNormal", "uTexORM"};
            const char* has[3] = {"uHasBase", "uHasNormal", "uHasORM"};
            for (int u = 0; u < 3; ++u) {
                glActiveTexture(GL_TEXTURE4 + u);
                glBindTexture(GL_TEXTURE_2D, tex[u]);
                setI(skinProg_, sam[u], 4 + u);
                setI(skinProg_, has[u], tex[u] != 0);
            }
            glActiveTexture(GL_TEXTURE0);
            static const char* ns = std::getenv("TUMBLE_NMAP_SCALE");   // test: scale normal maps
            setF(skinProg_, "uNormalScale", part.normalScale * (ns ? float(std::atof(ns)) : 1.f));
            setF(skinProg_, "uAOStrength", part.aoStrength);
            setF(skinProg_, "uAlphaCutoff", part.alphaCutoff);
        }
        {
            static const char* env = std::getenv("TUMBLE_DQ");   // test override: "body,clothes" mix
            float mb = 1.f, mc = 1.f;   // dual quaternion skinning everywhere (TUMBLE_DQ=0,0 for linear blend)
            if (env) std::sscanf(env, "%f,%f", &mb, &mc);
            setF(skinProg_, "uDQMix", kind == 0 || kind == 4 ? mb : mc);
        }
        if (part.doubleSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
        glBindVertexArray(part.vao);
        glDrawElements(GL_TRIANGLES, part.count, GL_UNSIGNED_INT, nullptr);
    }

    // ---- resolve + tonemap
    glBindFramebuffer(GL_READ_FRAMEBUFFER, hdr_.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_.fbo);
    glBlitFramebuffer(0, 0, w_, h_, 0, 0, w_, h_, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, w_, h_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(postProg_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, resolve_.color);
    setI(postProg_, "uTex", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, resolve_.depth);
    setI(postProg_, "uDepth", 1);
    setF(postProg_, "uFocus", length(toV3(s.com) - c.eye));
    glUniform2f(glGetUniformLocation(postProg_, "uNearFar"), c.znear, 200.f);
    setF(postProg_, "uMaxCoc", std::getenv("NO_DOF") ? 0.f : h_ / 110.f);
    static const float expo = std::getenv("TUMBLE_EXPOSURE") ? float(std::atof(std::getenv("TUMBLE_EXPOSURE"))) : 0.9f;
    setF(postProg_, "uExposure", expo);
    glBindVertexArray(fsVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

std::vector<unsigned char> Renderer::readPixels() const {
    std::vector<unsigned char> px(size_t(w_) * h_ * 3);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w_, h_, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    return px;
}
