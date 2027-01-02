// GLSL sources of the renderer (one place, so the hall and crowd share the lighting).
#include "shaders.hpp"

// ---------------------------------------------------------------- shaders
extern const char* const kCommon = R"GLSL(
uniform vec3 uEye;
// Three groups of arena lights, each with its own soft shadow of the athlete.
uniform vec3 uLDir[3];     // towards the light
uniform vec3 uLCol[3];
uniform mat4 uLVP[3];      // world to the light's shadow map
uniform sampler2DArray uShadowRaw;         // depths, to find how far off the caster is
uniform sampler2DArrayShadow uShadowCmp;   // the same maps, compared
uniform float uShadowSpan; // width of a shadow map (m)
uniform float uShadowRange;// depth of a shadow map (m)
uniform int uShadowTaps;
uniform vec3 uBody;        // centre of mass
uniform mat4 uHallVP;      // shadow map of the still hall from straight above
uniform sampler2DShadow uHallShadow;
uniform vec3 uSH[9];       // light arriving from the hall itself (its boards, stage, floor)
uniform samplerCube uEnv;  // the hall seen from the track, blurrier in each mip level
uniform float uEnvMips;
uniform vec3 uEnvAt;       // where that picture was taken,
uniform vec3 uRoomLo, uRoomHi;   // and the walls of the hall: things are mirrored where they are
// Sun through the windows of one long wall (only some venues; uSunCol 0 = none). It never reaches the track.
uniform vec3 uSunDir, uSunCol;
uniform vec4 uSunRow;      // windows along x: first edge, pitch, width, pane width
uniform vec4 uSunWall;     // y of the wall, z from, z to, how many windows
uniform mat4 uSunVP;
uniform sampler2DShadow uSunShadow;
uniform sampler2D uNoise;  // tiling: r fibres, g clouds, b weave, a coarse clouds
uniform vec3 uFogCol;
uniform float uFog;        // haze per metre
uniform vec4 uOcc[16];     // occluder spheres (centre, radius) for contact shade under the athlete
uniform int uNumOcc;
uniform float uSkinShade;  // 1 on the athlete: his own shadow never goes black

const float PI = 3.14159265;
const vec2 kDisc[16] = vec2[16](vec2(-0.942,-0.399),vec2(0.946,-0.769),vec2(-0.094,-0.929),vec2(0.345,0.294),
    vec2(-0.916,0.458),vec2(-0.815,-0.879),vec2(-0.383,0.277),vec2(0.975,0.756),vec2(0.443,-0.975),vec2(0.537,-0.474),
    vec2(-0.265,-0.419),vec2(0.792,0.191),vec2(-0.242,0.997),vec2(-0.814,0.914),vec2(0.200,0.786),vec2(0.143,-0.141));

// Mean over the 2x2 pixel block that the GPU shades together: takes the grain out of soft shadows.
vec3 quadMean(vec3 v) {
    vec2 s = mod(floor(gl_FragCoord.xy), 2.0) - 0.5;
    vec3 m = v - dFdx(v) * s.x;
    m -= dFdy(m) * s.y;
    return clamp(m, 0.0, 1.0);
}

// Soft shadow that is sharp where the body touches and wide where it is high up
// (percentage-closer soft shadows with a small search).
float bodyShadow(int k, vec3 P, vec3 N) {
    // Only near the line from the athlete along the light is there any shadow.
    vec3 c = P - uBody;
    vec3 off = c - uLDir[k] * dot(c, uLDir[k]);
    if (dot(off, off) > 2.6 || dot(N, uLDir[k]) <= 0.0) return 1.0;
    vec4 lp = uLVP[k] * vec4(P + N * 0.012, 1.0);
    vec3 p = lp.xyz * 0.5 + 0.5;
    if (p.z > 1.0 || any(lessThan(p.xy, vec2(0.0))) || any(greaterThan(p.xy, vec2(1.0)))) return 1.0;
    float bias = 0.012 / uShadowRange;
    // how far off is the caster: a fixed pattern, a tight ring first so that the
    // touching foot is never missed, then a wide one
    float found = 0.0, sum = 0.0;
    for (int i = 0; i < 10; ++i) {
        float d = texture(uShadowRaw, vec3(p.xy + kDisc[i] * (i < 4 ? 0.035 : 0.22) / uShadowSpan, float(k))).r;
        if (d < p.z - bias) { sum += d; found += 1.0; }
    }
    if (found < 0.5) return 1.0;
    float gap = (p.z - sum / found) * uShadowRange;                       // metres to the caster
    float r = clamp(gap * 0.075, 0.016 + 0.014 * uSkinShade, 0.2);        // arena lights are wide
    // the pattern turns from pixel to pixel only where the shadow is wide and soft
    // (a quarter turn between the four pixels of a 2x2 block, so that quadMean() gets four times the taps)
    float wide = (1.0 - uSkinShade) * smoothstep(0.03, 0.12, r);
    vec2 in4 = mod(floor(gl_FragCoord.xy), 2.0);
    float ang = wide * 1.5708 * (in4.x + 2.0 * in4.y);
    mat2 rot = mat2(cos(ang), sin(ang), -sin(ang), cos(ang));
    r /= uShadowSpan;
    float s = 0.0;
    for (int i = 0; i < uShadowTaps; ++i)
        s += texture(uShadowCmp, vec4(p.xy + rot * kDisc[i] * r, float(k), p.z - bias));
    return s / float(uShadowTaps);
}

float hallShadow(vec3 P) {
    vec3 p = (uHallVP * vec4(P, 1.0)).xyz * 0.5 + 0.5;
    if (any(lessThan(p, vec3(0.0))) || any(greaterThan(p, vec3(1.0)))) return 1.0;
    vec2 t = 1.0 / vec2(textureSize(uHallShadow, 0));
    float s = 0.0;
    for (int i = 0; i < 4; ++i) s += texture(uHallShadow, vec3(p.xy + (vec2(i & 1, i >> 1) - 0.5) * t * 5.0, p.z - 0.0022));
    return mix(0.35, 1.0, s * 0.25);
}

float sphereAO(vec3 P, vec3 N) {
    vec3 c = uOcc[0].xyz - P;
    if (dot(c, c) > 7.0) return 1.0;
    float ao = 1.0;
    for (int i = 0; i < uNumOcc; ++i) {
        vec3 d = uOcc[i].xyz - P;
        float l = length(d);
        float r = uOcc[i].w;
        float occ = clamp(dot(N, d / l), 0.0, 1.0) * (r * r) / (l * l);
        ao *= 1.0 - clamp(occ * 1.1, 0.0, 0.85);
    }
    return ao;
}

// The lamps are aimed at the floor of the competition; the stands stay dim.
// (x, y: where the full light ends and where it is down to z)
uniform vec3 uPoolSide;    // across the hall
uniform vec3 uPoolUp;      // upwards
float pool(vec3 P) { return mix(uPoolSide.z, 1.0, 1.0 - smoothstep(uPoolSide.x, uPoolSide.y, abs(P.y))) * mix(uPoolUp.z, 1.0, 1.0 - smoothstep(uPoolUp.x, uPoolUp.y, P.z)); }

