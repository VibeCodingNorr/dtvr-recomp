// SPDX-License-Identifier: GPL-3.0-only
#include "drago_vehicle.hpp"

#include "rules.hpp"

#include <cstdlib>

namespace dtvr {

namespace {

// The records of the data segment (offset, delay, frames), names as rally.exe asks
// for them (the SBS files hold them in upper case).
const DragoAnimation kBikeUp{5, {"farup1", "farup2_6", "farup3_5", "farup4", "farup3_5", "farup2_6"}};     // 262A
const DragoAnimation kBikeRight{4, {"farrigt1", "farrigt2", "farrigt3", "farrigt4", "farrigt5", "farrigt6"}}; // 258E
const DragoAnimation kBikeDown{4, {"fardo1", "fardo2_6", "fardo3_5", "fardo4", "fardo3_5", "fardo2_6"}};   // 25DC
const DragoAnimation kBikeLeft{4, {"far1", "far2", "far3", "far4", "far5", "far6"}};                       // 253C
const DragoAnimation kBikeStandUp{4, {"farup1", "farup2_6", "farup3_5", "farup4", "farup3_5", "farup2_6"}}; // 2752
const DragoAnimation kBikeStandRight{6, {"farrigt2", "farrigt2", "farrigt1", "farrigt6", "farrigt6", "farrigt1"}}; // 26B6
const DragoAnimation kBikeStandDown{6, {"fardo1", "fardo2_6", "fardo3_5", "fardo4", "fardo3_5", "fardo2_6"}}; // 2704
const DragoAnimation kBikeStandLeft{5, {"far2", "far2", "far1", "far6", "far6", "far1"}};                   // 2664
const DragoAnimation kBoatUp{3, {"fabup1", "fabup2", "fabup3", "fabup4", "fabup5", "fabup6"}};             // 283C
const DragoAnimation kBoatRight{3, {"fabrigt1", "fabrigt2", "fabrigt3", "fabrigt4", "fabrigt5", "fabrigt6"}}; // 27F6
const DragoAnimation kBoatDown{3, {"fabdown1", "fabdown2", "fabdown3", "fabdown4", "fabdown5", "fabdown6"}}; // 288E
const DragoAnimation kBoatLeft{3, {"fableft1", "fableft2", "fableft3", "fableft4", "fableft5", "fableft6"}}; // 27A4
const DragoAnimation kBoatStandUp{3, {"fabup1"}};       // 28D6
const DragoAnimation kBoatStandRight{3, {"fabrigt1"}};  // 28C6
const DragoAnimation kBoatStandDown{3, {"fabdown1"}};   // 28E8
const DragoAnimation kBoatStandLeft{3, {"fableft1"}};   // 28B4
const DragoAnimation kCarUp{3, {"faup1", "faup2", "faup3", "faup4"}};             // 2970
const DragoAnimation kCarRight{3, {"farigt1", "farigt2", "farigt3", "farigt4"}};  // 2910
const DragoAnimation kCarDown{3, {"fadown1", "fadown2", "fadown3", "fadown4"}};   // 29A4
const DragoAnimation kCarLeft{3, {"faleft1", "faleft2", "faleft3", "faleft4"}};   // 2944
const DragoAnimation kHoverUp{3, {"fafup1", "fafup2", "fafup3", "fafup4"}};        // 2A34
const DragoAnimation kHoverRight{3, {"fafrigt1", "fafrigt2", "fafrigt3", "fafrigt4"}}; // 29DC
const DragoAnimation kHoverDown{3, {"fafdown1", "fafdown2", "fafdown3", "fafdown4"}}; // 2A6C
const DragoAnimation kHoverLeft{3, {"faf1", "faf2", "faf3", "faf4"}};              // 2A04
const DragoAnimation kRocketUp{3, {"rup1", "rup2", "rup3", "rup4"}};               // 2A94
const DragoAnimation kRocketRight{3, {"rright1", "rright2", "rright3", "rright4"}}; // 2AC8
const DragoAnimation kRocketDown{3, {"rdown1", "rdown2", "rdown3", "rdown4"}};     // 2AF8
const DragoAnimation kRocketLeft{3, {"rleft1", "rleft2", "rleft3", "rleft4"}};     // 2B28
const DragoAnimation kFigure[9] = {
    {0, {}},
    {3, {"fazup1", "fazup2", "fazup3", "fazup4", "fazup5", "fazup6"}},                 // 2DA0
    {3, {"fazriup1", "fazriup2", "fazriup3", "fazriup4", "fazriup5", "fazriup6"}},     // 2D5A
    {3, {"fazrigt1", "fazrigt2", "fazrigt3", "fazrigt4", "fazrigt5", "fazrigt6"}},     // 2D08
    {3, {"fazrido1", "fazrido2", "fazrido3", "fazrido4", "fazrido5", "fazrido6"}},     // 2CB6
    {3, {"fazdo1", "fazdo2_6", "fazdo3_5", "fazdo4", "fazdo3_5", "fazdo2_6"}},         // 2B6E
    {3, {"fazledo1", "fazledo2", "fazledo3", "fazledo4", "fazledo5", "fazledo6"}},     // 2BC0
    {3, {"fazleft1", "fazleft2", "fazleft3", "fazleft4", "fazleft5", "fazleft6"}},     // 2C12
    {3, {"fazleup1", "fazleup2", "fazleup3", "fazleup4", "fazleup5", "fazleup6"}}};    // 2C64
const DragoAnimation kBlimp[9] = {{0, {}},
    {0, {"zepup"}}, {0, {"zepriup"}}, {0, {"zepright"}}, {0, {"zeprido"}}, // 2DC2 2DD2 2DE4 2DF4
    {0, {"zepdown"}}, {0, {"zepledo"}}, {0, {"zepleft"}}, {0, {"zepleup"}}}; // 2E04 2E14 2E24 2E34

// Tables by direction 0..8 (null where the data segment holds 0).
using Table = std::array<const DragoAnimation*, 9>;
constexpr const DragoAnimation* N = nullptr;
const Table kBikeMove{N, &kBikeUp, N, &kBikeRight, N, &kBikeDown, N, &kBikeLeft, N};              // DS:3C0E
const Table kBoatMove{N, &kBoatUp, N, &kBoatRight, N, &kBoatDown, N, &kBoatLeft, N};              // DS:3C12
const Table kBikeStand{N, &kBikeStandUp, N, &kBikeStandRight, N, &kBikeStandDown, N, &kBikeStandLeft, N}; // DS:3B7E
const Table kBoatStand{N, &kBoatStandUp, N, &kBoatStandRight, N, &kBoatStandDown, N, &kBoatStandLeft, N}; // DS:3BA2
const Table kCar{N, &kCarUp, N, &kCarRight, N, &kCarDown, N, &kCarLeft, N};                       // DS:3C16 / 3BC6
const Table kHover{N, &kHoverUp, N, &kHoverRight, N, &kHoverDown, N, &kHoverLeft, N};             // DS:3C1A / 3BEA
const Table kRocket{N, &kRocketUp, N, &kRocketRight, N, &kRocketDown, N, &kRocketLeft, N};        // DS:3CCA
const Table kFigureTable{N, &kFigure[1], &kFigure[2], &kFigure[3], &kFigure[4], &kFigure[5], &kFigure[6],
                         &kFigure[7], &kFigure[8]};                                                // DS:3C1E
const Table kBlimpTable{N, &kBlimp[1], &kBlimp[2], &kBlimp[3], &kBlimp[4], &kBlimp[5], &kBlimp[6],
                        &kBlimp[7], &kBlimp[8]};                                                   // DS:3CD2

// RECOMP (round mp-net-parity6): every record once, its index the wire's (DragoAnimState).
const std::array<const DragoAnimation*, DragoAnimState::kRecords> kRecordIds{
    &kBikeUp, &kBikeRight, &kBikeDown, &kBikeLeft, &kBikeStandUp, &kBikeStandRight, &kBikeStandDown,
    &kBikeStandLeft, &kBoatUp, &kBoatRight, &kBoatDown, &kBoatLeft, &kBoatStandUp, &kBoatStandRight,
    &kBoatStandDown, &kBoatStandLeft, &kCarUp, &kCarRight, &kCarDown, &kCarLeft, &kHoverUp, &kHoverRight,
    &kHoverDown, &kHoverLeft, &kRocketUp, &kRocketRight, &kRocketDown, &kRocketLeft, &kFigure[0], &kFigure[1],
    &kFigure[2], &kFigure[3], &kFigure[4], &kFigure[5], &kFigure[6], &kFigure[7], &kFigure[8], &kBlimp[0],
    &kBlimp[1], &kBlimp[2], &kBlimp[3], &kBlimp[4], &kBlimp[5], &kBlimp[6], &kBlimp[7], &kBlimp[8]};

int32_t recordId(const DragoAnimation* r) {
    for (size_t i = 0; i < kRecordIds.size(); ++i)
        if (kRecordIds[i] == r) return int32_t(i);
    return -1;
}

constexpr int kStepX[9] = {0, 0, 1, 1, 1, 0, -1, -1, -1}; // DS:3D90
constexpr int kStepY[9] = {0, -1, -1, 0, 1, 1, 1, 0, -1}; // DS:3DA2
constexpr int kNear = 0x30;                               // three cells

bool isHover(const DragoAnimation* r) {
    return r == &kHoverUp || r == &kHoverRight || r == &kHoverDown || r == &kHoverLeft;
}

size_t idx(int dir) { return dir >= 0 && dir < 9 ? size_t(dir) : 0; }

} // namespace

void DragoTrail::clear() {
    // seg2:4CFF-4D21 fills all 1000 words with 0xFFFF before resetting DS:28 / 2A / 26.
    // cutLoop (seg2:4F40-4F4D) compares the word at the head before it checks for the end,
    // so a stale field left there from an earlier, longer trail would empty the trail.
    buffer_.fill(-1);
    head_ = tail_ = count_ = 0;
}

bool DragoTrail::push(int field) {
    if (!empty() && buffer_[size_t(head_ == 0 ? kSize - 1 : head_ - 1)] == field) return false;
    buffer_[size_t(head_)] = int16_t(field);
    head_ = head_ < kSize - 1 ? head_ + 1 : 0;
    ++count_;
    return true;
}

bool DragoTrail::pop() {
    if (empty()) return false;
    tail_ = tail_ < kSize - 1 ? tail_ + 1 : 0;
    --count_;
    return true;
}

int DragoTrail::front() const { return buffer_[size_t(tail_)]; }

int DragoTrail::back() const { return buffer_[size_t(head_ == 0 ? kSize - 1 : head_ - 1)]; }

bool DragoTrail::oneLeft() const { return tail_ == (head_ == 0 ? kSize - 1 : head_ - 1); }

void DragoTrail::cutLoop() {
    if (empty()) return;
    const int savedTail = tail_, savedCount = count_;
    const int16_t first = buffer_[size_t(tail_)];
    for (;;) {
        tail_ = tail_ < kSize - 1 ? tail_ + 1 : 0;
        --count_;
        if (buffer_[size_t(tail_)] == first) return; // the trail came back: skip the loop
        if (tail_ == head_) { tail_ = savedTail; count_ = savedCount; return; }
    }
}

int dragoDirection(int tx, int ty, int x, int y) {
    // Index sx * 4 + sy with s = 0 equal, 1 the target is larger, 2 smaller (seg2:AE8B).
    static constexpr int kTable[12] = {0, 5, 1, 0, 3, 4, 2, 0, 7, 6, 8, 0};
    const int sx = x == tx ? 0 : x < tx ? 1 : 2;
    const int sy = y == ty ? 0 : y < ty ? 1 : 2;
    return kTable[sx * 4 + sy];
}

void DragoVehicle::Running::set(const DragoAnimation* r) {
    if (r == record) return;
    record = r;
    ++selections;
    frame = 0;
    countdown = 0;
}

void DragoVehicle::Running::advance() { // seg2:B0D6: old value negative -> reload, next frame
    if (!record) return;
    if (countdown-- >= 0) return;
    countdown = record->delay;
    if (++frame >= int(record->frames.size())) frame = 0;
}

const char* DragoVehicle::Running::name() const {
    if (!record || record->frames.empty()) return nullptr;
    return record->frames[size_t(frame) % record->frames.size()];
}

namespace {
// seg2:46C8: the field's cell inflated by three cells meets the view in cells.
bool nearView(const Field& f, const DragoView& view) {
    const int left = view.left >> 4, top = view.top >> 4;
    const int right = (view.left + view.width) >> 4, bottom = (view.top + view.height) >> 4;
    return f.x - 3 < right && left < f.x + 4 && f.y - 3 < bottom && top < f.y + 4;
}

bool searchStart(const Board& board, int field, int startSide, const DragoView& view,
                 std::vector<bool>& seen, int& found) {
    for (int i = 0; i < 4; ++i) { // seg2:45C1
        if (found >= 0) return true;
        const int next = board.fields[size_t(field)].next[size_t((i + startSide) & 3)];
        if (next == Field::kNone) continue;
        if (!nearView(board.fields[size_t(next)], view)) {
            found = next;
        } else if (!seen[size_t(next)]) {
            seen[size_t(next)] = true;
            searchStart(board, next, startSide, view, seen, found);
        }
    }
    return found >= 0;
}
} // namespace

int dragoStartField(const Board& board, int holderField, int startSide, const DragoView& view) {
    if (holderField < 0 || size_t(holderField) >= board.fields.size()) return -1;
    std::vector<bool> seen(board.fields.size(), false); // DS:1E
    seen[size_t(holderField)] = true;
    int found = -1;
    searchStart(board, holderField, startSide, view, seen, found);
    return found;
}

void DragoVehicle::place(int form, int holderX, int holderY, int holderFacing, int holderField,
                         const Board& board, const CellProperties& cell) {
    static constexpr int kBehind[5] = {0, 2, 3, 0, 1}; // [bp-0xE..-0xB] by the facing 1-4
    static constexpr int kSideX[4] = {0, 48, 0, -48}, kSideY[4] = {-48, 0, 48, 0}; // DS:3D7C / 3D84
    int side = kBehind[holderFacing >= 1 && holderFacing <= 4 ? holderFacing : 0];
    if (holderField >= 0 && size_t(holderField) < board.fields.size())
        for (int i = 0; i < 4 && board.fields[size_t(holderField)].next[size_t(side)] == Field::kNone; ++i)
            side = side < 3 ? side + 1 : 0;
    form_ = form;
    switchSprites_.clear();
    x_ = holderX + kSideX[side];
    y_ = holderY + kSideY[side];
    placed_ = true;
    hop_ = 0;
    height_ = 0;
    const uint32_t selections = main_.selections + second_.selections + 1; // frames from 0 again
    main_ = Running{};
    second_ = Running{};
    main_.selections = selections;
    const int dir = 2 * side + 1; // the stand tables are read at d * 8 + 4 (seg2:9E2B ff.)
    const bool water = (cell(holderX >> 4, holderY >> 4) & 0x08) != 0;
    if (form == 0) {
        main_.set((water ? kBoatStand : kBikeStand)[size_t(dir)]);
    } else if (form == 1) {
        main_.set((water ? kHover : kCar)[size_t(dir)]);
        if (water) hop_ = 2, height_ = 0x18; // seg2:9E8A
    } else {
        main_.set(&kBlimp[4]); // seg2:9EB2: DS:2DF4 until the first step
    }
}

bool DragoVehicle::route(int from, int to, const Board& board) {
    const std::vector<int> path = fieldRoute(board, from, to); // without the mask DS:A10F
    if (path.empty() || path.size() >= size_t(DragoTrail::kSize)) return false;
    trail_.clear();
    for (int f : path) trail_.push(f);
    if (trail_.count() > 1) { // seg2:9AA0: skip the first field when he is in line with it
        const Field& a = board.fields[size_t(from)];
        const Field& b = board.fields[size_t(path[1])];
        if (b.x == a.x) {
            if (a.x == x_ >> 4) trail_.pop();
        } else if (b.y == a.y) {
            if (a.y == y_ >> 4) trail_.pop();
        }
    }
    return true;
}

bool DragoVehicle::startFormChange(int newForm, int startSide, const DragoContext& ctx) {
    if (!placed_ || newForm == form_ || travelling()) return false; // one travel at a time (seg2:B454)
    startField_ = dragoStartField(ctx.board, ctx.holderField, startSide, ctx.view);
    if (startField_ < 0 || !route(ctx.holderField, startField_, ctx.board)) return false;
    travel_ = Travel::Leaving; // DS:9CFE = 1, DS:9566 = 0, DS:94EC = the new form
    pendingForm_ = newForm;
    return true;
}

bool DragoVehicle::startHandOver(int fromField, const DragoContext& ctx) {
    if (!placed_ || travelling() || !route(fromField, ctx.holderField, ctx.board)) return false; // seg2:B55E
    travel_ = Travel::HandOver; // DS:9566 = 2, DS:94EC = 0xFF
    pendingForm_ = -1;
    return true;
}

void DragoVehicle::complete(const DragoContext& ctx) {
    if (travel_ == Travel::Leaving && pendingForm_ >= 0) {
        if (route(startField_, ctx.holderField, ctx.board)) { // seg2:990B: back to the holder
            form_ = pendingForm_;
            pendingForm_ = -1;
            travel_ = Travel::Returning;
            step(ctx);      // seg2:992F (seg2:9BAE loads the new form's sprites first)
            frameEntry();   // seg2:9934: AF38 enters the new form's frame and counts once
            return;
        }
    } else if (travel_ == Travel::Leaving) {
        return; // DS:9566 = 0 with nothing pending: rally.exe keeps waiting
    }
    travel_ = Travel::None; // DS:9CFE = 0, DS:96A0 = 1
    pendingForm_ = -1;
}

bool DragoVehicle::visible(const DragoView& view) const {
    const int top = form_ == 2 ? y_ - 0x28 : y_;
    return x_ < view.left + view.width + 5 && view.left - 5 < x_ + 0x40 && top < view.top + view.height + 5
        && view.top - 5 < y_ + 0x40;
}

int DragoVehicle::towardsField(int field, const Board& board) const {
    if (field < 0 || size_t(field) >= board.fields.size()) return 0;
    const Field& f = board.fields[size_t(field)];
    return dragoDirection(f.x * 16, f.y * 16, x_, y_);
}

void DragoVehicle::setMain(const DragoAnimation* record) {
    if (!record) return; // seg2:AC9D
    main_.set(record);
    if (isHover(record)) { // seg2:AB09: a hop starts when he moves
        if (hop_ == 0 && dir_ != 0) {
            hop_ = 1;
            height_ = 0;
            face_ = dir_;
        }
    } else {
        hop_ = 0;
        height_ = 0;
    }
}

bool DragoVehicle::checkLanding(int dir, const CellProperties& cell) {
    if (hop_ != 2) return false;
    const int cx = x_ >> 4, cy = y_ >> 4, ax = x_ & ~15, ay = y_ & ~15;
    uint16_t ahead = 0;
    switch (dir) { // seg2:AB6C ff.: the cell three ahead and the landing point
    case 1: landX_ = ax, landY_ = ay - 0x30, ahead = cell(cx, cy - 3); break;
    case 3: landX_ = ax + 0x30, landY_ = ay, ahead = cell(cx + 3, cy); break;
    case 5: landX_ = ax, landY_ = ay + 0x30, ahead = cell(cx, cy + 3); break;
    case 7: landX_ = ax - 0x30, landY_ = ay, ahead = cell(cx - 3, cy); break;
    default: break;
    }
    if (!((ahead & 0x01) && (ahead & 0x02))) return false;
    hop_ = 3;
    face_ = dir_;
    return true;
}

void DragoVehicle::follow(int dx, int dy, const DragoContext& ctx) {
    const int hx = ctx.holderX, hy = ctx.holderY;
    if (form_ == 2) { // seg2:A9F3: straight at the holder; note the 3 for y (seg2:A9FB)
        dir_ = dragoDirection(hx, hy, x_, y_);
        setMain(kFigureTable[idx(dir_)]);
        const DragoAnimation* blimp = kBlimpTable[idx(dir_)];
        if (dx > kNear || dy > 3) {
            second_.set(blimp);
            face_ = dir_;
        } else {
            if (blimp) second_.set(blimp);
            face_ = dir_;
            dir_ = 0;
        }
        return;
    }
    if (form_ == 1 && (hop_ == 1 || hop_ == 3)) { // seg2:A732: rising or landing goes straight on
        dir_ = face_;
        return;
    }
    if (trail_.oneLeft() && dx < 4 && dy < 4) trail_.clear(); // seg2:A5C4
    const bool far = dx > kNear || dy > kNear;
    if (trail_.oneLeft() && far) {
        face_ = 0;
        dir_ = towardsField(trail_.front(), ctx.board);
    } else if (trail_.empty() && far) {
        if (travel_ != Travel::None) complete(ctx); // seg2:A645
        face_ = 0;
        dir_ = dragoDirection(hx, hy, x_, y_);
    } else if (trail_.empty()) {
        dir_ = 0;
        face_ = dragoDirection(hx, hy, x_, y_);
    } else if (!trail_.oneLeft()) {
        face_ = 0;
        dir_ = towardsField(trail_.front(), ctx.board);
    } else if (face_ == 0) {
        face_ = dir_;
        dir_ = 0;
    }
}

void DragoVehicle::travelStep(int dx, int dy, const DragoContext& ctx) {
    const bool near = dx <= kNear && dy <= kNear;
    if (form_ == 2) { // seg2:A8BB
        if (travel_ == Travel::Leaving) { // straight at the route's end, the start field
            dir_ = towardsField(trail_.back(), ctx.board);
            setMain(kFigureTable[idx(dir_)]);
            second_.set(kBlimpTable[idx(dir_)]);
            face_ = dir_;
            if (dir_ == 0) complete(ctx);
        } else if (near) { // seg2:A961: done when near (the direction stays)
            complete(ctx);
        } else { // straight at the holder
            dir_ = dragoDirection(ctx.holderX, ctx.holderY, x_, y_);
            setMain(kFigureTable[idx(dir_)]);
            second_.set(kBlimpTable[idx(dir_)]);
            face_ = dir_;
        }
        return; // form 2 has no frame choice in seg2:A0A5 (seg2:A53F)
    }
    if (travel_ == Travel::Leaving) { // seg2:A109 / A254: along the route, then the switch
        if (trail_.empty()) complete(ctx); // the new form takes its own step (seg2:992F)
        face_ = 0;
        dir_ = towardsField(trail_.front(), ctx.board);
        return;
    }
    if (near) complete(ctx); // seg2:A154 / A29F
    follow(dx, dy, ctx);
}

void DragoVehicle::step(const DragoContext& ctx) {
    trail_.cutLoop(); // seg2:A0B9
    const int dx = std::abs(x_ - ctx.holderX), dy = std::abs(y_ - ctx.holderY);
    // seg2:A100 / A24B / A53F choose the branch by DS:9CFD before the step: when the
    // step ends the leaving travel (seg2:A126 / A271 -> 98D0 switches the form and steps
    // the new one), the old form's frame choice still runs and sets an old-form record.
    // Its frames are not in the newly loaded set (seg2:9BAE), so nothing is drawn for it
    // (seg6:406D, seg2:3DB0) until a later step replaces it.
    const int branch = form_;
    if (travel_ != Travel::None) travelStep(dx, dy, ctx);
    else follow(dx, dy, ctx);
    const CellProperties& cell = ctx.cell;
    const int cx = x_ >> 4, cy = y_ >> 4;
    if (branch == 0) { // seg2:A1A6: bicycle, or boat on water (bit 8)
        const bool water = (cell(cx, cy) & 0x08) != 0;
        if (dir_) {
            setMain((water ? kBoatMove : kBikeMove)[idx(dir_)]);
        } else if (face_) {
            setMain((water ? kBoatStand : kBikeStand)[idx(face_)]);
            face_ = 0;
        }
    } else if (branch == 1) { // seg2:A2F1: the car on roads, hovering over sea routes (6)
        std::array<uint16_t, 9> around{}; // [bp-0x18 + 2 dir]: own cell and the four sides
        around[0] = cell(cx, cy);
        around[1] = cell(cx, cy - 1);
        around[3] = cell(cx + 1, cy);
        around[5] = cell(cx, cy + 1);
        around[7] = cell(cx - 1, cy);
        auto choose = [&](uint16_t props, int dir, bool rockets) {
            if ((props & 0x06) == 0x06) {
                setMain(kHover[idx(dir)]);
                second_.set(nullptr);
            } else {
                setMain(kCar[idx(dir)]);
                second_.set(rockets ? kRocket[idx(dir)] : nullptr);
            }
        };
        const bool aligned = (x_ & 15) == 0 && (y_ & 15) == 0; // seg2:B255
        if (aligned) {
            if (dir_) {
                if (around[0] & 0x01) {
                    const uint16_t next = around[idx(dir_)];
                    if (next & 0x02) choose(next, dir_, true);
                } else {
                    checkLanding(dir_, cell);
                }
            } else if (face_) {
                choose(around[idx(face_)], face_, false);
            }
        } else if (dir_) {
            if (around[0] & 0x02) choose(around[0], dir_, true);
        } else if (face_) {
            choose(around[idx(face_)], face_, false);
        }
    }
    x_ += kStepX[idx(dir_)]; // seg2:A55C
    y_ += kStepY[idx(dir_)];
    if (!trail_.empty() && towardsField(trail_.front(), ctx.board) == 0) trail_.pop(); // seg2:A58D
}

void DragoVehicle::movePass(const DragoContext& ctx) {
    if (!placed_) return;
    switchSprites_.clear(); // seg2:3EB0 empties the sprite list after each pass (seg2:4223)
    // seg2:9F96: while travelling out of sight he moves at once until he can be seen.
    for (int guard = 0; travelling() && !visible(ctx.view) && guard < 20000; ++guard) step(ctx);
    if (travelling()) {
        steps_ = 3; // seg2:9FC8
    } else if (form_ == 2) { // seg2:A016: three steps when far, else two
        steps_ = std::abs(x_ - ctx.holderX) > 0x90 || std::abs(y_ - ctx.holderY) > 0x90 ? 3 : 2;
    } else if (steps_ == 3) { // seg2:9FE3
        if (trail_.count() >= 2) steps_ = 4;
    } else if (trail_.count() <= 1) {
        steps_ = 3;
    }
    for (int i = 0; i < steps_; ++i) step(ctx);
    hopPass(); // seg2:AF38 from seg2:4F7D
}

void DragoVehicle::frameEntry() {
    hopPass();
    for (const Sprite& s : sprites()) switchSprites_.push_back(s); // seg2:B046 / B208 into DS:8D90
    animatePass();                                                // seg2:B0D6 / B21C
}

void DragoVehicle::hopPass() {
    if (form_ != 1) return;
    if (hop_ == 1) { // seg2:AFA9: rise by 2 to 0x18, then hover in place
        if (height_ < 0x18) height_ += 2;
        if (height_ >= 0x18) dir_ = 0, face_ = 0, hop_ = 2;
    }
    if (hop_ == 3) { // seg2:AFDA: sink by 2, then land on the point AB49 chose
        if (height_ > 0) height_ -= 2;
        if (height_ == 0) {
            hop_ = 0;
            dir_ = 0;
            face_ = 0;
            x_ = landX_;
            y_ = landY_;
        }
    }
}

void DragoVehicle::animatePass() {
    main_.advance();
    second_.advance();
}

DragoAnimState DragoVehicle::animState() const {
    DragoAnimState s;
    s.mainRecord = recordId(main_.record), s.mainFrame = main_.frame, s.mainCountdown = main_.countdown;
    s.secondRecord = recordId(second_.record), s.secondFrame = second_.frame, s.secondCountdown = second_.countdown;
    return s;
}

bool DragoVehicle::adoptAnimation(const DragoAnimState& s) {
    if (!s.valid() || !s.sameRecords(animState())) return false;
    const auto take = [](Running& r, int frame, int countdown) {
        const int frames = r.record ? int(r.record->frames.size()) : 0;
        r.frame = frames > 0 ? frame % frames : 0;
        r.countdown = countdown;
    };
    take(main_, s.mainFrame, s.mainCountdown);
    take(second_, s.secondFrame, s.secondCountdown);
    return true;
}

std::vector<DragoVehicle::Sprite> DragoVehicle::sprites() const {
    std::vector<Sprite> out;
    if (!placed_) return out;
    if (const char* n = main_.name()) { // seg2:B017 ff.
        if (form_ == 0) out.push_back({n, x_, y_ - 10, true});               // seg2:B020: flag 1
        else if (form_ == 1) out.push_back({n, x_, y_ - height_ + 2, true}); // seg2:B05A: flag 1
        else out.push_back({n, x_ - 5, y_ - 0x2D, false});                   // seg2:B098: flag 0
    }
    if (const char* n = second_.name()) { // seg2:B153 ff.: rockets beside the car, else the blimp
        int sx = x_ - 5, sy = y_ - 0x55;
        const bool rockets = second_.record == &kRocketUp || second_.record == &kRocketRight
                             || second_.record == &kRocketDown || second_.record == &kRocketLeft;
        if (second_.record == &kRocketUp) sx = x_ + 0x10, sy = y_ + 0x1C;
        else if (second_.record == &kRocketRight) sx = x_ - 7, sy = y_ + 0x12;
        else if (second_.record == &kRocketDown) sx = x_ + 0x10, sy = y_ - 4;
        else if (second_.record == &kRocketLeft) sx = x_ + 0x2A, sy = y_ + 0x12;
        out.push_back({n, sx, sy - height_, rockets}); // flag [bp-0x10]: 1, the blimp 0 (seg2:B111 / B1DB)
    }
    return out;
}

void DragoTrailFeed::apply(int pass, DragoVehicle& drago) {
    std::vector<Entry> later;
    for (const Entry& e : queue_) {
        if (e.pass > pass) later.push_back(e);
        else if (!drago.travelling()) drago.trail().push(e.field);
    }
    queue_.swap(later);
}

void DragoTrailFeed::endFrame(int passes) {
    for (Entry& e : queue_) e.pass = e.pass > passes ? e.pass - passes : 0;
}

} // namespace dtvr
