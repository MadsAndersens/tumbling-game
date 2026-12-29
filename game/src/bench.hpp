// The setup under the player's hands in the freestyle builder: pieces are picked from the
// cards or off the floor, put down in the row, pulled longer or higher, and taken away.
// It is told where the mouse points as a ray through the hall. It knows no window and draws
// nothing: builder.cpp does, and tests/bench_test.cpp plays the mouse.
//
// Frame: x along the pass from the front of the setup, y = left, z = up from the hall floor.
#pragma once
#include <string>
#include <vector>
#include "gfx.hpp"
#include "tumble/setup.hpp"

struct Ray {
    gfx::V3 from, dir;
    bool onLevel(float z, gfx::V3& hit) const;                // where it meets that height; false if (nearly) never
};

class Bench {
public:
    enum class Grip { None, Shelf, Piece, Length, Height };   // what the mouse is on, or has hold of
    static constexpr int kShelf = 4, kMostPieces = 12;
    static tumble::PieceKind shelf(int i);

    void open(const tumble::Setup& s);
    const tumble::Setup& setup() const { return setup_; }     // as it would be if he let go now
    int chosen() const { return chosen_; }                    // -1: none (it is in his hand, away from the row)
    int id(int i) const { return ids_[size_t(i)]; }           // stays with a piece when it moves

    static bool canStretch(const tumble::Piece& p) { return tumble::pieceSpec(p.kind).stepLength > 0; }
    static bool canRaise(const tumble::Piece& p) { return tumble::pieceSpec(p.kind).stepHeight > 0; }
    double topOf(int i) const { return i == 0 && setup_.runOnFloor() ? 0 : setup_.pieces[size_t(i)].height; }

    // The mouse. `on`, `at`: what of the screen's own things it is on (a card, a grip of the chosen
    // piece); else the piece the ray meets counts. True: the hall looks different now.
    bool point(const Ray& r, Grip on = Grip::None, int at = -1);
    bool press();
    bool release();
    bool cancel();                                            // back to how it was before he took hold
    Grip under() const { return grip_ != Grip::None ? grip_ : hover_; }
    int hovered() const { return hover_ == Grip::None ? -1 : at_; }   // number of the piece, or of the card
    bool holding() const { return grip_ != Grip::None || carrying_; }

    // A piece in his hand. One from a card stays there without the button, until it is put down.
    bool carrying() const { return carrying_; }
    bool isNew() const { return new_; }
    bool inRow() const { return chosen_ >= 0; }               // near enough to the row: it has its place there
    const tumble::Piece& carried() const { return held_; }
    int carriedId() const { return heldId_; }
    gfx::V3 carriedAt() const { return hand_; }               // middle of its front edge, on the floor

    // The same without a mouse
    void choose(int i);
    bool add(tumble::PieceKind k, int before);
    bool remove(int i);
    bool stretch(int i, int steps);
    bool raise(int i, int steps);
    bool undo();
    bool canUndo() const { return !undo_.empty(); }

    // Whether there is room for one of these, and why not, in words for the player.
    std::string noRoom(tumble::PieceKind k) const { return noRoomIn(holding() ? before_ : setup_, k); }

private:
    static std::string noRoomIn(const tumble::Setup& s, tumble::PieceKind k);
    bool end(int i) const { return i == 0 || i + 1 == int(setup_.pieces.size()); }   // run-up and mat keep their places
    int pieceOn(const Ray& r) const;
    void look();
    bool pickUp();
    bool show();
    bool putDown();
    bool settle();
    bool length(int i, double metres);
    bool height(int i, double metres);

    tumble::Setup setup_, before_, rest_;                     // rest_: without the piece in his hand
    std::vector<int> ids_, idsBefore_, restIds_;
    std::vector<tumble::Setup> undo_;
    int nextId_ = 0, chosen_ = 0;

    Ray ray_;
    Grip on_ = Grip::None, hover_ = Grip::None, grip_ = Grip::None;
    int onAt_ = -1, at_ = -1, card_ = -1;
    bool carrying_ = false, new_ = false;
    tumble::Piece held_;
    int heldId_ = -1;
    gfx::V3 hand_, down_, off_;                               // down_: where he took hold; off_: from there to the front edge
    double was_ = 0;                                          // length or height when he took hold of it
};