float D_GGX(float NoH, float a) { float a2 = a * a; float d = NoH * NoH * (a2 - 1.0) + 1.0; return a2 / (PI * d * d); }
float V_SmithGGX(float NoV, float NoL, float a) {
    float k = a * 0.5;
    return 0.25 / ((NoV * (1.0 - k) + k) * (NoL * (1.0 - k) + k));
}
vec3 hallDiffuse(vec3 n) {
    return max(uSH[0] + uSH[1] * n.y + uSH[2] * n.z + uSH[3] * n.x + uSH[4] * (n.x * n.y) + uSH[5] * (n.y * n.z)
        + uSH[6] * (3.0 * n.z * n.z - 1.0) + uSH[7] * (n.x * n.z) + uSH[8] * (n.x * n.x - n.y * n.y), vec3(0.0));
}

// How much sun gets in at P: follow it back to the wall and see if there is glass.
float sunAt(vec3 P) {
    if (uSunCol.r <= 0.0) return 0.0;
    float t = (uSunWall.x - P.y) / uSunDir.y;
    vec3 q = P + uSunDir * t;
    float u = q.x - uSunRow.x, s = 0.01 + 0.006 * t;              // the sun is half a degree wide: softer further off
    if (t <= 0.0 || u < 0.0 || u > uSunRow.y * uSunWall.w || q.z < uSunWall.y - s || q.z > uSunWall.z + s) return 0.0;
    float a = mod(u, uSunRow.y), b = abs(mod(a + 0.5 * uSunRow.w, uSunRow.w) - 0.5 * uSunRow.w);
    float bar = abs(q.z - mix(uSunWall.y, uSunWall.z, 0.62) - 0.03);
    float k = smoothstep(-s, s, a) * (1.0 - smoothstep(-s, s, a - uSunRow.z))
            * smoothstep(-s, s, q.z - uSunWall.y) * (1.0 - smoothstep(-s, s, q.z - uSunWall.z))
            * (0.25 + 0.75 * smoothstep(0.035 - s, 0.035 + s, b)) * (0.25 + 0.75 * smoothstep(0.03 - s, 0.03 + s, bar));
    if (k <= 0.0) return 0.0;
    vec3 p = (uSunVP * vec4(P, 1.0)).xyz * 0.5 + 0.5;
    vec2 e = 1.0 / vec2(textureSize(uSunShadow, 0));
    float lit = 0.0;
    for (int i = 0; i < 4; ++i) lit += texture(uSunShadow, vec3(p.xy + (vec2(i & 1, i >> 1) - 0.5) * e * vec2(1.5, 4.0), p.z - 0.0015));
    return k * lit * 0.25;
}
vec3 sunLight(vec3 P, vec3 N) { float nl = dot(N, uSunDir); return nl > 0.0 ? uSunCol * (nl * sunAt(P)) : vec3(0.0); }

// From P along R to the walls, as seen from where the picture of the hall was taken.
vec3 mirrored(vec3 P, vec3 R) {
    R += 1e-5;
    vec3 t = max((uRoomLo - P) / R, (uRoomHi - P) / R);
    return P - uEnvAt + R * max(min(t.x, min(t.y, t.z)), 0.0);
}

float gMirror = 1.0;       // share of the mirrored hall that reaches this point

// wrap > 0 softens the terminator (skin, cloth); sss tints the wrapped part.
// sh: how much of each light group arrives.
vec3 shade(vec3 P, vec3 N, vec3 albedo, float rough, float f0, float wrap, vec3 sss, vec3 sh, float ao, float sheen) {
    vec3 V = normalize(uEye - P);
    float NoV = clamp(dot(N, V), 1e-3, 1.0);      // (rounding makes it a little more than 1, and pow() of less than 0 is no number)
    float a = max(rough * rough, 0.02);
    vec3 col = vec3(0.0);
    bool shiny = rough < 0.86;            // carpet and paint have no highlight worth its price
    float graze = sheen * pow(1.0 - NoV, 4.0);
    for (int k = 0; k < 3; ++k) {
        vec3 L = uLDir[k];
        float nl = dot(N, L), plain = max(nl, 0.0);
        float wrapped = max((nl + wrap) / (1.0 + wrap), 0.0);
        float spec = 0.0;
        if (shiny && plain > 0.0) {
            vec3 H = normalize(L + V);
            float NoH = clamp(dot(N, H), 0.0, 1.0);
            float F = f0 + (1.0 - f0) * pow(1.0 - clamp(dot(H, V), 0.0, 1.0), 5.0);
            spec = D_GGX(NoH, a) * V_SmithGGX(NoV, max(plain, 1e-3), a) * F * plain;
        }
        // light that goes under the skin comes out red at the edge of a shadow
        vec3 s = mix(vec3(sh[k]), pow(vec3(sh[k]), vec3(0.75, 1.0, 1.05)), uSkinShade);
        col += uLCol[k] * s * (albedo * (plain + (wrapped - plain) * sss) + spec * PI + graze * plain * albedo * 2.0);
    }
    // light from the hall: soft from everywhere, and mirrored
    float aoS = clamp(pow(NoV + ao, exp2(-16.0 * rough - 1.0)) - 1.0 + ao, 0.0, 1.0);
    col += albedo * hallDiffuse(N) * ao;
    if (!shiny) return col;
    vec3 R = reflect(-V, N);
    vec3 env = textureLod(uEnv, mirrored(P, R), sqrt(rough) * uEnvMips).rgb;
    vec4 kr = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    vec2 ab = vec2(-1.04, 1.04) * (min(kr.x * kr.x, exp2(-9.28 * NoV)) * kr.x + kr.y) + kr.zw;
    col += env * max(f0 * ab.x + ab.y, 0.0) * aoS * gMirror;
    return col;
}

vec3 haze(vec3 col, vec3 P) { return mix(col, uFogCol, 1.0 - exp(-length(uEye - P) * uFog)); }

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }

// One call for things in the hall (people, props): all the lights, the hall's
// shadows and the haze. P in the world, linear albedo, returns HDR colour.
vec3 hallLight(vec3 P, vec3 N, vec3 albedo, float rough, float ao) {
    float dim = pool(P);
    ao *= 0.35 + 0.65 * dim;
    if (rough > 0.8) {            // cloth, thousands of people: no mirror, that nobody could see
        vec3 e = hallDiffuse(N) * ao;
        for (int k = 0; k < 3; ++k) e += uLCol[k] * (dim * max((dot(N, uLDir[k]) + 0.15) / 1.15, 0.0));
        e += sunLight(P, N);
        return haze(albedo * e, P);
    }
    return haze(shade(P, N, albedo, rough, 0.04, 0.15, vec3(1.0), vec3(dim), ao, 0.0) + albedo * sunLight(P, N), P);
}
)GLSL";

extern const char* const kLitVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec3 aCol;
layout(location = 5) in vec2 aUV;
uniform mat4 uVP;
uniform vec3 uHallOff;
uniform int uAir;           // the track is an air track: gives over a slightly wider patch, its edges hardly
uniform int uDeform;        // 0 none, 1 track (wide, stiff), 2 landing mat (soft foam), 3 sides of the air track
uniform vec4 uPress[32];    // contact point x, y, depth (m, > 0 = pressed in), unused
uniform int uNumPress;
uniform vec4 uGive;         // equipment (uDeform 4, 5 = soft mat, 6 = its sides): gives from x to x, +- y, over this distance round him
uniform float uRim;         // ... and is held at its edge: gives fully only this far in
uniform vec4 uDish;         // landing mat: foam dish under the feet: centre x, y, depth (engine sMat), feet half-spread (a setup's soft mat: where he is in it, how deep)
out vec3 vPos; out vec3 vNrm; out vec3 vCol; out vec2 vUV;
out float vDent; out vec2 vDentC;

