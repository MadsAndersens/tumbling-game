"""Body surface shape of the gymnast, in each physics segment's own frame.

Every number here is a GUESS for a lean, muscular male power tumbler
(1.68 m, 62 kg), sculpted by eye from typical anthropometry and anatomy
references. make_figure.py then scales each segment's girths (not its lengths)
so the segment's volume times its tissue density matches the de Leva (1996)
mass the physics uses.

Frames (see code/src/body.cpp): trunk segments run +z from the proximal joint;
arm and leg segments run -z from the proximal joint; the foot's long axis is
+x with the sole at z = -0.0675 m (scaled). x = forward, y = left.
Primitives are given for the LEFT side; the right side is mirrored in y.
In the trunk and head, primitives off the midline are mirrored automatically.

tube:  (kind, a, b, ref, [(t, r_ref, r_other), ...], cap[, opts])
       a swept ellipse from a to b; r_ref is the radius along `ref` (projected
       orthogonal to the axis), r_other perpendicular to both; cap scales the
       ellipsoidal end caps.
ell:   (kind, centre, radii[, opts])
opts:  {"k": blend width (m), default 0.012; "cut": True to carve instead of add}
"""

X, Z = (1, 0, 0), (0, 0, 1)
CUT = {"cut": True, "k": 0.006}

def _fingers():
    out = []
    # (y at knuckle, length) for index, middle, ring, little; palm faces +x
    for y, L in ((0.026, 0.074), (0.008, 0.082), (-0.010, 0.077), (-0.027, 0.061)):
        z0 = -0.090
        a, b, c = (0.002, y, z0), (0.006, y * 1.08, z0 - 0.52 * L), (0.018, y * 1.14, z0 - 0.95 * L)
        out.append(("tube", a, b, X, [(0, .0095, .0098), (1, .0085, .0088)], .7, {"k": 0.004}))
        out.append(("tube", b, c, X, [(0, .0083, .0086), (1, .0068, .0072)], .9, {"k": 0.003}))
    return out

