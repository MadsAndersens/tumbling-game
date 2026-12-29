// GLSL of wardrobe.cpp (needs no other file).
//
// The outfit is drawn into the texture sheet of the body: every texel knows which
// point of the standing body it lies on (P: x forward, y left, z up, metres; arms
// 60 degrees out). Distances are signed, negative where there is cloth.

const char* const kOutfitVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec2 aLimb;    // how much of the vertex moves with the arm, with the head
uniform vec2 uShift;
out vec3 vP; out vec3 vN; out vec2 vUV; out vec2 vLimb;
void main() {
    vP = aPos; vN = aNrm; vUV = aUV; vLimb = aLimb;
    gl_Position = vec4((aUV + uShift) * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

const char* const kOutfitFS = R"GLSL(
in vec3 vP; in vec3 vN; in vec2 vUV; in vec2 vLimb;
uniform int uPass;          // 0 colour + cover, 1 normal and roughness
uniform int uTop;           // 0 none, 1 tank, 2 short sleeves, 3 long sleeves, 4 leotard, 5 leotard with sleeves
uniform int uLegs;          // 0 none, 1 shorts, 2 long shorts, 3 tights
uniform int uSocks, uWrists, uPattern, uWoman;
uniform vec3 uMain, uSecond, uThird;
uniform sampler2D uBodyORM;
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;

float smax(float a, float b, float k) { float h = max(k - abs(a - b), 0.0) / k; return max(a, b) + h * h * k * 0.25; }
float smin(float a, float b, float k) { return -smax(-a, -b, k); }
float hash(vec2 p) { p = fract(p * vec2(123.34, 345.45)); p += dot(p, p + 34.345); return fract(p.x * p.y); }

float y, along, leg;        // |y|; metres down the arm from the shoulder; down the thigh from the hip

// hole for the neck: an ellipse seen from the front, lower in front than behind
float neckHole(float front, float wide, float up) {
    float fr = smoothstep(-0.035, 0.045, vP.x - (uWoman == 1 ? 0.040 : 0.010));
    vec2 r = vec2(wide, 0.045 + fr * front);
    vec2 q = vec2(y, vP.z - (1.462 + up - fr * 0.036));
    float d = -(length(q / r) - 1.0) * min(r.x, r.y);
    return max(d, vP.z - 1.475);
}

float topDistance() {
    if (uTop == 0) return 1.0;
    bool sleeves = uTop == 2 || uTop == 3 || uTop == 5;
    float d;
    if (sleeves) {
        d = neckHole(uTop == 5 ? 0.034 : 0.014, uTop == 5 ? 0.080 : 0.070, 0.0);
        d = max(d, along - (uTop == 2 ? 0.150 : 0.500));
    } else {
        float front = uWoman == 1 ? 0.040 : 0.058;
        d = neckHole(front, uWoman == 1 ? 0.083 : 0.076, 0.0);
        // armhole: from the outer edge of the strap down to the side of the chest
        float u = clamp((1.430 - vP.z) / 0.21, 0.0, 1.0);
        float edge = (uWoman == 1 ? 0.121 : 0.118) + 0.070 * pow(u, 0.85) - 0.010 * (1.0 - smoothstep(-0.05, 0.05, vP.x));
        float hole = smin(y - edge, vP.z - 1.225, 0.02);
        hole = max(hole, (vLimb.x - 0.40) * 0.12);
        d = smax(d, hole, 0.012);
    }
    d = max(d, (vLimb.y - 0.35) * 0.2);
    if (uTop < 4) d = max(d, 0.955 - vP.z);           // ends under the waistband
    else {
        // leg opening of a leotard, low over the hip and full behind
        float back = smoothstep(0.03, -0.05, vP.x);
        float line = 0.797 + 0.55 * max(y - 0.035, 0.0) - back * 0.42 * max(y - 0.035, 0.0) * (1.0 - smoothstep(0.10, 0.17, y));
        line -= back * 0.034 * (1.0 - smoothstep(0.010, 0.150, y));     // behind, down over the last of her own shorts
        d = max(d, (line - vP.z) * 0.85);
        d = max(d, along - 0.52);
    }
    return d;
}
float hem() { return uLegs == 1 ? 0.130 : uLegs == 2 ? 0.300 : 9.0; }
float legsDistance() {
    if (uLegs == 0) return 1.0;
    float d = max(vP.z - 1.000, uLegs == 3 ? 0.098 - vP.z : leg - hem());
    return max(d, 0.10 - 10.0 * step(0.5, 1.0 - step(0.45, vLimb.x)));   // never the hands beside the hips
}

// 1 where the pattern has the second colour
float pattern(float w) {
    float x = vP.x, z = vP.z;
    #define SOFT(d) (1.0 - smoothstep(-w, w, d))
    if (uPattern == 1) {            // side panels
        float edge = 0.098 + 0.020 * cos((z - 1.05) * 9.0);
        return SOFT(edge - y) * SOFT(along - 0.02) * SOFT(vLimb.x - 0.5);
    }
    if (uPattern == 2) {            // chevron over the chest
        float c = z + 0.45 * y - 1.268;
        return max(SOFT(abs(c) - 0.022), SOFT(abs(c + 0.052) - 0.007)) * step(vLimb.x, 0.75);
    }
    if (uPattern == 3) {            // sash from shoulder to hip
        float c = (vP.y * sign(x + 1e-5) + (z - 1.19) * 0.62) * 0.85;
        return max(SOFT(abs(c) - 0.034), SOFT(abs(c - 0.056) - 0.007));
    }
    if (uPattern == 4) return smoothstep(1.32, 0.94, z);   // fades downwards
    if (uPattern == 5) {            // hoops
        float s = vLimb.x > 0.5 ? along : z;
        return SOFT(abs(fract(s / 0.070) - 0.5) * 0.070 - 0.0165);
    }
    if (uPattern == 6) {            // rays from the hip
        vec2 q = vec2(vP.y * sign(x + 1e-5) + 0.13, z - 0.93);
        float a = atan(q.x, q.y) * 5.2 + 0.4;
        float r = length(q);
        return SOFT((abs(fract(a) - 0.5) - 0.25) * r / 5.2 * 6.2832 * 0.5) * smoothstep(0.02, 0.05, r);
    }
    if (uPattern == 7) {            // two halves
        return SOFT(-vP.y);
    }
    return 0.0;
}
// little stones, dense at the neck and thinning out downwards
float crystals(out float glint) {
    glint = 0.0;
    if (uPattern != 8) return 0.0;
    vec2 q = vec2(vLimb.x > 0.5 ? along + 3.0 : atan(vP.y, abs(vP.x) + 0.02) * 0.13 + step(0.0, vP.x), vP.z) / 0.0125;
    if (vLimb.x > 0.5) q.y = atan(dot(vec2(y, vP.z) - vec2(0.169, 1.372), vec2(0.5, 0.866)), vP.x) * 0.045 / 0.0125;   // round the arm
    vec2 c = floor(q), j = vec2(hash(c), hash(c + 17.0)) * 0.5 + 0.25;
    float want = vLimb.x > 0.5 ? smoothstep(0.46, 0.02, along) * 0.7 : smoothstep(1.02, 1.42, vP.z);
    if (vLimb.x <= 0.5) want *= 1.0 - smoothstep(0.45, 0.65, abs(vN.z));   // on top of the shoulder they would be drawn out into streaks
    if (vLimb.x <= 0.5 && uWoman == 1) want *= 1.0 - smoothstep(1.360, 1.385, vP.z) * step(0.05, y) * step(0.0, vP.x - 0.03);   // nor on her narrow straps
    if (hash(c + 5.0) > want * 0.9) return 0.0;
    float d = length(fract(q) - j) * 0.0125;
    glint = 0.4 + 0.6 * hash(c + 9.0);
    return 1.0 - smoothstep(0.0016, 0.0024, d);
}

void main() {
    y = abs(vP.y);
    along = dot(vec3(vP.x, y, vP.z) - vec3(0.0, 0.169, 1.372), vec3(0.0, 0.866, -0.5));
    if (uWoman == 1) along /= 0.93;              // her arms are shorter (kWomanArm): sleeves and bands sit as on his
    if (vLimb.x < 0.02) along = -1.0;
    leg = dot(vec3(vP.x, y, vP.z) - vec3(0.0, 0.082, 0.887), vec3(0.0, 0.120, -0.993));
    float texel = max(length(dFdx(vP)), length(dFdy(vP)));
    float w = max(texel, 0.0007);

    float dTop = topDistance(), dLegs = legsDistance();
    float dSock = uSocks == 0 ? 1.0 : vP.z - (uSocks == 1 ? 0.125 : 0.215);
    float dWrist = uWrists == 0 ? 1.0 : max(abs(along - 0.485) - 0.026, 0.5 - vLimb.x);
    float d = min(min(dTop, dLegs), min(dSock, dWrist));

    // just outside a hem the texel takes the colour of the nearest cloth: the edge is filtered across it
    bool bare = d >= 0.0;
    bool legsOn = dLegs < 0.0 || (bare && dLegs == d), band = dWrist < 0.0 || (bare && dWrist == d);
    bool sock = (dSock < 0.0 && !(uLegs == 3 && dLegs < 0.0)) || (bare && dSock == d);
    vec3 col = uMain;
    float height = 0.0, rough = 0.52, metal = 0.0, own = d;
    if (band || sock) {
        col = sock ? vec3(0.86) : uSecond;
        rough = 0.88;
        height = 0.0002 * sin((sock ? vP.z : along) * 2600.0);
        own = sock ? dSock : dWrist;
    } else if (legsOn) {
        col = uThird;
        rough = 0.60;
        own = dLegs;
        float waist = vP.z - 0.970;                    // the elastic
        height += 0.0006 * smoothstep(-0.001, 0.001, waist) - 0.0005 * exp(-pow(waist / (uWoman == 1 ? 0.0028 : 0.0014), 2.0));
        col *= 1.0 - 0.25 * exp(-pow(waist / (uWoman == 1 ? 0.0026 : 0.0012), 2.0));   // hers is stretched wider in the sheet: a finer line came out in dashes
        if (uPattern != 0 && uPattern != 8 && uLegs > 1) {   // a stripe down the outside of the leg
            float s = abs(vP.x - 0.005 + 0.02 * (0.9 - vP.z)) - 0.011;
            col = mix(uSecond, col, max(smoothstep(-w, w, s), step(vN.y * sign(vP.y), 0.2)));
        }
    } else {
        own = dTop;
        col = mix(uMain, uSecond, pattern(w));
        float glint, stone = crystals(glint);
        col = mix(col, vec3(0.75, 0.82, 0.95) * glint, stone);
        rough = mix(rough, 0.12, stone);
        height += 0.0008 * stone;
        // bound edges in the second colour, seam of the sleeve
        if (uPattern != 4) col = mix(col, uSecond, 1.0 - smoothstep(-w, w, -own - 0.0065));
        if (uTop == 2 || uTop == 3 || uTop == 5) {
            float seam = along - 0.012;
            height -= 0.0004 * exp(-pow(seam / 0.0016, 2.0)) * step(0.45, vLimb.x);
        }
    }
    // hem: a flat fold with a stitched line
    float in_ = -own;
    bool openEnd = !(own == dTop && uTop < 4 && vP.z < 0.985);
    if (openEnd) {
        height += 0.0005 * (1.0 - smoothstep(0.0080, 0.0095, in_));
        float line = exp(-pow((in_ - 0.0062) / 0.0008, 2.0));
        height -= 0.0003 * line;
        col *= 1.0 - 0.22 * line;
        height -= 0.0004 * (1.0 - smoothstep(0.0, 0.0016, in_));
    }
    if (uPass == 0) {
        o0 = vec4(col, clamp(0.5 - d / max(2.0 * texel, 0.0016), 0.0, 1.0));
        o1 = vec4(0.0);
    } else {
        float m = max(length(dFdx(vP)), 1e-5), n = max(length(dFdy(vP)), 1e-5);
        vec3 nt = normalize(vec3(-dFdx(height) / m, dFdy(height) / n, 1.0));
        float ao = texture(uBodyORM, vUV).r;
        o0 = vec4(nt * 0.5 + 0.5, 1.0);
        o1 = vec4(mix(1.0, ao, 0.8), rough, metal, 1.0);
    }
}
)GLSL";

// Skin and hair: the avatar's own colours moved to the wanted ones. The mask
// says where there is hair (r) and what must stay as it is, eyes and teeth (g).
const char* const kTintVS = R"GLSL(
out vec2 vUV;
void main() { vUV = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0; gl_Position = vec4(vUV * 2.0 - 1.0, 0.0, 1.0); }
)GLSL";
const char* const kTintFS = R"GLSL(
in vec2 vUV;
uniform sampler2D uBase, uMask;
uniform int uAtlas;             // 1: body on the left half, head (with the mask) on the right
uniform int uHasSkin, uHasHair;
uniform int uThin;              // 1: the mask also says how far light passes (blue)
uniform vec3 uSkinMean, uSkin, uHairMean, uHair;
out vec4 o;
void main() {
    vec4 c = texture(uBase, vUV);
    vec2 m = vec2(0.0);
    if (uThin == 1) c.a = texture(uMask, vUV).b;
    if (uAtlas == 0) m = texture(uMask, vUV).rg;
    else if (vUV.x > 0.5) m = texture(uMask, vec2(vUV.x * 2.0 - 1.0, vUV.y)).rg;
    vec3 col = c.rgb;
    if (uHasSkin == 1) {
        // keeps the light and dark and the redness of lips and knuckles
        vec3 r = c.rgb / uSkinMean;
        float l = dot(r, vec3(0.3333));
        vec3 t = uSkin * mix(vec3(pow(l, 0.9)), pow(r, vec3(0.95)), 0.75);
        col = mix(t, c.rgb, max(m.g, m.r));
    }
    if (uHasHair == 1) {
        float l = dot(c.rgb, vec3(0.2126, 0.7152, 0.0722)) / dot(uHairMean, vec3(0.2126, 0.7152, 0.0722));
        col = mix(col, uHair * pow(max(l, 0.02), 0.8), m.r);
    }
    o = vec4(min(col, vec3(1.0)), c.a);
}
)GLSL";