// The soft mat of a setup, as on film: a narrow hollow round his legs in a wide bowl, folds
// running into it, and the far ends curl up while he is deep in it.
float softMat(vec2 p) {
    if (uDish.z <= 0.0) return 0.0;
    vec2 q = p - uDish.xy;
    float r = length(q), u = min(r / 1.6, 1.0), a = atan(q.y, q.x);
    float bowl = 0.25 * uDish.z * (1.0 - u * u) * (1.0 - u * u);
    float fold = 0.6 * sin(a * 7.0 + 1.3) + 0.4 * sin(a * 11.0 + 4.0 * r);
    float d = bowl * (1.0 + 0.22 * fold * smoothstep(0.25, 0.6, r));
    for (int i = 0; i < uNumPress; ++i)
        d = max(d, mix(d, uPress[i].z, 1.0 - smoothstep(0.07, 0.36 + 0.05 * fold, length(p - uPress[i].xy))));
    return d - 0.45 * max(0.0, uDish.z - 0.16) * smoothstep(1.4, 3.2, r);
}

float depthAt(vec2 p) {
    if (uDeform > 4) return softMat(p);
    if (uDeform > 3) {
        float d = 0.0;
        for (int i = 0; i < uNumPress; ++i) {
            if (uPress[i].x < uGive.x - 0.05 || uPress[i].x > uGive.y + 0.05) continue;
            d = max(d, uPress[i].z * (1.0 - smoothstep(0.08, uGive.w, length(p - uPress[i].xy))));
        }
        float in_ = min(min(p.x - uGive.x, uGive.y - p.x), uGive.z - abs(p.y));
        return uRim > 0.0 ? d * smoothstep(0.0, uRim, in_) : d;
    }
    float core = uDeform != 2 ? 0.10 : 0.07;     // flat under the sole/hand
    float rad  = uDeform != 2 ? (uAir == 1 ? 0.75 : 0.65) : 0.38;     // rods spread the load; foam dishes locally
    float d = 0.0;
    for (int i = 0; i < uNumPress; ++i) {
        vec2 q = p - uPress[i].xy;
        if (uDeform != 2 && uAir == 1) q.y *= 0.8;
        float r = length(q);
        float f = 1.0 - smoothstep(core, rad, r);
        d = max(d, uPress[i].z * f);
    }
    if (uDeform != 2 && uAir == 1) d *= 1.0 - 0.25 * smoothstep(0.6, 1.0, abs(p.y));   // the sides hold the edge up a little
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
    bool top = (uDeform < 3 && uDeform > 0 && aNrm.z > 0.5 && abs(aPos.z) < 1e-3) || uDeform == 4 || uDeform == 5;
    bool side = uDeform == 3 || uDeform == 6;
    if (top || side) {
        // Here and, for the slope, on four sides. One call in a loop: written out, all the copies of
        // depthAt() take software renderers many minutes to compile.
        const float e = 0.02;
        vec2 at = uDeform == 3 ? vec2(p.x, clamp(p.y, -1.0, 1.0)) : p.xy;
        float h[5];
        int points = top ? 5 : 1;
        for (int k = 0; k < points; ++k) {
            vec2 o = k == 1 ? vec2(e, 0) : k == 2 ? vec2(-e, 0) : k == 3 ? vec2(0, e) : k == 4 ? vec2(0, -e) : vec2(0);
            h[k] = depthAt(at + o);
        }
        p.z -= top ? h[0] : aUV.y * h[0];
        if (top) {
            vec2 slope = vec2(h[1] - h[2], h[3] - h[4]) / (2.0 * e);
            n = normalize(uDeform < 3 ? vec3(slope, 1.0) : n + n.z * vec3(slope, 0.0));
        }
    }
    p += uHallOff;
    vPos = p; vNrm = n; vCol = aCol; vUV = aUV;
    vDent = (uDeform == 2 || uDeform > 3) ? p.z - aPos.z : 0.0;
    vDentC = uDish.xy;
    gl_Position = uVP * vec4(p, 1.0);
}
)GLSL";

