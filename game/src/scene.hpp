// Renderer: gym hall, rod floor track, landing mat, skinned gymnast, lighting.
#pragma once
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#include "crowd.hpp"
#include "env.hpp"
#include "figure_mesh.hpp"
#include "fur.hpp"
#include "shoulder_fix.hpp"
#include "game.hpp"
#include "gfx.hpp"
#include "post.hpp"
#include "venue.hpp"
#include "tumble_figure/bone_pose.hpp"
#include "tumble/setup.hpp"
#include "tumbler.hpp"
#include "wardrobe.hpp"

struct Camera {
    gfx::V3 eye{0, 8, 1.6}, at{0, 0, 1.1};
    float fovy = 0.6f;
    float znear = 0.1f;   // everything nearer than this is cut away
    float dof = 1.f;      // depth of field: 0 all sharp, 1 as the live camera, 2-3 for a beauty shot
};

struct Layout {
    // Track geometry along x (physics frame), top surface at z = 0.
    float trackEnd = 0.35f;       // x where the track meets the landing mat
    float trackLen = 26.f;        // FIG: 26 m x 2 m
    float runUp = 14.f;           // run-up strip in front of it; the run starts 15 m before the hands of the round-off
    float runUpWid = 1.5f;        // run-up strip is narrower than the 2 m track
    float matLen = 6.f, matWid = 3.f, matThick = 0.3f;   // FIG landing area 6 x 3 x 0.3 m
    bool air = false;             // an air track instead of the rod floor (local gym, start of the career)
    // Freestyle: this equipment stands there instead of track and mat, its front edge at
    // setupX (trackEnd is then where its mat begins).
    std::shared_ptr<const tumble::Setup> setup;
    float setupX = 0;
    bool building = false;        // in the builder: the setup begins where the longest would, so that the hall stands still while it grows
    std::shared_ptr<const tumble::Piece> loose;   // ... and a piece that is not in the row, lying at setupX
    // Walking about (roam.hpp): several setups side by side, each in the middle of its own y. The hall then stands
    // still at 0, and setup and setupX are those of the lane he is on (laneY: where that is).
    struct Lane { std::shared_ptr<const tumble::Setup> setup; float x = 0, y = 0; };
    std::vector<Lane> lanes;
    float laneY = 0;
    float ground(double x, double y = 0) const;   // height of what is under him
    float platform = 0.3f;        // height of the track above the hall floor [FIG max 0.3]
};

class Renderer {
public:
    bool init(std::string* err);
    void resize(int w, int h);
    // Changes his body, hair and clothes. The other body is read from disk (about
    // half a second), all else takes some milliseconds.
    bool setLook(const Look& look, std::string* err);
    const Look& look() const { return look_; }
    Style tumblerStyle;           // put on every sample that is drawn (style.cpp)
    // Draw a frame for sample s seen from camera c into the default framebuffer.
    void draw(const Sample& s, const Camera& c);
    // Set by the game each frame: seconds that run on while the game is open
    // (the crowd moves with it), and how loud the crowd cheers, 0..1.
    double time = -1;
    float cheer = 0;
    bool motionBlur = std::getenv("NO_BLUR") == nullptr;
    bool autoScale = false;       // live play: draw fewer pixels when the machine cannot keep up
    void setQuality(int q);       // 0 low, 1 medium, 2 high
    void setVenue(int v);         // where he tumbles (venue.hpp); call once before the first draw(); a venue is built when it is first shown
    int venue() const { return venue_; }
    int quality() const { return quality_; }
    std::vector<std::pair<std::string, std::vector<double>>> stageMs;   // TUMBLE_BENCH=2: drawing time by stage
    int width() const { return w_; }
    int height() const { return h_; }
    Layout layout;
    std::vector<gfx::V3> shift;   // builder: how far each piece of the setup, the loose one last, is drawn from its place
    int marked = -1;              // the piece of the setup that is lit up (the player is changing it)
    struct Ring { gfx::V3 at; float bright = 0; } rings[2];   // walking about: lit circles on the floor where a run-up starts
    gfx::V3 keyDir = gfx::normalize(gfx::V3{0.20f, 0.80f, 1.0f});   // towards the overhead arena lights, a little on the camera side
    void setLayout(const Layout& l) { layout = l; buildEnvironment(); }
    // Read the default framebuffer (RGB, bottom-up).
    std::vector<unsigned char> readPixels() const;

private:
    bool loadFigure(int body, std::string* err);
    void buildEnvironment();
    double floorUnder(const Sample& s) const;
    void setFrameUniforms(GLuint prog, const Sample& s, const Camera& c, const gfx::M4& vp);
    void resizeScene();
    void watchSpeed();
    void stage(const char* name);   // TUMBLE_BENCH=2: time since the last stage
    void makeShadowMaps();
    static GLuint makeNoise();
    void drawEnv(GLuint prog, const gfx::V3& hallOff, bool depthOnly);
    int pressed_ = 0;             // contact points of this frame that press into the floor
    gfx::V3 pieceShift(const EnvPiece& p) const { return p.lane >= 0 ? gfx::V3{0, layout.lanes[size_t(p.lane)].y, 0} : layout.building && p.piece >= 0 && size_t(p.piece) < shift.size() ? shift[size_t(p.piece)] : gfx::V3{}; }
    void drawHallShadow(const gfx::V3& hallOff);
    void drawProbe(const gfx::V3& hallOff, const Sample& s);
    tumble::Body body_;
    tumble_figure::BindFrames bind_;
    FigureMesh figure_;
    ShoulderFix shoulderFix_;
    Wardrobe wardrobe_;
    Fur fur_;
    GLuint furProg_ = 0;
    Look look_;
    int loadedBody_ = 0;
    bool dressed_ = false;               // something else than the glb's own kit was put on
    GLuint skinProgs_[2] = {0, 0};       // without and with cut-outs
    struct Room {                 // a venue: built once, with the picture of itself for its own light
        std::vector<EnvPiece> pieces;
        GLuint envTex = 0;
        gfx::V3 sh[9];
    };
    std::vector<EnvPiece> env_;   // track and mats (follow the layout, coloured for the venue)
    Room rooms_[kVenues];
    int venue_ = kVenues;         // none yet
    Crowd crowd_;
    GLuint litProg_ = 0, skinProg_ = 0, shadowSkinProg_ = 0, velProg_ = 0, hallDepthProg_ = 0;
    gfx::Target hdr_, resolve_, hallShadow_;
    Post post_;
    GLuint shadowTex_ = 0, shadowFbo_[3] = {0, 0, 0}, samplers_[2] = {0, 0}, envTex_ = 0, noise_ = 0, wear_ = 0, white_ = 0;
    int shadowSize_ = 2048;
    gfx::V3 lightDir_[3], sh_[9];
    gfx::M4 lightVP_[3], hallVP_;
    bool hallDirty_ = true;
    std::vector<gfx::V3> shiftSeen_;     // in the hall's shadows
    int quality_ = 1;
    int w_ = 0, h_ = 0;           // window
    int rw_ = 0, rh_ = 0;         // the scene is drawn at this size
    float scale_ = 1.f;
    bool scaleLocked_ = false;
    int frames_ = 0, slowFrames_ = 0;
    double sumMs_ = 0, beforeMs_ = 0;
    // last frame, for motion blur
    bool havePrev_ = false;
    double prevT_ = 0;
    gfx::M4 prevVP_;
    gfx::V3 prevEye_, prevAt_, prevCom_;
    float prevBones_[tumble_figure::kNumBones * 8] = {}, prevTurn_[4] = {};
};