SHAPE = {
    "pelvis": [
        ("tube", (0, 0, -0.06), (0, 0, 0.15), X, [(0, .090, .120), (.35, .100, .150), (1, .095, .140)], .5),
        ("ell", (-0.048, 0.060, -0.012), (0.062, 0.072, 0.085)),          # gluteus maximus
        ("ell", (-0.010, 0.120, 0.060), (0.045, 0.035, 0.050)),           # gluteus medius
    ],
    "abdomen": [
        ("tube", (0, 0, -0.02), (0, 0, 0.22), X, [(0, .095, .140), (.5, .088, .130), (1, .100, .145)], .3),
        ("ell", (0.055, 0, 0.10), (0.040, 0.062, 0.115)),                 # rectus abdominis
        ("ell", (0.020, 0.105, 0.06), (0.055, 0.035, 0.085)),             # external oblique
        ("ell", (-0.060, 0.035, 0.10), (0.040, 0.030, 0.12)),             # erector spinae
        ("tube", (-0.098, 0, -0.02), (-0.098, 0, 0.23), X, [(0, .012, .009), (1, .012, .009)], .5, CUT),  # spine groove
        ("ell", (0.093, 0, 0.115), (0.008, 0.005, 0.007), CUT),           # navel
    ],
    "thorax": [
        ("tube", (0, 0, -0.02), (0, 0, 0.15), X, [(0, .100, .145), (.5, .110, .158), (1, .095, .140)], .4),
        ("ell", (-0.03, 0.10, 0.07), (0.065, 0.065, 0.10)),              # latissimus
        ("ell", (0.058, 0.062, 0.088), (0.045, 0.072, 0.052)),            # pectoralis major
        ("ell", (0.045, 0.125, 0.030), (0.030, 0.030, 0.045)),            # serratus
        ("tube", (-0.01, 0, 0.165), (-0.01, 0.195, 0.135), X, [(0, .060, .060), (1, .050, .045)], .6),  # trapezius / shoulder girdle
        ("ell", (-0.070, 0, 0.10), (0.030, 0.085, 0.080)),                # rhomboids / mid trapezius
        ("tube", (0.075, 0.020, 0.160), (0.015, 0.170, 0.150), X, [(0, .011, .011), (1, .011, .011)], .8, {"k": 0.008}),  # clavicle
        ("tube", (-0.110, 0, -0.02), (-0.110, 0, 0.15), X, [(0, .011, .008), (1, .011, .008)], .5, CUT),  # spine groove
    ],
    "head": [
        ("tube", (-0.015, 0, -0.01), (-0.01, 0, 0.12), X, [(0, .058, .062), (1, .052, .055)], .3),  # neck
        ("tube", (-0.012, 0.055, 0.150), (0.030, 0.014, 0.005), X, [(0, .013, .013), (1, .012, .012)], .8, {"k": 0.008}),  # sternocleidomastoid
        ("ell", (0.038, 0, 0.040), (0.012, 0.012, 0.016), {"k": 0.008}),  # larynx
        ("ell", (-0.012, 0, 0.170), (0.098, 0.078, 0.103)),              # cranium
        ("ell", (0.035, 0, 0.112), (0.055, 0.056, 0.055)),               # face and jaw
        ("ell", (0.012, 0.050, 0.098), (0.030, 0.018, 0.028), {"k": 0.010}),  # jaw angle
        ("ell", (0.073, 0, 0.074), (0.022, 0.026, 0.020), {"k": 0.010}),  # chin
        ("ell", (0.070, 0, 0.192), (0.016, 0.054, 0.012), {"k": 0.012}),  # brow ridge
        ("ell", (0.058, 0.046, 0.150), (0.020, 0.022, 0.013), {"k": 0.012}),  # cheekbone
        ("ell", (0.090, 0.031, 0.171), (0.024, 0.017, 0.012), CUT),       # eye socket (eyeball is a separate mesh)
        ("tube", (0.086, 0, 0.176), (0.100, 0, 0.138), X, [(0, .006, .007), (1, .009, .010)], .8, {"k": 0.008}),  # nose bridge
        ("ell", (0.099, 0, 0.135), (0.011, 0.011, 0.010), {"k": 0.006}),  # nose tip
        ("ell", (0.091, 0.011, 0.130), (0.008, 0.008, 0.006), {"k": 0.006}),  # nostril wing
        ("ell", (0.084, 0, 0.110), (0.007, 0.021, 0.005), {"k": 0.006}),  # upper lip
        ("ell", (0.082, 0, 0.100), (0.008, 0.019, 0.006), {"k": 0.006}),  # lower lip
        ("ell", (-0.006, 0.078, 0.160), (0.019, 0.010, 0.030), {"k": 0.006}),  # ear
        ("ell", (-0.002, 0.086, 0.160), (0.010, 0.006, 0.016), CUT),      # ear bowl
    ],
    "upperarm": [
        ("tube", (0, 0, 0), (0, 0, -0.272), X, [(0, .050, .048), (.35, .045, .042), (1, .038, .037)], .8),
        ("ell", (0, 0.012, -0.045), (0.054, 0.050, 0.075)),              # deltoid
        ("ell", (0.018, 0, -0.150), (0.036, 0.034, 0.075)),              # biceps
        ("ell", (-0.018, 0.004, -0.115), (0.038, 0.036, 0.090)),         # triceps
    ],
    "forearm": [
        ("tube", (0, 0, 0), (0, 0, -0.259), X, [(0, .037, .040), (.3, .038, .044), (1, .019, .029)], .7),
        ("ell", (0.006, 0.020, -0.060), (0.026, 0.024, 0.070)),          # brachioradialis
        ("ell", (0.010, -0.016, -0.070), (0.028, 0.024, 0.075)),         # wrist flexors
    ],
    "hand": [  # palm faces +x (anatomical position), so the hand is thin in x
        ("tube", (0, 0, -0.005), (0, 0, -0.088), X, [(0, .018, .030), (1, .016, .042)], .5),   # palm
        ("ell", (0.010, 0.022, -0.040), (0.014, 0.018, 0.028), {"k": 0.008}),                  # thenar pad
        ("tube", (0.010, 0.026, -0.022), (0.022, 0.048, -0.062), X, [(0, .013, .013), (1, .011, .011)], .8, {"k": 0.006}),  # thumb
        ("tube", (0.022, 0.048, -0.062), (0.032, 0.054, -0.092), X, [(0, .010, .010), (1, .008, .008)], .9, {"k": 0.004}),
    ] + _fingers(),
    "thigh": [
        ("tube", (-0.005, 0.012, 0.03), (0, 0, -0.407), X, [(0, .082, .085), (.15, .082, .082), (.6, .066, .064), (1, .047, .051)], .5),
        ("ell", (0.030, 0.020, -0.190), (0.052, 0.050, 0.14)),           # rectus femoris / vastus lateralis
        ("ell", (0.018, -0.032, -0.320), (0.034, 0.030, 0.060)),         # vastus medialis (teardrop)
        ("ell", (-0.035, 0, -0.210), (0.045, 0.058, 0.13)),              # hamstrings
        ("ell", (0.038, 0, -0.395), (0.022, 0.028, 0.030)),              # patella
    ],
    "shank": [
        ("tube", (0, 0, 0), (0, 0, -0.419), X, [(0, .045, .048), (.25, .042, .044), (.7, .029, .032), (1, .026, .029)], .8),
        ("ell", (-0.026, 0.014, -0.120), (0.035, 0.030, 0.095)),         # gastrocnemius lateral head
        ("ell", (-0.024, -0.016, -0.130), (0.036, 0.032, 0.105)),        # gastrocnemius medial head
        ("ell", (0.022, 0.012, -0.140), (0.018, 0.016, 0.11), {"k": 0.008}),   # tibialis anterior
        ("tube", (-0.030, 0, -0.30), (-0.034, 0, -0.41), X, [(0, .010, .016), (1, .009, .013)], .8, {"k": 0.008}),  # Achilles
    ],
    "foot": [  # ankle joint at origin, sole at z = -0.0675
        ("ell", (0, 0.004, -0.005), (0.026, 0.038, 0.030)),              # malleoli
        ("ell", (-0.025, 0, -0.040), (0.040, 0.032, 0.040)),             # heel
        ("tube", (-0.02, 0, -0.035), (0.150, 0.006, -0.050), Z, [(0, .036, .034), (.6, .025, .045), (1, .018, .043)], .5),
        ("tube", (0.135, 0.004, -0.056), (0.180, -0.002, -0.058), Z, [(0, .012, .042), (1, .010, .036)], .6),  # toes
    ],
}