extern const char* const kLitFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol; in vec2 vUV;
in float vDent; in vec2 vDentC;
uniform int uMaterial;
uniform float uRough;
uniform sampler2D uTex;
uniform float uEmissive;
uniform float uTrackLen;
uniform vec2 uMatSize;       // landing mat: length, width
uniform int uAir;
uniform float uGlow;         // the piece the player is changing
uniform int uProbe;          // taking the picture of the hall for its own light: no shadows, no mirror
out vec4 fragColor;
// line of half-width w at distance d, antialiased at any size
float line(float d, float w) { float f = max(fwidth(d), 1e-4); return clamp((w - abs(d)) / f + 0.5, 0.0, 1.0) * min(1.0, 2.0 * w / f + 0.3); }
vec3 bump(vec3 N, vec2 uv, float k) {      // small waves from the noise clouds (flat surfaces, z up)
    vec2 e = vec2(1.0 / 512.0, 0.0);
    float h = texture(uNoise, uv).a;
    vec2 g = vec2(texture(uNoise, uv + e.xy).a - h, texture(uNoise, uv + e.yx).a - h);
    return normalize(N - vec3(g * k, 0.0));
}
// uWear, painted once by makeWearTexture: rg how a slack cover tips at its creases, b their depth, a rubs and scuffs.
uniform sampler2D uWear;
uniform sampler2D uHallSoft;    // mean of exp(-height) of what stands round a point, seen from above (Renderer::softenHallShadow)
// Less of the hall's light gets in close to things that stand there.
float softShade(vec3 P, vec3 N) {
    vec3 p = (uHallVP * vec4(P + vec3(N.xy * 0.3, 0.0), 1.0)).xyz * 0.5 + 0.5;
    if (any(lessThan(p.xy, vec2(0.0))) || any(greaterThan(p.xy, vec2(1.0)))) return 1.0;
    return clamp(texture(uHallSoft, p.xy).r * exp(SOFT_RATE * SOFT_RANGE * (1.0 - p.z)) * 1.04, 0.0, 1.0);
}
// ... and in the corners of the hall.
float cornerShade(vec3 P, vec3 N) {
    vec3 d = abs(min(P - uRoomLo, uRoomHi - P)), w = 1.0 - abs(N);
    vec3 k = 1.0 - w * vec3(0.50, 0.50, 0.55) * exp(-d / vec3(1.4, 1.4, 0.6));
    return k.x * k.y * k.z;
}
void main() {
    vec3 N = normalize(vNrm);
    if (!gl_FrontFacing) N = -N;
    vec3 albedo = vCol;
    float rough = uRough, f0 = 0.04, sheen = 0.0;
    vec3 emit = vec3(0.0);
    vec2 p = vPos.xy;
    if (uMaterial == 1 && N.z > 0.5 && uAir == 1) {   // air track: smooth vinyl, tight as a drum
        float u = vUV.x, y = p.y;
        vec4 wide = texture(uNoise, p * vec2(0.11, 0.31)), fine = texture(uNoise, p * 2.3);
        if (u < 0.0) {                            // carpet runner in front of it
            albedo = vec3(0.10, 0.11, 0.14) * (0.72 + 0.56 * fine.r) * (0.82 + 0.36 * wide.g);
            rough = 0.9; sheen = 0.12;
        } else {
            albedo = vec3(0.050, 0.33, 0.62) * (0.95 + 0.08 * wide.g);
            vec3 white = vec3(0.80, 0.82, 0.84);
            float edge = smoothstep(-0.004, 0.004, abs(y) - 0.86);
            albedo = mix(albedo, white, edge);
            float marks = max(line(y, 0.025), line(fract(u) - 0.5, 0.018) * step(abs(y), 0.12));   // middle line, a tick every metre
            marks = max(marks, line(u - 0.06, 0.06) * step(abs(y), 0.86));                         // start line
            albedo = mix(albedo, white, marks);
            // thousands of threads hold top and bottom together: a fine quilting
            vec2 q = fract(p * 12.0) - 0.5;
            float far = clamp(1.0 - 14.0 * fwidth(p.x), 0.0, 1.0);
            N = normalize(N + vec3(q * 0.05 * far, 0.0));
            N = bump(N, p * vec2(0.23, 0.35), 5.0);
            rough = 0.38; f0 = 0.04;
        }
    } else if (uMaterial == 1 && N.z > 0.5) {     // rod floor track, as at the 2025 Worlds
        float u = vUV.x, y = p.y;                 // u: metres from the start of the track
        vec4 fine = texture(uNoise, p * vec2(2.3, 2.3)), wide = texture(uNoise, p * vec2(0.11, 0.31));
        float felt = 0.72 + 0.56 * fine.r, wear = 0.82 + 0.36 * wide.g;
        vec3 red = vec3(0.60, 0.100, 0.030);
        vec3 white = vec3(0.80, 0.74, 0.62);
        if (u < 0.0) {                            // run-up strip: its own blue, so the start of the track is plain to see
            vec3 blue = mix(vec3(0.075, 0.24, 0.56), vec3(0.03, 0.09, 0.30), smoothstep(-0.004, 0.004, abs(y) - 0.67));
            albedo = blue * felt * wear;
        } else {
            albedo = red * felt * wear;
            // rubbed paler down the middle, where every pass runs
            albedo = mix(albedo, albedo * vec3(1.12, 1.35, 1.5), 0.35 * exp(-y * y * 9.0) * wide.g);
            // used by hundreds of feet: pale rubs, and dirt along the way
            albedo = mix(albedo, albedo * 0.72 + vec3(0.075, 0.050, 0.042), 0.75 * texture(uWear, p * 0.1).a);
            albedo *= 1.0 - 0.20 * smoothstep(0.50, 0.70, wide.a);
            float edge = smoothstep(-0.004, 0.004, abs(y) - 0.93);
            albedo = mix(albedo, vec3(0.42, 0.035, 0.028) * felt, edge);
            float marks = max(line(abs(y) - 0.70, 0.025), line(y, 0.022));
            // short double bars across the middle line near the mat, as on the real one
            float e = uTrackLen - u;
            marks = max(marks, max(line(e - 0.55, 0.02) * step(abs(y), 0.42), line(e - 0.80, 0.02) * step(abs(y), 0.24)));
            // small cross marks every 5 m
            marks = max(marks, line(fract(u / 5.0 + 0.5) * 5.0 - 2.5, 0.02) * step(abs(y), 0.12));
            albedo = mix(albedo, white * (0.85 + 0.2 * fine.r), marks * (0.86 + 0.14 * fine.r));
            // carpet rolls meet: a thin dark joint every 3 m
            albedo *= 1.0 - 0.30 * line(fract(u / 3.0) * 3.0 - 1.5, 0.005);
        }
        // the rolls never lie quite flat: a soft swell at every joint
        float roll = fract(u / 3.0) * 3.0 - 1.5;
        N = normalize(N + vec3(-roll * 0.9 * exp(-roll * roll * 45.0), 0.0, 0.0));
        albedo = mix(albedo, white * 1.1, line(u - 0.05, 0.05) * step(abs(y), 0.93));   // start line
        N = bump(N, p * vec2(0.23, 0.35), 7.0);
        N = bump(N, p * 1.7, 0.6);
        rough = 0.75; f0 = 0.03; sheen = 0.12;
    } else if (uMaterial == 2 && N.z > 0.5) {     // landing mat: soft cream vinyl
        vec4 wide = texture(uNoise, p * 0.17);
        albedo = vec3(0.80, 0.735, 0.50) * (0.95 + 0.08 * wide.g + 0.03 * texture(uNoise, p * 3.0).r);
        vec2 q = vUV;                              // mat-local coordinates (x along, y across)
        albedo *= 1.0 - 0.18 * line(q.x - 3.0, 0.006);
        N = bump(N, p * vec2(0.29, 0.21), 14.0);    // the cover never lies quite flat
        // pulled into long creases from where everybody lands, and across its corners
        vec2 c = q - vec2(2.6, 0.0);
        float far = length(c), way = atan(c.y, c.x);
        float fan = smoothstep(0.35, 0.9, far) * (1.0 - smoothstep(1.6, 3.6, far));
        vec2 round = vec2(-c.y, c.x) / max(far, 0.1);
        // the turn is taken from the steps of c, as the angle jumps behind him
        vec4 star = textureGrad(uWear, vec2(way / 6.2832, far * 0.05), vec2(dot(round, dFdx(c)) / max(far, 0.1) / 6.2832, dFdx(far) * 0.05),
                                vec2(dot(round, dFdy(c)) / max(far, 0.1) / 6.2832, dFdy(far) * 0.05));
        vec4 worn = texture(uWear, p * vec2(0.08, 0.05) + 0.3);
        float slope = (star.r * 2.0 - 1.0) * fan;
        N = normalize(N + vec3(round * slope * 0.22 + (worn.rg * 2.0 - 1.0) * 0.12, 0.0));
        // one side of a crease faces the hall, the other the dark: more than the lamps from above show
        albedo *= (0.94 - 0.13 * star.b * fan + 0.10 * slope - 0.05 * worn.b) * (1.0 - 0.10 * worn.a);
        // seam a hand's breadth inside the edge, with its stitches
        float rim = min(min(q.x, uMatSize.x - q.x), 0.5 * uMatSize.y - abs(q.y)) - 0.09;
        float along = abs(q.y) > 0.5 * uMatSize.y - 0.12 ? q.x : q.y;
        albedo *= 1.0 - 0.22 * line(rim, 0.002) - 0.12 * line(rim - 0.012, 0.0015) * step(0.35, fract(along * 90.0));
        // Pressed-in cover: shallow creases radiating from the feet, darker in the bowl.
        float dent = clamp(-vDent / 0.04, 0.0, 1.0);
        if (dent > 0.0) {
            vec2 rq = p - vDentC;
            float a = atan(rq.y, rq.x);
            float w = sin(a * 9.0 + 5.0 * texture(uNoise, rq * 0.35).g) * 0.5 + 0.5;
            float ring = smoothstep(0.06, 0.2, length(rq)) * (1.0 - smoothstep(0.45, 0.95, length(rq)));
            albedo *= 1.0 - 0.10 * dent - 0.10 * smoothstep(0.55, 0.95, w) * dent * ring;
            N = normalize(N + vec3(vec2(-sin(a), cos(a)) * (w - 0.5) * 0.45 * dent * ring, 0.0));
        }
        rough = 0.42;
    } else if (uMaterial == 3 && uRough < 0.5) {  // gym floor: sports vinyl, welded every two metres
        vec4 fine = texture(uNoise, p * 2.7), wide = texture(uNoise, p * 0.06);
        albedo *= (0.93 + 0.14 * fine.r) * (0.86 + 0.28 * wide.g);
        vec4 worn = texture(uWear, p * 0.07);
        albedo *= 1.0 - 0.05 * worn.a;
        albedo *= 1.0 - 0.25 * line((fract(p.y / 2.0 + 0.5) - 0.5) * 2.0, 0.004);
        rough = uRough + 0.06 * worn.a + 0.16 * (wide.g - 0.5);       // feet have taken the shine off in places
        N = bump(N, p * 0.12, 0.8);
    } else if (uMaterial == 3) {                  // arena floor: competition carpet
        vec4 fine = texture(uNoise, p * 1.9), wide = texture(uNoise, p * 0.045);
        albedo *= 0.74 * (0.70 + 0.60 * fine.r) * (0.80 + 0.40 * wide.g);
        // laid in rolls two metres wide: the pile leans the other way on every second one
        float lane = p.y / 2.0 + 0.5, odd = step(0.5, fract(lane * 0.5));
        albedo *= (0.975 + 0.05 * odd) * (1.0 - 0.22 * line((fract(lane + 0.5) - 0.5) * 2.0, 0.004));
        rough = uRough; sheen = 0.15;
    } else if (uMaterial == 4) {                  // walls: painted panels
        albedo *= 0.9 + 0.15 * texture(uNoise, vUV * 0.2).g;
        rough = 0.9;
    } else if (uMaterial == 5) {                  // light panels / windows
        emit = vCol * 9.0;
        albedo = vec3(0.0);
    } else if (uMaterial == 6) {                  // foam mats in vinyl covers
        albedo *= 0.95 + 0.09 * texture(uNoise, p * 0.4 + vPos.z).g;
        if (N.z > 0.5) {
            N = bump(N, p * vec2(0.37, 0.31), 7.0);
            vec4 worn = texture(uWear, p * 0.1);
            N = normalize(N + vec3((worn.rg * 2.0 - 1.0) * 0.05, 0.0));
            albedo = mix(albedo, albedo * 0.8 + 0.055, 0.14 * worn.a);      // chalk and rubbed vinyl
        }
        rough = 0.45;
        float seam = smoothstep(0.15, 0.45, N.z) * (1.0 - smoothstep(0.80, 0.98, N.z));      // the rounded edges meet in a dark joint
        albedo *= 1.0 - 0.55 * seam;
        rough = mix(rough, 0.9, smoothstep(0.1, 0.5, seam));
    } else if (uMaterial == 11) {                 // textured (print, screens)
        vec4 t = texture(uTex, vUV);
        albedo = t.rgb * vCol * (1.0 - uEmissive);
        emit = t.rgb * vCol * uEmissive;
    } else if (uMaterial == 12) {                 // freestyle: grey vinyl track with a white middle line
        vec4 wide = texture(uNoise, p * vec2(0.11, 0.31)), fine = texture(uNoise, p * 2.3);
        albedo *= (0.88 + 0.24 * wide.g) * (0.92 + 0.16 * fine.r);
        albedo *= 1.0 + 0.25 * exp(-vUV.y * vUV.y * 5.0) * wide.a;       // chalk and feet down the middle
        albedo = mix(albedo, vec3(0.72, 0.72, 0.74) * (0.86 + 0.2 * fine.r), line(vUV.y, 0.05));
        albedo *= 1.0 - 0.35 * line(vUV.x - 0.06, 0.008);
        N = bump(N, p * vec2(0.23, 0.35), 6.0);
        rough = 0.45;
    } else if (uMaterial == 13) {                 // freestyle: red mat, chalk-white strokes towards its corners
        vec4 wide = texture(uNoise, p * 0.17);
        albedo *= 0.90 + 0.16 * wide.g;
        vec2 q = vec2(vUV.x / max(uTrackLen, 1.0) * 2.0 - 1.0, vUV.y / 1.5);
        float corner = smoothstep(1.15, 1.75, abs(q.x) + abs(q.y));
        vec2 along = vec2(p.x * 0.8 + p.y * 0.6, p.y * 0.8 - p.x * 0.6);
        float strokes = texture(uNoise, along * vec2(0.09, 1.1)).g * 0.6 + texture(uNoise, along.yx * vec2(1.3, 0.12)).g * 0.4;
        float w = fwidth(strokes) + 0.02;
        albedo = mix(albedo, vec3(0.78, 0.75, 0.72), corner * smoothstep(0.54 - w, 0.54 + w, strokes));
        float box = max(line(abs(q.x) - 0.55, 0.008) * step(abs(q.y), 0.63), line(abs(q.y) - 0.62, 0.012) * step(abs(q.x), 0.555));
        albedo = mix(albedo, vec3(0.05, 0.05, 0.055), box * 0.8);        // the zone to land in
        albedo *= 1.0 - 0.45 * smoothstep(0.02, 0.35, -vDent);           // less light gets down into the hollow
        N = bump(N, p * vec2(0.29, 0.21), 16.0);
        rough = 0.42;
    } else if (uMaterial == 14) {                 // woven bed: strings, a frame of marks and a cross in the middle
        vec2 q = abs(vUV);
        float net = clamp(1.0 - 9.0 * fwidth(p.x), 0.0, 1.0);
        vec2 weave = abs(fract(p * 60.0) - 0.5);
        albedo *= 1.0 - 0.45 * net * smoothstep(0.30, 0.45, max(weave.x, weave.y));
        float marks = max(line(max(q.x, q.y) - 0.62, 0.025), max(line(q.x, 0.03) * step(q.y, 0.16), line(q.y, 0.03) * step(q.x, 0.16)));
        albedo = mix(albedo, vec3(0.55, 0.05, 0.04), marks);
        albedo *= 1.0 - 0.45 * clamp(-vDent / 0.30, 0.0, 1.0);           // less light gets down into the hollow
        rough = 0.6;
    } else if (uMaterial == 7) {                  // track side skirt (fabric)
        albedo *= 0.8 + 0.3 * texture(uNoise, vec2(vUV.x * 0.9, vUV.y * 0.3)).g;
        rough = 0.8; sheen = 0.2;
    }
    float dim = pool(vPos), ao = 1.0;
    vec3 sh = vec3(dim);
    if (uProbe == 0) {
        sh *= hallShadow(vPos);
        float near = softShade(vPos, N);
        sh *= mix(0.50, 1.0, near);
        ao = sphereAO(vPos, N) * mix(0.22, 1.0, near) * cornerShade(vPos, N);
        vec3 b = vec3(bodyShadow(0, vPos, normalize(vNrm)), bodyShadow(1, vPos, normalize(vNrm)), bodyShadow(2, vPos, normalize(vNrm)));
        b = quadMean(b);
        sh *= b;
        ao *= mix(0.55, 1.0, dot(b, vec3(0.4, 0.3, 0.3)));     // he also hides part of the hall
    }
    vec3 col = shade(vPos, N, albedo, rough, f0, 0.0, vec3(0.0), sh, ao * (0.35 + 0.65 * dim), sheen) + albedo * sunLight(vPos, N) + emit;
    col += uGlow * (0.10 + 0.5 * albedo) * vec3(0.9, 0.62, 0.16);
    fragColor = vec4(uProbe == 0 ? haze(col, vPos) : col, 1.0);
}
)GLSL";

