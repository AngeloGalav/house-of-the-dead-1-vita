// The PS Vita's Gallery and its Cut-scenes page (docs/vita.md), in the look of its menus (frontend_vita.cpp): the
// categories as tabs along the top, a list at the left, the model in the middle, what it is at the right, or its settings
// in the same place (Triangle). Every function is on a button the console has: the Remake page (gallery_re.cpp) has the
// zoom, the categories and the first view on L2 / R2 / L3 / R3. The host sends the buttons here (vitaGalleryKey)
#include "game/frontend.h"

#include "game/lang.h"
#include "util/utf8.h"

#include <algorithm>
#include <cmath>

namespace hotd::game {

namespace {
constexpr uint32_t kText = 0xD8D0C8, kLit = 0xFFF6EC, kOff = 0x6A625C, kDim = 0x9A928A, kRed = 0xB0140C, kDark = 0x0B0707;
constexpr int kEdge = 28, kTabY = 12, kTabH = 30, kTop = 56, kBottom = 424, kRow = 26, kListRows = 14;
constexpr float kBodyH = 14.0f;
constexpr bool kScenesTab = false;   // the Cut-scenes page, left out for now
}

// a list's or the settings' row: user 1 the current one, 2 not available, 4 a heading
void Frontend::vGalRow(Widget& w)
{
    int x, y, ww, hh;
    absRect(w, x, y, ww, hh);
    const float fx = float(x), fy = float(y), fw = float(ww), fh = float(hh);
    const bool cur = (w.user & 1) != 0, off = (w.user & 2) != 0;
    if (w.user & 4) {
        rText(w.text, fx, fy + (fh - 13.0f) / 2, 13.0f, tint(0xE0261C), 0, 0.0f, 0, kTxShadow);
        return;
    }
    if (cur) {
        vFill(fx, fy, fw, fh, tint(kRed), 0.95f, 0.35f);
        vFill(fx, fy, 3.0f, fh, kLit, 0.95f, 0.95f);
    }
    const uint32_t col = off ? kOff : cur ? kLit : kText;
    float th = 15.0f, room = fw - 18.0f;
    if (w.value.empty()) {
        if (const float tw = rTextWidth(w.text, th); tw > room) th = std::max(12.0f, th * room / tw);
        const std::string s = util::utf8Fit(T(w.text), "..", [&](const std::string& t) { return rTextWidthRaw(t, th) <= room; });
        const RawText raw(this);
        rText(s, fx + 10.0f, fy + (fh - th) / 2, th, col, 0, 0.0f, 0, kTxShadow);
        return;
    }
    th = 14.0f;
    rText(w.text, fx + 10.0f, fy + (fh - th) / 2, th, col, 0, 0.0f, 0, kTxShadow);
    room -= rTextWidth(w.text, th) + 10.0f;
    const std::string v = util::utf8Fit(T(w.value), "..", [&](const std::string& t) { return rTextWidthRaw(t, th) <= room; });
    const RawText raw(this);
    rText(v, fx + fw - 8.0f, fy + (fh - th) / 2, th, col, 2, 0.0f, 0, kTxShadow);
}

// the page's root: the columns' dark grounds, under every widget
void Frontend::vGalGround(Widget&)
{
    for (const VGalPlate& p : vGalPlates_) vFill(float(p.x), float(p.y), float(p.w), float(p.h), kDark, p.a, p.a);
}

std::vector<std::string> Frontend::vGalWrap(const std::string& in, float h, float width)
{
    const std::string s = T(in);
    const RawText raw(this);
    if (lang::active()) return lang::wrapBy(s, width, [&](const std::string& t) { return rTextWidthRaw(t, h); });
    std::vector<std::string> out;
    std::string line;
    for (size_t p = 0; p < s.size();) {
        const size_t e = std::min(s.find(' ', p), s.size());
        const std::string word = s.substr(p, e - p), t = line.empty() ? word : line + " " + word;
        p = e + 1;
        if (word.empty()) continue;
        if (!line.empty() && rTextWidth(t, h) > width) out.push_back(line), line = word;
        else line = t;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

// lines of text down from y, none past `bottom`; the y after them
int Frontend::vGalLines(const std::string& s, int x, int y, int w, float h, uint32_t rgb, int bottom)
{
    const int step = int(h * 1.4f);
    std::vector<std::string> ls = vGalWrap(s, h, float(w));
    const size_t fit = size_t(std::max(0, (bottom - y) / step));
    if (ls.size() > fit) {
        ls.resize(fit);
        if (!ls.empty()) ls.back() += " ..";
    }
    for (const std::string& l : ls) {
        rWidget(x, y, w, int(h), &Frontend::drawRText, l)->user = int(rgb);
        y += step;
    }
    return y;
}

void Frontend::vGalTabs(const std::vector<std::string>& cats, int current)
{
    const int n = int(cats.size()) + (kScenesTab ? 1 : 0), cap = 34, x0 = kEdge + cap, w = (cw_ - 2 * x0) / n;
    for (int k = 0; k < n; ++k) {
        Widget* t = rWidget(x0 + k * w, k == current ? kTabY - 6 : kTabY, w, k == current ? kTabH + 6 : kTabH, &Frontend::drawRTab,
                            k == int(cats.size()) ? "Cut-scenes" : cats[size_t(k)]);
        t->user = k == current ? 1 : 0;
        if (k != current) setHandlers(t, [this, k](Widget&) { vGalCategory(k); }, &Frontend::hitRect);
    }
    for (int k = 0; k < 2; ++k) {
        Widget* b = rWidget(k ? cw_ - kEdge - 26 : kEdge, kTabY + 2, 26, 26, &Frontend::drawRPrompt, "");
        b->value = k ? "|RB" : "|LB";
    }
}

void Frontend::vGalPrompts(const std::vector<std::pair<std::string, std::string>>& ps, const std::string& hint)
{
    int x = cw_ - kEdge;
    for (size_t k = ps.size(); k-- > 0;) {
        const int caps = ps[k].first == "Start" ? 46 : 24, w = caps + 8 + int(std::ceil(rTextWidth(ps[k].second, 15.0f))) + 2;
        x -= w;
        Widget* b = rWidget(x, kHeight - 34, w, 26, &Frontend::drawRPrompt, ps[k].second);
        b->value = "|" + ps[k].first;
        b->fitW = caps;
        if (ps[k].first == "B") b->tag = 1;
        x -= 16;
    }
    if (!hint.empty()) rWidget(kEdge, kHeight - 28, x - kEdge, 13, &Frontend::drawRText, hint)->user = int(kDim);
}

void Frontend::vGalSettings(int x, int y, int w)
{
    const int n = int(vGalRows_.size());
    vGalRow_ = std::clamp(vGalRow_, 0, std::max(0, n - 1));
    for (int i = 0; i < n && !vGalRows_[size_t(vGalRow_)].on; ++i) vGalRow_ = (vGalRow_ + 1) % n;   // (not on a grey one)
    for (int i = 0; i < n; ++i) {
        const VGalRow& r = vGalRows_[size_t(i)];
        const bool cur = i == vGalRow_ && r.on;
        Widget* o = rWidget(x, y + i * kRow, w, kRow - 2, &Frontend::vGalRow, r.label);
        o->value = r.value.empty() ? " " : cur && r.on ? "< " + r.value + " >" : r.value;
        o->user = (cur ? 1 : 0) | (r.on ? 0 : 2);
        setHandlers(o, [this, i](Widget&) {
            if (vGalRow_ == i) vitaGalleryKey(VGalKey::Right);
            else vGalRow_ = i, vGalRebuild();
        }, &Frontend::hitRect);
    }
}

void Frontend::vGalRebuild() { screen_ == 19 ? screenScenes() : screenGallery(); }

// k: a category, or after the last the Cut-scenes page
void Frontend::vGalCategory(int k)
{
    walking_ = false;
    vGalSet_ = false, vGalRow_ = 0, vGalZoom_ = 0;
    const int n = std::max(1, vGalCats_);
    const int tabs = n + (kScenesTab ? 1 : 0);
    k = (k + tabs) % tabs;
    if (k == n) {
        if (screen_ == 17 && onGallery) onGallery(17);
        screenScenes();
        return;
    }
    if (screen_ == 19 && openGallery) {
        const auto og = openGallery;
        og();
        if (screen_ != 17) return;   // (it could not be opened)
    }
    if (onGallery) onGallery(100 + k);
    screenGallery();
}

void Frontend::vitaGallery(const GalleryText& g)
{
    remakePage(17, "gallery", true);
    rebuild_ = [this]() { screenGallery(); };
    galleryRe_ = true;
    root_->draw = &Frontend::vGalGround;
    vGalPlates_.clear();
    px_ = cw_ - 3, py_ = kHeight - 3;   // (no focus of the menus': the page keeps its own)
    reFile_.wantKey = reFile_.wantSig = reList_.wantKey = reList_.wantSig = "";
    vGalCats_ = int(g.categories.size()), vGalAt_ = g.category;
    vGalEntries_ = g.entries, vGalIndex_ = g.index, vGalFull_ = g.full;
    rHelp_[0] = cw_ / 2, rHelp_[1] = -40, rHelp_[2] = 10;   // (no help line)
    const char* const play = g.playing ? "Pause" : "Play";
    if (g.full) {
        reFrame_[0] = 0, reFrame_[1] = 0, reFrame_[2] = cw_, reFrame_[3] = kHeight;
        rePanels_[0] = 0, rePanels_[1] = cw_, rePanels_[2] = kHeight - 40;
        vGalPrompts({{"A", play}, {"X", "Zoom"}, {"B", "Show UI"}}, g.name);
        return;
    }
    const int lw = 214, rw = 268, rx = cw_ - kEdge - rw;
    reFrame_[0] = kEdge + lw + 8, reFrame_[1] = kTop, reFrame_[2] = rx - 16 - reFrame_[0], reFrame_[3] = kBottom - kTop;
    rePanels_[0] = kEdge + lw + 4, rePanels_[1] = rx - 12, rePanels_[2] = kHeight - 44;
    vGalTabs(g.categories, g.category);
    // the list, the shown one near its middle
    const int n = int(g.entries.size());
    const int first = std::clamp(g.index - kListRows / 2, 0, std::max(0, n - kListRows));
    vGalPlates_.push_back({kEdge - 8, kTop - 4, lw + 16, kBottom - kTop + 8, 0.55f});
    for (int r = 0; r < kListRows && first + r < n; ++r) {
        const int k = first + r;
        Widget* w = rWidget(kEdge, kTop + r * kRow, lw - (n > kListRows ? 10 : 0), kRow - 2, &Frontend::vGalRow,
                            size_t(k) < g.entryNames.size() ? g.entryNames[size_t(k)] : std::string());
        w->user = k == g.index ? 1 : 0;
        if (k != g.index)
            setHandlers(w, [this, e = g.entries[size_t(k)]](Widget&) {
                walking_ = false;
                vGalZoom_ = 0;
                if (onGallery) onGallery(1000 + e);
                screenGallery();
            }, &Frontend::hitRect);
    }
    if (n > kListRows) {   // where the list stands
        const int h = kListRows * kRow - 2, th = std::max(20, h * kListRows / n);
        vGalPlates_.push_back({kEdge + lw - 4, kTop, 4, h, 0.90f});
        rWidget(kEdge + lw - 4, kTop + (h - th) * first / std::max(1, n - kListRows), 4, th, &Frontend::vGalMark, "");
    }
    if (!g.status.empty()) vGalLines(g.status, reFrame_[0], 220, reFrame_[2], kBodyH, kText, kBottom);
    vGalPlates_.push_back({rx - 10, kTop - 4, rw + 20, kBottom - kTop + 8, 0.55f});
    vGalRows_.clear();
    if (vGalSet_) {
        const int panel = std::clamp(g.panel, 0, 2);
        if (panel == 1) {
            static const char* const kColours[6] = {"Red", "Green", "Blue", "Purple", "Yellow", "Custom"};
            vGalRows_ = {{"Blood Color", kColours[std::clamp(g.bloodColor, 0, 5)], 40, 41, true},
                         {"Custom Red", std::to_string((g.bloodRgb >> 16) & 255), 42, 43, true},
                         {"Custom Green", std::to_string((g.bloodRgb >> 8) & 255), 44, 45, true},
                         {"Custom Blue", std::to_string(g.bloodRgb & 255), 46, 47, true},
                         {"Rainbow Blood", g.rainbow ? "On" : "Off", 48, 48, true},
                         {"Colours", g.rainbowColours, 49, 49, g.rainbow},
                         {"Speed", g.rainbowSpeed, 50, 51, g.rainbow},
                         {"Creature Blood", g.creatureBlood, 52, 53, g.rainbow},
                         {"Particles", g.particles ? "On" : "Off", 54, 55, true}};
        } else if (panel == 2) {
            bool any = false;
            for (size_t p = 0; p < g.partNames.size() && p < g.partStates.size() && p < g.partSteps.size(); ++p) {
                const bool on = g.partSteps[p] > 0;
                any = any || on;
                vGalRows_.push_back({g.partNames[p], g.partStates[p], 60 + int(p), 70 + int(p), on});
            }
            vGalRows_.push_back({"All Parts", "Whole", 59, 59, any});
        } else
            vGalRows_ = {{"Model", g.source, 2, 2, g.otherSource},
                         {"Light", g.light, 14, 31, true},
                         {"Background", g.background, 7, 32, true},
                         {"Slow Turn", g.autoTurn ? "On" : "Off", 13, 13, true}};
        static const char* const kPanels[3] = {"Viewer", "Blood", "Damage"};
        const int tw = rw / 3;
        for (int p = 0; p < 3; ++p) {
            Widget* t = rWidget(rx + p * tw, kTop + 2, tw - 4, 26, &Frontend::vGalRow, kPanels[p]);
            t->user = p == panel ? 1 : 0;
            if (p != panel)
                setHandlers(t, [this, p](Widget&) {
                    vGalRow_ = 0;
                    if (onGallery) onGallery(36 + p);
                    screenGallery();
                }, &Frontend::hitRect);
        }
        vGalSettings(rx, kTop + 40, rw);
        if (panel == 2 && !g.damageNote.empty())
            vGalLines(g.damageNote.find("M steps") == std::string::npos ? g.damageNote : "A still model: its motion steps its damage", rx, kTop + 48 + int(vGalRows_.size()) * kRow, rw, kBodyH, kDim, kBottom);
        vGalPrompts({{"X", "Zoom"}, {"Y", "Close"}, {"B", "Back"}}, "L / R: page     D-pad: choose, change");
        return;
    }
    // the file: the name, where it is met, the description, the facts; the motion at the bottom
    float nh = 24.0f;
    std::string name = g.name, aside;
    if (const size_t b = name.find(" ("); b != std::string::npos) aside = name.substr(b + 1), name = name.substr(0, b);
    if (const float t = rTextWidth(name, nh); t > float(rw)) nh = std::max(16.0f, nh * float(rw) / t * 0.96f);
    int y = kTop + 4;
    rWidget(rx, y, rw, int(nh), &Frontend::drawRText, name)->user = int(kLit);
    y += int(nh) + 8;
    if (!aside.empty()) y = vGalLines(aside, rx, y, rw, kBodyH, kText, kBottom);
    rWidget(rx, y, rw, 2, &Frontend::vGalMark, "");
    y += 12;
    const int low = kBottom - 48;
    y = vGalLines(g.text, rx, y, rw, kBodyH, kText, low) + 8;
    if (!g.where.empty()) y = vGalLines(g.where, rx, y, rw, kBodyH, tint(0xE0261C), low) + 8;
    // the weak-point card at the bottom right, over the motion's lines
    int cardTop = low;
    if (galleryCard)
        if (const std::vector<uint8_t>* cv = galleryCard(); cv && cv->size() >= 4) {
            const int iw = (*cv)[0] | (*cv)[1] << 8, ih = (*cv)[2] | (*cv)[3] << 8;
            if (iw > 0 && ih > 0 && cv->size() >= 4 + size_t(iw) * size_t(ih) * 4) {
                vGalCard_.assign(cv->begin() + 4, cv->begin() + 4 + std::ptrdiff_t(size_t(iw) * size_t(ih) * 4));
                vGalCardW_ = iw, vGalCardH_ = ih;
                const float s = std::min({float(rw) / float(iw), 130.0f / float(ih), 2.5f});
                const int h = int(float(ih) * s), w = int(float(iw) * s);
                if (y + 18 + h <= low) {
                    rWidget(rx + (rw - w) / 2, low - h - 4, w, h, &Frontend::vGalCard, "");
                    rWidget(rx, low - h - 22, rw, 13, &Frontend::drawRText, "Weak point")->user = int(kDim);
                    cardTop = low - h - 26;
                }
            }
        }
    std::string facts = g.facts;
    if (const size_t u = facts.find("U: "); u != std::string::npos) facts.resize(u);   // (a keyboard's key)
    if (!facts.empty() && y < cardTop) vGalLines(facts, rx, y, rw, 13.0f, kDim, cardTop);
    if (!g.motion.empty()) {
        rWidget(rx, kBottom - 44, rw, 13, &Frontend::drawRText, "Motion")->user = int(kDim);
        Widget* m = rWidget(rx, kBottom - 26, rw, kRow - 2, &Frontend::vGalRow, "<  " + g.motion.substr(0, g.motion.find("  (")) + "  >");
        m->user = 0;
        setHandlers(m, [this](Widget&) { vitaGalleryKey(VGalKey::Right); }, &Frontend::hitRect);
    }
    vGalPrompts({{"A", play}, {"X", "Zoom"}, {"Y", "Settings"}, {"Start", "Hide UI"}, {"B", "Back"}},
                "Right stick: turn     Left stick: move");
}

void Frontend::vGalMark(Widget& w)
{
    int x, y, ww, hh;
    absRect(w, x, y, ww, hh);
    vFill(float(x), float(y), float(ww), float(hh), tint(kRed), 0.95f, ww > hh ? 0.1f : 0.95f);
}

void Frontend::vGalCard(Widget& w)
{
    int x, y, ww, hh;
    absRect(w, x, y, ww, hh);
    if (vGalCardW_ > 0) rImage(vGalCard_, vGalCardW_, vGalCardH_, float(x), float(y), float(ww), float(hh), 1.0f);
}

void Frontend::vitaScenes(const ScenesText& s, const GalleryText& g)
{
    remakePage(19, "scenes", true);
    rebuild_ = [this]() { screenScenes(); };
    galleryRe_ = true;
    root_->draw = &Frontend::vGalGround;
    vGalPlates_.clear();
    px_ = cw_ - 3, py_ = kHeight - 3;   // (no focus of the menus': the page keeps its own)
    reFile_.wantKey = reFile_.wantSig = reList_.wantKey = reList_.wantSig = "";
    reListHide_[0] = reListHide_[1] = reListHide_[2] = reListHide_[3] = 0;
    vGalCats_ = int(g.categories.size()), vGalAt_ = vGalCats_, vGalFull_ = false;
    rHelp_[0] = cw_ / 2, rHelp_[1] = -40, rHelp_[2] = 10;
    rScroll_ = nullptr;
    vGalPlates_.push_back({0, 0, cw_, kHeight, 0.80f});
    vGalTabs(g.categories, vGalCats_);
    const int n = int(s.rows.size()), rw = 330, rx = cw_ - kEdge - rw, lw = rx - 24 - kEdge;
    vGalScenes_ = n, vGalIndex_ = s.selected;
    // the scenes, a heading before each chapter's
    struct Line { int scene; std::string text; };
    std::vector<Line> ls;
    int sel = 0;
    for (int i = 0, chapter = 0; i < n; ++i) {
        const std::string& r = s.rows[size_t(i)];
        if (const int ch = r.empty() ? 0 : r[0] - '0'; ch != chapter) ls.push_back({-1, "Chapter " + std::to_string(ch)}), chapter = ch;
        if (i == s.selected) sel = int(ls.size());
        const size_t sp = r.find(' ');
        ls.push_back({i, sp == std::string::npos ? r : r.substr(sp + 1)});
    }
    const int first = std::clamp(sel - kListRows / 2, 0, std::max(0, int(ls.size()) - kListRows));
    for (int r = 0; r < kListRows && first + r < int(ls.size()); ++r) {
        const Line& l = ls[size_t(first + r)];
        Widget* w = rWidget(kEdge, kTop + r * kRow, lw, kRow - 2, &Frontend::vGalRow, l.text);
        w->user = l.scene < 0 ? 4 : l.scene == s.selected ? 1 : 0;
        if (l.scene >= 0 && l.scene != s.selected)
            setHandlers(w, [this, i = l.scene](Widget&) {
                walking_ = false;
                if (onScenes) onScenes(100 + i);
                screenScenes();
            }, &Frontend::hitRect);
    }
    int y = kTop + 4;
    rWidget(rx, y, rw, 22, &Frontend::drawRText, ls.empty() ? std::string() : ls[size_t(sel)].text)->user = int(kLit);
    y += 30;
    rWidget(rx, y, rw, 2, &Frontend::vGalMark, "");
    y = vGalLines(s.line, rx, y + 12, rw, kBodyH, kText, y + 76);
    vGalRows_ = {{"Players", std::to_string(s.players), 0, -1, true},
                 {"Models", s.pc ? "PC" : "Arcade", 1, 1, s.pcThere},
                 {"Clean View", s.clean ? "On" : "Off", 4, 4, true},
                 {"Subtitles", s.subtitles ? "On" : "Off", 5, 5, true}};
    for (size_t r = 0; r < s.castRoles.size() && r < s.castActors.size(); ++r)
        vGalRows_.push_back({s.castRoles[r], s.castActors[r], 10 + int(r), 20 + int(r), true});
    const int rowsY = kTop + 122;
    vGalRow_ = std::clamp(vGalRow_, 0, int(vGalRows_.size()) - 1);
    if (vGalSet_)
        vGalSettings(rx, rowsY, rw);
    else
        for (size_t i = 0; i < vGalRows_.size(); ++i) {
            Widget* o = rWidget(rx, rowsY + int(i) * kRow, rw, kRow - 2, &Frontend::vGalRow, vGalRows_[i].label);
            o->value = vGalRows_[i].value;
            o->user = vGalRows_[i].on ? 0 : 2;
            setHandlers(o, [this, i](Widget&) { vGalSet_ = true, vGalRow_ = int(i), screenScenes(); }, &Frontend::hitRect);
        }
    if (!s.status.empty()) vGalLines(s.status, rx, rowsY + int(vGalRows_.size()) * kRow + 6, rw, 13.0f, tint(0xE0402C), kBottom);
    if (vGalSet_) vGalPrompts({{"A", "Watch"}, {"Y", "Scenes"}, {"B", "Back"}}, "D-pad: choose, change");
    else vGalPrompts({{"A", "Watch"}, {"Y", "Settings"}, {"X", "Attract Demo"}, {"B", "Back"}}, "D-pad: choose a scene");
}

void Frontend::vitaGalleryKey(VGalKey k)
{
    walking_ = false;
    const bool scenes = screen_ == 19;
    auto act = [&](int a) {
        const auto& f = scenes ? onScenes : onGallery;
        if (f) f(a);
    };
    const int n = int(vGalRows_.size());
    remakeCue();
    switch (k) {
    case VGalKey::L: case VGalKey::R: {
        const int d = k == VGalKey::R ? 1 : -1;
        if (vGalFull_) break;
        if (vGalSet_ && !scenes) {
            vGalRow_ = 0;
            act(d > 0 ? 34 : 35);
            break;
        }
        vGalCategory(vGalAt_ + d);
        return;
    }
    case VGalKey::Up: case VGalKey::Down: {
        const int d = k == VGalKey::Down ? 1 : -1;
        if (vGalSet_ && !vGalFull_) {
            for (int i = 0, r = vGalRow_; i < n; ++i)
                if (r = (r + d + n) % n; vGalRows_[size_t(r)].on) { vGalRow_ = r; break; }
        } else if (scenes) {
            if (vGalScenes_ > 0) act(100 + (vGalIndex_ + d + vGalScenes_) % vGalScenes_);
        } else if (const int c = int(vGalEntries_.size()); c > 0) {   // (round, within the category)
            vGalZoom_ = 0;
            act(1000 + vGalEntries_[size_t((vGalIndex_ + d + c) % c)]);
        }
        break;
    }
    case VGalKey::Left: case VGalKey::Right: {
        const bool fwd = k == VGalKey::Right;
        if (vGalSet_ && !vGalFull_) {
            if (vGalRow_ >= n || !vGalRows_[size_t(vGalRow_)].on) break;
            const VGalRow r = vGalRows_[size_t(vGalRow_)];
            if (!fwd && r.back < 0) act(r.next), act(r.next), act(r.next);   // (Players, 1 to 4: three on is one back)
            else act(fwd ? r.next : r.back);
        } else if (!scenes)
            act(fwd ? 3 : 30);
        break;
    }
    case VGalKey::Cross: act(scenes ? 2 : 4); break;
    case VGalKey::Square:
        if (scenes) {
            if (!vGalSet_) attractAsked = true;
            break;
        }
        vGalZoom_ = (vGalZoom_ + 1) % 3;   // nearer, nearer still, the first view
        act(vGalZoom_ ? 80 : 5);
        break;
    case VGalKey::Triangle:
        if (!vGalFull_) vGalSet_ = !vGalSet_, vGalRow_ = 0;
        break;
    case VGalKey::Start:
        if (!scenes) act(11);
        else act(2);
        break;
    case VGalKey::Circle:
        if (vGalFull_) act(11);
        else if (vGalSet_) vGalSet_ = false;
        else {
            act(scenes ? 3 : 6);
            screenMainMenu();
            return;
        }
        break;
    }
    if (screen_ == 17 || screen_ == 19) vGalRebuild();
}

} // namespace hotd::game
