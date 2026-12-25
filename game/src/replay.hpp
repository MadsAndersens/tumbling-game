// The replay of a pass as television shows it: cuts between cameras, the big
// saltos slowed down, the hardest one again from another side. The viewer can
// take over speed and camera, stop and wind.
#pragma once
#include <vector>
#include "save.hpp"
#include "scene.hpp"

class ReplayShow {
public:
    enum View { Side, Ahead, Low, Behind, Mat, Around, kViews };
    static const char* viewName(int v);

    // loop: keeps running (behind the title screen), without slow motion at the end
    void start(const Recording* r, bool loop);
    void stop() { rec_ = nullptr; }
    bool running() const { return rec_ != nullptr; }
    bool over() const { return over_; }
    bool fell() const { return rec_ && rec_->out.crashed; }

    Sample step(double dt);          // moves on by dt wall seconds
    Camera camera(const Sample& s, double dt);

    void pause() { paused_ = !paused_; }
    bool paused() const { return paused_; }
    void wind(double seconds);       // pass time
    void faster(int d);              // steps of the speed; the cuts stay
    void nextView();                 // automatic -> each view -> automatic
    double speed() const;
    int view() const { return view_; }
    double time() const { return t_; }
    bool second() const { return shot_ >= repeat_; }   // the hardest skill once more
    double from() const { return shots_.empty() ? 0 : shots_.front().t0; }
    double to() const { return end_; }

private:
    struct Shot { double t0, t1, speed; int view; };
    const Recording* rec_ = nullptr;
    std::vector<Shot> shots_;
    size_t shot_ = 0, repeat_ = 0;
    double t_ = 0, end_ = 0, own_ = 0;   // own_: speed the viewer chose (0 = as cut)
    int view_ = -1, shownView_ = -1;
    bool paused_ = false, loop_ = false, over_ = false;
    gfx::V3 focus_;
    double around_ = 0;
};