// A lamp's light in the haze, added to what is behind it: thickest through the middle of the cone, gone at its end.
extern const char* const kBeamFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol; in vec2 vUV;
uniform vec3 uEye;
out vec4 fragColor;
void main() {
    vec3 V = uEye - vPos;
    float d = length(V), mid = abs(dot(normalize(vNrm), V / d)), end = 1.0 - clamp(vUV.y, 0.0, 1.0);
    fragColor = vec4(vCol * (mid * mid * end * end / (0.25 + 2.5 * vUV.y) * smoothstep(1.0, 4.0, d)), 0.0);
}
)GLSL";

// How far the cloth stands off the body, in front of every shader that draws the tumbler. P and N are on the
// standing body (x forward, y left, z up). All sizes by eye [GUESS].
extern const char* const kDrape = R"GLSL(
uniform vec4 uEase;         // how loose (m): trunk, leg at its hem, sleeve; then the length of the trouser leg from the hip
uniform vec3 uHang[3];      // the way cloth falls and is blown, seen from the trunk, the left and the right thigh (length up to 1)
float drape(vec3 P, vec3 N) {
    float side = P.y < 0.0 ? -1.0 : 1.0, y = abs(P.y), h = 0.0;
    float leg = dot(vec3(P.x, y, P.z) - vec3(0.0, 0.082, 0.887), vec3(0.0, 0.120, -0.993));
    if (uEase.y > 0.0 && P.z < 0.965 && y < 0.24) {
        float left = smoothstep(-0.03, 0.03, P.y);      // the two legs meet in the middle without a step
        vec3 hang = mix(uHang[2], uHang[1], left);
        float t = smoothstep(-0.080, uEase.w, leg) * (1.0 - smoothstep(uEase.w + 0.015, uEase.w + 0.030, leg)), out_ = N.y * side * smoothstep(0.0, 0.03, y) + (1.0 - smoothstep(0.0, 0.03, y)) * -0.7;
        float a = atan(P.x, (y - 0.09) * 1.0 + 0.0001);
        // stands off most where it hangs free, lies on the leg on the other side; little between the legs
        h = uEase.y * t * (0.62 + 0.55 * dot(N, hang)) * mix(0.35, 1.0, smoothstep(-0.7, 0.1, out_)) * smoothstep(0.004, 0.035, y);
        // pleats run down from the waistband and open towards the hem
        float wave = sin(a * 5.0 + left * 1.8 + leg * 7.0) + 0.6 * sin(a * 8.0 - left * 3.4 - leg * 11.0);
        h += uEase.y * 0.16 * t * wave * smoothstep(-0.8, 0.0, out_);
    }
    if (uEase.x > 0.0 && P.z > 0.965 && y < 0.21) {
        float t = smoothstep(0.985, 1.025, P.z) * (1.0 - smoothstep(1.12, 1.38, P.z));     // over the waistband, up to the chest
        float a = atan(P.y, P.x);
        h = uEase.x * t * (0.62 + 0.50 * dot(N, uHang[0]) + 0.20 * sin(a * 4.0 + P.z * 27.0) + 0.15 * sin(a * 7.0 - P.z * 38.0 + 1.3));
    }
    float arm = dot(vec3(P.x, y, P.z) - vec3(0.0, 0.169, 1.372), vec3(0.0, 0.866, -0.5));
    if (uEase.z > 0.0 && arm > 0.0 && y > 0.17) h = uEase.z * smoothstep(0.02, 0.14, arm) * (1.0 - smoothstep(0.42, 0.45, arm)) * (0.7 + 0.5 * dot(N, uHang[0]));
    return max(h, 0.0);
}
// The way it stands off: straight out from the middle of the leg, so that the hem stays one clean line.
vec3 drapeWay(vec3 P, vec3 N) {
    if (uEase.y <= 0.0 || P.z > 0.93) return N;
    float side = P.y < 0.0 ? -1.0 : 1.0, y = abs(P.y);
    vec3 out_ = normalize(vec3(P.x, (y - 0.085) * side, 0.0) + 1e-5);
    return normalize(mix(N, out_, 0.85 * (1.0 - smoothstep(0.86, 0.93, P.z)) * smoothstep(0.015, 0.05, y)));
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
layout(location = 7) in vec4 aFlat;   // hand morph deltas (bind pose), w = side (+1 left); 2 = the face: blink and effort
layout(location = 8) in vec3 aFist;
layout(location = 9) in vec3 aFlatN;
layout(location = 10) in vec3 aFistN;
uniform vec4 uHand;          // flat L, flat R, fist L, fist R weights
uniform vec2 uFace;          // how far the eyes are shut, how strained the face is
#ifdef FUR
uniform float uShell;        // this layer: 0 at the skin, 1 at the tips
#endif
uniform mat4 uVP;
uniform float uInflate;     // push clothes out along the normal (m)
out vec3 vPos; out vec3 vNrm; out vec3 vCol;
out vec2 vUV; out vec4 vTan;
out vec3 vBindN;
out vec3 vBind;             // the same point on the standing body (x forward, y left, z up)

uniform vec4 uDQ[64];       // per bone: real part (rotation quat xyzw), dual part (translation)
uniform vec4 uTurn;         // turn of the forearm left, right and the upper arm left, right (rad)
uniform vec4 uTurnFrom[4]; // bind pose: where the turn starts (elbow, shoulder), 1 / length it grows over
uniform vec3 uTurnAxis[4]; // bind pose: the bone's long axis, pointing back up the arm
vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
vec4 qmul(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
vec3 dqTrans(vec4 r, vec4 d) { return 2.0 * (r.w * d.xyz - d.w * r.xyz + cross(r.xyz, d.xyz)); }
// The forearm bones come without their turn (palm up / palm down) and the upper arm
// bones without a part of theirs. On a real arm the skin does not turn at one
// joint: none of it at the upper end, all of it at the lower. Adds the share that
// belongs at bind-pose point P.
void turnBone(int n, vec3 P, inout vec4 r, inout vec4 d) {
    float u = clamp(dot(uTurnFrom[n].xyz - P, uTurnAxis[n]) * uTurnFrom[n].w, 0.0, 1.0);
    float h = 0.5 * uTurn[n] * u;
    vec4 q = vec4(uTurnAxis[n] * sin(h), cos(h));
    vec3 t = uTurnFrom[n].xyz - qrot(q, uTurnFrom[n].xyz);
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
        if (b[k] == 5) turnBone(0, P, rk, dk);         // forearm_l
        else if (b[k] == 8) turnBone(1, P, rk, dk);    // forearm_r
        else if (b[k] == 4) turnBone(2, P, rk, dk);    // upperarm_l
        else if (b[k] == 7) turnBone(3, P, rk, dk);    // upperarm_r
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
    if (aFlat.w > 1.5) { wf = uFace.x; wk = uFace.y; }
    vec3 P0 = aPos + wf * aFlat.xyz + wk * aFist;
    vec3 N0 = normalize(aNrm + wf * aFlatN + wk * aFistN + 1e-6);
#ifdef FUR
    {   // out from the skin, longer on top, and combed: forward on the crown, down at the sides
        float len = mix(0.0030, 0.0085, smoothstep(1.585, 1.655, P0.z));
        vec3 comb = vec3(0.7, 0.0, -0.8);
        comb -= N0 * dot(comb, N0);
        P0 += (N0 + comb * 0.8 * uShell) * len * uShell;
    }
#endif
    P0 += drapeWay(aPos, N0) * drape(aPos, N0);
    vec3 n = normalize(mix(mat3(S) * N0, qrot(r, N0), uDQMix));
    vec3 p = mix((S * vec4(P0, 1.0)).xyz, qrot(r, P0) + dqTrans(r, d), uDQMix) + n * uInflate;
    vPos = p; vNrm = n; vCol = aCol; vUV = aUV; vBind = aPos; vBindN = N0;
    vTan = vec4(normalize(mix(mat3(S) * aTan.xyz, qrot(r, aTan.xyz), uDQMix) + 1e-6), aTan.w);
    gl_Position = uVP * vec4(p, 1.0);
}
)GLSL";

extern const char* const kSkinFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol;
in vec2 vUV; in vec4 vTan; in vec3 vBind; in vec3 vBindN;
uniform vec4 uFold;         // how far the trunk is bent forward, back, sideways and turned (0 to 1)
uniform vec2 uHipFold;      // how far the left and the right hip are bent (0 to 1)
uniform vec3 uBase;
uniform float uRough;
uniform int uKind;          // 0 skin, 1 singlet (lycra), 2 shorts, 3 hair, 4 eyes
// glTF textures; a flag is 0 when the file has none and the factors are used
uniform sampler2D uTexBase, uTexNormal, uTexORM;
uniform int uHasBase, uHasNormal, uHasORM;
uniform float uNormalScale, uAOStrength, uAlphaCutoff;
#ifdef FUR
uniform float uShell;
uniform sampler2D uTexMask;
uniform int uAtlas;         // the head is the right half of the sheet
#endif
out vec4 fragColor;

// One fold after another along s (metres), len apart, uneven and never quite parallel.
float ridges(float s, float t, float len) {
    vec2 w = texture(uNoise, vec2(t * 0.9, s * 0.8) + 0.37).ga - 0.5;
    float a = sin((s + w.x * len * 1.5) / len * 6.2832);
    return (0.5 + 0.5 * a) * (0.5 + 0.5 * a) * clamp(0.55 + 2.2 * w.y, 0.0, 1.3);
}
// Height (m) of the tight cloth over the smooth body: the groove of
// the spine, and the folds it throws where the body bends.
float clothHeight(vec3 P) {
    float y = abs(P.y), front = smoothstep(-0.01, 0.06, P.x), back = 1.0 - front;
    float round = atan(P.y, P.x + 0.02) * 0.14;                          // metres round the waist
    float h = 0.0;
    if (uKind == 1) {
        // groove of the spine
        h -= back * 0.0010 * exp(-pow(y / 0.014, 2.0)) * smoothstep(1.0, 1.05, P.z) * (1.0 - smoothstep(1.30, 1.38, P.z));
    }
    float waist = smoothstep(0.93, 1.0, P.z) * (1.0 - smoothstep(1.12, 1.20, P.z));
    // (aslant across the belly and none there until he really bends: even bands read as a six-pack, which Mads does not want)
    h += waist * ridges(P.z + 0.25 * mix(y, P.y, front), round, 0.027) * (0.0034 * max(uFold.x - 0.35, 0.0) / 0.65 * front + 0.0034 * uFold.y * back);
    // pulled aslant when the shoulders turn against the hips
    float sl = smoothstep(0.96, 1.02, P.z) * (1.0 - smoothstep(1.22, 1.32, P.z));
    h += sl * ridges(P.z * 0.8 + round * 0.75, round - P.z, 0.040) * 0.0026 * abs(uFold.w);
    h += waist * ridges(P.z, round, 0.026) * 0.0030 * clamp(uFold.z * sign(P.y), 0.0, 1.0) * smoothstep(0.05, 0.11, y);
    // the crease of the hip, and the seat pulled flat
    float hip = P.y > 0.0 ? uHipFold.x : uHipFold.y;
    float groin = (P.z - 0.885 - 0.45 * (y - 0.06));
    h += front * exp(-pow(groin / 0.045, 2.0)) * ridges(groin, y * 1.3 + P.x, 0.024) * 0.0036 * hip;
    // at rest: a few soft ones over the hip and under the arm
    h += ridges(P.z + 0.5 * y * sign(P.x), round * 1.6 + 0.2, 0.034) * 0.0006 * (waist * (1.0 - front * (1.0 - smoothstep(0.07, 0.11, y))) + 0.5 * smoothstep(0.80, 0.86, P.z) * (1.0 - smoothstep(0.90, 0.95, P.z)));
    return h;
}
// The normal N tipped by a height that changes over the surface (Mikkelsen 2010).
vec3 tipped(vec3 N, float h) {
    vec3 px = dFdx(vPos), py = dFdy(vPos), r1 = cross(py, N), r2 = cross(N, px);
    float det = dot(px, r1);
    vec3 g = sign(det) * (dFdx(h) * r1 + dFdy(h) * r2);
    return normalize(max(abs(det), 1e-12) * N - g);
}
void main() {
    vec3 Ng = normalize(vNrm);
    if (!gl_FrontFacing) Ng = -Ng;
    vec4 tb = uHasBase != 0 ? texture(uTexBase, vUV) : vec4(1.0);
#ifdef CUTOUT
    if (uAlphaCutoff >= 0.0 && tb.a < uAlphaCutoff) discard;      // hairline (alphaMode MASK)
#endif
#ifdef FUR
    vec2 hv = uAtlas != 0 ? vec2(vUV.x * 2.0 - 1.0, vUV.y) : vUV;
    float grows = smoothstep(0.15, 0.9, texture(uTexMask, hv, 1.0).r) * smoothstep(1.500, 1.525, vBind.z + 0.35 * max(0.03 - vBind.x, 0.0));
    if (abs(vBind.y) > 0.068 && vBind.z < 1.605 && vBind.x > -0.02) grows = 0.0;      // the ears
    float tall = smoothstep(0.22, 0.72, texture(uNoise, hv * 3.7).r) * grows;     // each hair its own length
    float cover = clamp((tall - uShell) / max(fwidth(tall), 0.12) + 0.5, 0.0, 1.0);
    if (cover < 0.08) cover = 0.0;      // not discard: that gave dots on Apple's cards
#endif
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
    else if (uKind == 1 || uKind == 2) {
        // elastic knit: dull seen from the front, a soft shine along the edges
        wrap = 0.18; sheen = 0.7; f0 = 0.04;
        rough = mix(rough, 0.70, 0.55);
        float h = clothHeight(vBind);
        float off = drape(vBind, normalize(vBindN));
        N = tipped(N, h + off);
        if (!gl_FrontFacing) { float in_ = smoothstep(0.006, 0.014, off); ao *= 1.0 - 0.65 * in_; albedo *= 1.0 - 0.4 * in_; }      // looking in at the hem
        ao *= 1.0 - clamp(-h * 70.0, 0.0, 0.16);
        float knit = texture(uNoise, vec2(atan(vBind.y, vBind.x) * 0.9, vBind.z * 7.0) * 1.3).r - 0.5;
        albedo *= 1.0 + 0.10 * knit;
    }
    else if (uKind == 3) {
        wrap = 0.3; sheen = 0.25;
        if (uHasBase == 0) albedo *= 0.85 + 0.3 * texture(uNoise, vec2(vPos.z * 9.0, (vPos.x + vPos.y) * 1.3)).r;
    }
    else if (uKind == 4) { f0 = 0.06; rough = min(rough, 0.15); }   // wet cornea
#ifdef FUR
    // dark between the roots, light on the tips
    albedo *= mix(0.45, 1.25, uShell);
    ao *= mix(0.5, 1.0, uShell);
    rough = 0.9; sheen = 0.15; wrap = 0.35;
#endif
    vec3 sh = vec3(bodyShadow(0, vPos, Ng), bodyShadow(1, vPos, Ng), bodyShadow(2, vPos, Ng));
    if (uKind == 0 || uKind == 4) sh = mix(vec3(0.22), vec3(1.0), sh);   // skin passes light on into its shadows
    ao *= 0.85 + 0.15 * clamp(N.z * 0.5 + 0.5, 0.0, 1.0);   // a little sky occlusion under the body
    // his own body hides the floor from the underside of the jaw and hair: dark skin mirrored its blue there [GUESS: 0.9]
    if (uKind == 0 || uKind == 3) gMirror = 1.0 - 0.9 * smoothstep(1.42, 1.48, vBind.z) * smoothstep(0.0, 0.6, -normalize(vBindN).z);
    vec3 col = shade(vPos, N, albedo, rough, f0, wrap, sss, sh, ao, sheen);
    if (uKind == 0 && thin > 0.0) {
        // light through thin parts (ears, fingers) when lit from behind
        vec3 V = normalize(uEye - vPos);
        for (int k = 0; k < 3; ++k) {
            float back = pow(max(dot(V, -uLDir[k]), 0.0), 3.0) * max(dot(-Ng, uLDir[k]), 0.0);
            col += uLCol[k] * back * sh[k] * vec3(1.0, 0.3, 0.18) * albedo * thin * thin;
        }
    }
#ifdef FUR
    fragColor = vec4(haze(col, vPos), cover);
#else
    fragColor = vec4(haze(col, vPos), 1.0);
#endif
}
)GLSL";

