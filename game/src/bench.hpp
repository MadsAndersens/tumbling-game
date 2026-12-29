// The workbench of the freestyle builder: the setup from the side, and what the mouse and
// the keys do to it. Pieces are dragged in from a shelf, moved, pulled longer or higher,
// and dragged off to take them away. It knows no window and draws nothing: builder.cpp
// does, and tests/bench_test.cpp plays the mouse.
#pragma once
#include <string>
#include <vector>
#include "tumble/setup.hpp"

class Bench {
public:
    struct Box {
        float x = 0, y = 0, w = 0, h = 0;
        bool has(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    };
    enum class Grip { None, Shelf, Piece, Length, Height };   // what the mouse is on, or has hold of
    static constexpr int kShelf = 4, kMostPieces = 12;
    static tumble::PieceKind shelf(int i);

    void open(const tumble::Setup& s);
    const tumble::Setup& setup() const { return setup_; }     // as it would be if he let go now
    int chosen() const { return chosen_; }                    // -1: none (it is in his hand, off the floor)
    int id(int i) const { return ids_[size_t(i)]; }           // stays with a piece when it moves

    // Where things are on the screen (pixels, y down). floor: the hall floor, from the start
    // of the setup to where the hall ends; `top`: above it a piece is off the bench.
    void place(Box floor, float top, const Box (&shelf)[kShelf], float unit);
    float x(double metres) const { return floor_.x + float(metres) * along_; }
    float along() const { return along_; }                    // pixels to a metre
    float up() const { return up_; }                          // ... in height, which is drawn larger
    Box piece(int i) const;
    Box lengthGrip(int i) const;                              // empty if it has one size only
    Box heightGrip(int i) const;

    // The mouse. True: the setup looks different now.
    bool move(float px, float py);
    bool press();
    bool release();
    bool cancel();                                            // back to how it was before he took hold
    Grip under() const { return grip_ != Grip::None ? grip_ : hover_; }
    int hovered() const { return hover_ == Grip::None ? -1 : at_; }   // number of the piece, or of the shelf
    bool holding() const { return grip_ != Grip::None; }
    bool carrying() const { return carrying_; }               // a piece hangs on the mouse
    bool fromShelf() const { return grip_ == Grip::Shelf; }
    const tumble::Piece& carried() const { return held_; }
    Box carriedAt() const;
    int carriedId() const { return heldId_; }

    // The same without a mouse
    void choose(int i);
    bool add(tumble::PieceKind k, int before);
    bool remove(int i);
    bool stretch(int i, int steps);
    bool raise(int i, int steps);
    bool replace(const tumble::Setup& s);                     // another setup under the same name
    bool undo();
    bool canUndo() const { return !undo_.empty(); }

    // Whether there is room for one of these, and why not, in words for the player.
    std::string noRoom(tumble::PieceKind k) const { return noRoomIn(holding() ? before_ : setup_, k); }

private:
    static std::string noRoomIn(const tumble::Setup& s, tumble::PieceKind k);
    bool end(int i) const { return i == 0 || i + 1 == int(setup_.pieces.size()); }   // run-up and mat keep their places
    void look();
    bool show();
    bool settle();
    bool length(int i, double metres);
    bool height(int i, double metres);

    tumble::Setup setup_, before_, rest_;                     // rest_: without the piece in his hand
    std::vector<int> ids_, idsBefore_, restIds_;
    std::vector<tumble::Setup> undo_;
    int nextId_ = 0, chosen_ = 0;

    Box floor_, shelf_[kShelf];
    float top_ = 0, unit_ = 1, along_ = 1, up_ = 1;

    float mx_ = -1, my_ = -1, downX_ = 0, downY_ = 0;
    Grip hover_ = Grip::None, grip_ = Grip::None;
    int at_ = -1;
    bool carrying_ = false;
    tumble::Piece held_;
    int heldId_ = -1;
    float offX_ = 0, offY_ = 0;                               // from the mouse to the piece's left end and to the floor
    double was_ = 0;                                          // length or height when he took hold of it
};