# Which shape each physics segment uses and the mirror sign (+1 left, -1 right).
SEG_SHAPE = {
    "pelvis": ("pelvis", 1), "abdomen": ("abdomen", 1), "thorax": ("thorax", 1), "head": ("head", 1),
    "upperarm_l": ("upperarm", 1), "forearm_l": ("forearm", 1), "hand_l": ("hand", 1),
    "upperarm_r": ("upperarm", -1), "forearm_r": ("forearm", -1), "hand_r": ("hand", -1),
    "thigh_l": ("thigh", 1), "shank_l": ("shank", 1), "foot_l": ("foot", 1),
    "thigh_r": ("thigh", -1), "shank_r": ("shank", -1), "foot_r": ("foot", -1),
}
SYMMETRIC = {"pelvis", "abdomen", "thorax", "head"}  # left-side extras are mirrored inside the segment

# Tissue density (kg/L): Dempster (1955) as tabulated by Winter (2009), Table 4.1
# [recalled from memory, VERIFY]. Thorax is low because of the lungs.
DENSITY = {"pelvis": 1.01, "abdomen": 1.01, "thorax": 0.92, "head": 1.11, "upperarm": 1.07,
           "forearm": 1.13, "hand": 1.16, "thigh": 1.05, "shank": 1.09, "foot": 1.10}

# Smooth-union blend width (m) at each joint, by child shape.
BLEND = {"abdomen": .03, "thorax": .03, "head": .02, "upperarm": .025, "forearm": .015, "hand": .01,
         "thigh": .025, "shank": .015, "foot": .012}

# Eyes: separate meshes on the head bone (head frame), radius in m. Iris faces +x.
EYES = [{"centre": (0.068, 0.031, 0.170), "radius": 0.0115}]   # mirrored for the right eye

# Clothing and hair (GUESS at FIG men's tumbling kit: stretch singlet (leotard)
# with loose gymnastics shorts over it). Regions are in the bind-pose world
# frame (soles at z = 0, physics axes) and given as functions in make_figure.py;
# these are the parameters.
KIT = {
    "singlet": {"thickness": 0.0018, "colour": (0.93, 0.93, 0.92), "roughness": 0.45, "z_low": 0.93},
    "shorts": {"thickness_waist": 0.003, "thickness_hem": 0.0045, "colour": (0.62, 0.05, 0.06), "roughness": 0.55,
               "waist_z": 1.000, "hem_below_hip": 0.125, "band": 0.032},
    "hair": {"thickness": 0.007, "colour": (0.16, 0.11, 0.08), "roughness": 0.65},
}
SKIN = (0.86, 0.66, 0.54)

# Hairline (head frame, m above the head origin) by angle round the head from the front,
# measured about x = 0.045: forehead, temples, sideburns in front of the ear, above the
# ear, nape. Used by the hair cap (make_figure.kit_regions) and the scalp shadow (skin.py).
HAIRLINE_DEG = [0, 30, 50, 66, 76, 94, 100, 116, 126, 145, 180]
HAIRLINE_Z = [0.225, 0.229, 0.226, 0.203, 0.160, 0.160, 0.188, 0.188, 0.150, 0.112, 0.100]
def hairline_z(L):
    import numpy as np
    th = np.degrees(np.abs(np.arctan2(L[:, 1], L[:, 0] - 0.045)))
    return np.interp(th, HAIRLINE_DEG, HAIRLINE_Z)