extern const char* const kShadowSkinVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 3) in vec4 aJoints;
layout(location = 4) in vec4 aWeights;
layout(location = 7) in vec4 aFlat;
layout(location = 8) in vec3 aFist;
uniform vec4 uHand;
uniform mat4 uLightVP;

uniform vec4 uDQ[64];       // per bone: real part (rotation quat xyzw), dual part (translation)
uniform vec4 uTurn;         // turn of the forearm left, right and the upper arm left, right (rad)
uniform vec4 uTurnFrom[4]; // bind pose: where the turn starts (elbow, shoulder), 1 / length it grows over
uniform vec3 uTurnAxis[4]; // bind pose: the bone's long axis, pointing back up the arm
vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
vec4 qmul(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
vec3 dqTrans(vec4 r, vec4 d) { return 2.0 * (r.w * d.xyz - d.w * r.xyz + cross(r.xyz, d.xyz)); }
// The forearm bones come without their turn (palm up / palm down) and the upper arm
// bones without a part of theirs. On a real arm the skin does not turn at one
// joint: none of it at the upper end, all of it at the lower. Adds the share that
// belongs at bind-pose point P.
void turnBone(int n, vec3 P, inout vec4 r, inout vec4 d) {
    float u = clamp(dot(uTurnFrom[n].xyz - P, uTurnAxis[n]) * uTurnFrom[n].w, 0.0, 1.0);
    float h = 0.5 * uTurn[n] * u;
    vec4 q = vec4(uTurnAxis[n] * sin(h), cos(h));
    vec3 t = uTurnFrom[n].xyz - qrot(q, uTurnFrom[n].xyz);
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
        if (b[k] == 5) turnBone(0, P, rk, dk);         // forearm_l
        else if (b[k] == 8) turnBone(1, P, rk, dk);    // forearm_r
        else if (b[k] == 4) turnBone(2, P, rk, dk);    // upperarm_l
        else if (b[k] == 7) turnBone(3, P, rk, dk);    // upperarm_r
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
    vec3 P0 = aPos;
    if (aFlat.w < 1.5) P0 += (left ? uHand.x : uHand.y) * aFlat.xyz + (left ? uHand.z : uHand.w) * aFist;
    P0 += drapeWay(aPos, aNrm) * drape(aPos, aNrm);
    gl_Position = uLightVP * vec4(mix((S * vec4(P0, 1.0)).xyz, qrot(r, P0) + dqTrans(r, d), uDQMix), 1.0);
}
)GLSL";
extern const char* const kShadowFS = R"GLSL(
void main() {}
)GLSL";

