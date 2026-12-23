// GLSL sources of the renderer (one place, so the hall and crowd share the lighting).
#include "shaders.hpp"

// ---------------------------------------------------------------- shaders
extern const char* const kCommon = R"GLSL(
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
uniform vec3 uFogCol;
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

// One call for things in the hall (people, props): all the lights, the hall's
// shadows and the haze. P in the world, linear albedo, returns HDR colour.
vec3 hallLight(vec3 P, vec3 N, vec3 albedo, float rough, float ao) {
    float sh = mix(0.45, 1.0, 1.0 - smoothstep(3.5, 9.0, abs(P.y)));
    vec3 col = shade(P, N, albedo, rough, 0.04, 0.15, vec3(1.0), sh, ao, 0.0);
    return mix(col, uFogCol, 1.0 - exp(-length(uEye - P) * 0.03));
}
)GLSL";

extern const char* const kLitVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec3 aCol;
layout(location = 5) in vec2 aUV;
uniform mat4 uVP;
uniform mat4 uLightVP;
uniform vec3 uHallOff;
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
    p += uHallOff;
    vPos = p; vNrm = n; vCol = aCol; vUV = aUV;
    vDent = (uDeform == 2) ? p.z - aPos.z : 0.0;
    vDentC = uDish.xy;
    vLight = uLightVP * vec4(p, 1.0);
    gl_Position = uVP * vec4(p, 1.0);
}
)GLSL";

extern const char* const kLitFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol; in vec2 vUV; in vec4 vLight;
in float vDent; in vec2 vDentC;
uniform int uMaterial;
uniform float uRough;
uniform sampler2D uTex;
uniform float uEmissive;
out vec4 fragColor;
void main() {
    vec3 N = normalize(vNrm);
    if (!gl_FrontFacing) N = -N;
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
    } else if (uMaterial == 11) {                 // textured (print, screens)
        vec4 t = texture(uTex, vUV);
        if (t.a < 0.5) discard;
        albedo = t.rgb * vCol * (1.0 - uEmissive);
        emit = t.rgb * vCol * uEmissive;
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

extern const char* const kSkinVS = R"GLSL(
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

extern const char* const kSkinFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol; in vec4 vLight;
in vec2 vUV; in vec4 vTan;
uniform vec3 uBase;
uniform float uRough;
uniform int uKind;          // 0 skin, 1 singlet (lycra), 2 shorts, 3 hair, 4 eyes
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

extern const char* const kShadowSkinVS = R"GLSL(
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
extern const char* const kShadowFS = R"GLSL(
void main() {}
)GLSL";

extern const char* const kPostVS = R"GLSL(
out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
extern const char* const kPostFS = R"GLSL(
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
