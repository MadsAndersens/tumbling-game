// People in the hall: coaches, officials and athletes round the floor, judges, spectators.
// Everybody is a Microsoft Rocketbox avatar (figure/out/props/people.bin, made by
// figure/tools/hall_people.py). People on the floor and the judges are skinned meshes that play
// motion clips; the spectators are pictures of the same avatars, taken at start-up from
// several sides in several poses, on quads that turn to the camera.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "env.hpp"
#include "venue.hpp"

struct PeopleData;      // people.bin in memory (crowd.cpp)

class Crowd {
public:
    Crowd();
    ~Crowd();
    bool init(std::string* err);          // loads everybody and places them in every venue (hall frame)
    void setVenue(int v) { at_ = &places_[v]; }
    void draw(const FrameCtx& f);         // main pass (HDR, depth test on); after the hall, before the athlete
    void drawDepth(const gfx::M4& vp, const gfx::V3& hallOff);   // hall shadow map (rendered once)
    int triangles = 0, drawCalls = 0;     // of the last draw()

private:
    struct Person {                       // one skinned person (floor, judges)
        int avatar = 0, row = 0, frames = 1;
        float fps = 15, phase = 0, x = 0, y = 0, z = 0, yaw = 0, scale = 1;
        float upper[4] = {0, 0, 0, 0}, lower[4] = {0, 0, 0, 0};   // garment colour (linear), how much of it
        int cheerRow = -1, cheerFrames = 1; float cheerFps = 30, cheerAt = 2;   // clip he changes to when f.cheer > cheerAt
        bool shadow = true;               // stands on the hall floor: soft contact shadow
    };
    struct Range { int first = 0, count = 0; };   // index range of one level of detail
    void placeFloor(int venue);
    void placeStands(int venue);
    void makeStandShapes();
    void bakeImpostors();
    int poseRow(int avatar, const std::string& clip, int* frames, float* fps);   // poses the avatar once, returns its rows
    void drawFloor(const FrameCtx* f, const gfx::M4& vp, const gfx::V3& off, bool depthOnly);

    std::unique_ptr<PeopleData> data_;
    struct Place {                        // the people of one venue
        std::vector<Person> people;
        int spectators = 0, flags = 0;
        std::vector<gfx::V3> seats;       // for the flashes
        int flashes = 0;                  // cameras in the stands
        std::vector<EnvPiece> pieces;     // cameras and tripods
        GLuint standVao = 0, flagVao = 0;
    };
    Place places_[kVenues];
    Place* at_ = &places_[kWorlds];
    std::vector<Range> lod_[2];
    std::vector<int> layer_;              // texture array layer per avatar
    std::vector<float> bones_;            // skin matrices of all posed clips, 96 texels a row
    std::vector<std::pair<std::string, int>> rows_;   // "avatar/clip" -> first row
    std::vector<int> castFloor_, castStand_;          // avatars
    GLuint prog_ = 0, depthProg_ = 0, standProg_ = 0, flashProg_ = 0, blobProg_ = 0, flagProg_ = 0, propProg_ = 0, propDepthProg_ = 0;
    GLuint vao_ = 0, vbo_ = 0, ebo_ = 0, inst_ = 0, bonesTex_ = 0;
    GLuint texCol_[2] = {0, 0}, texMask_[2] = {0, 0};   // floor cast, stands
    GLuint impCol_ = 0, impNrm_ = 0, standQuad_ = 0, flashVao_ = 0, flashVbo_ = 0, flagGrid_ = 0, flagEbo_ = 0;
    int flagIndices_ = 0;
};