// The athlete's own movement on the screen since the last frame (for motion blur).
extern const char* const kVelSkinVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 3) in vec4 aJoints;
layout(location = 4) in vec4 aWeights;
layout(location = 7) in vec4 aFlat;
layout(location = 8) in vec3 aFist;
uniform vec4 uHand;
uniform mat4 uVPNow, uVPPrev;
uniform vec4 uDQNow[64], uDQPrev[64];
uniform vec4 uTurnNow, uTurnPrev;
out vec4 vNow; out vec4 vPrev;

uniform vec4 uTurnFrom[4]; // bind pose: where the turn starts (elbow, shoulder), 1 / length it grows over
uniform vec3 uTurnAxis[4]; // bind pose: the bone's long axis, pointing back up the arm
vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
vec4 qmul(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
vec3 dqTrans(vec4 r, vec4 d) { return 2.0 * (r.w * d.xyz - d.w * r.xyz + cross(r.xyz, d.xyz)); }
// The forearm bones come without their turn (palm up / palm down) and the upper arm
// bones without a part of theirs. On a real arm the skin does not turn at one
// joint: none of it at the upper end, all of it at the lower. Adds the share that
// belongs at bind-pose point P.
vec4 gTurn; int gPrev;
vec4 bone(int i) { return gPrev == 1 ? uDQPrev[i] : uDQNow[i]; }
void turnBone(int n, vec3 P, inout vec4 r, inout vec4 d) {
    float u = clamp(dot(uTurnFrom[n].xyz - P, uTurnAxis[n]) * uTurnFrom[n].w, 0.0, 1.0);
    float h = 0.5 * gTurn[n] * u;
    vec4 q = vec4(uTurnAxis[n] * sin(h), cos(h));
    vec3 t = uTurnFrom[n].xyz - qrot(q, uTurnFrom[n].xyz);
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
        vec4 rk = bone(b[k] * 2), dk = bone(b[k] * 2 + 1);
        if (b[k] == 5) turnBone(0, P, rk, dk);         // forearm_l
        else if (b[k] == 8) turnBone(1, P, rk, dk);    // forearm_r
        else if (b[k] == 4) turnBone(2, P, rk, dk);    // upperarm_l
        else if (b[k] == 7) turnBone(3, P, rk, dk);    // upperarm_r
        float wk = w[k];
        r += wk * rk; d += wk * dk;
    }
    float n = length(r);
    r /= n; d /= n;
}
vec3 posed(vec3 P0) {
    vec4 r, d;
    dqBlend(aJoints, aWeights, aPos, r, d);
    return qrot(r, P0) + dqTrans(r, d);
}
void main() {
    bool left = aFlat.w > 0.0;
    vec3 P0 = aPos;
    if (aFlat.w < 1.5) P0 += (left ? uHand.x : uHand.y) * aFlat.xyz + (left ? uHand.z : uHand.w) * aFist;
    P0 += drapeWay(aPos, aNrm) * drape(aPos, aNrm);
    gPrev = 1; gTurn = uTurnPrev; vPrev = uVPPrev * vec4(posed(P0), 1.0);
    gPrev = 0; gTurn = uTurnNow; vNow = uVPNow * vec4(posed(P0), 1.0);
    gl_Position = vNow;
}
)GLSL";
extern const char* const kVelFS = R"GLSL(
in vec4 vNow; in vec4 vPrev;
out vec4 o;
void main() { o = vec4((vNow.xy / vNow.w - vPrev.xy / vPrev.w) * 0.5, gl_FragCoord.z, 1.0); }
)GLSL";
