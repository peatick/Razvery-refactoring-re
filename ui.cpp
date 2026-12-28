// ui.cpp : 描画と入力の部品(共通ユーティリティ / 1行入力欄 / タブバー / ファイルダイアログ)
// (旧 ui_util.cpp, line_edit.cpp, tab_bar.cpp, file_dialog.cpp を統合)
#include "ui.h"

using namespace ui;

// ============================================================
// ui_util
// ============================================================

namespace ui {

TTF_Font* gFont = nullptr;
int gLineH = 20;
int gLeft = 0;
int gTop = 0;

TTF_Font* openFontSized(const char* userPath, int size) {
    std::vector<std::string> cands;
    if (userPath) cands.push_back(userPath);
    cands.insert(cands.end(), {
        "fonts/PixelMplus12-Bold.ttf",
        "C:\\Windows\\Fonts\\msgothic.ttc",   // 日本語対応の等幅
        "C:\\Windows\\Fonts\\consola.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/System/Library/Fonts/Menlo.ttc",
        });
    for (auto& p : cands) {
        if (TTF_Font* f = TTF_OpenFont(p.c_str(), size)) return f;
    }
    return nullptr;
}

TTF_Font* openFont(const char* userPath) { return openFontSized(userPath, FONT_SIZE); }

std::string detab(const std::string& s) {
    std::string r = s;
    std::replace(r.begin(), r.end(), '\t', ' ');
    return r;
}

int textW(const std::string& s) {
    if (s.empty()) return 0;
    int w = 0, h = 0;
    TTF_SizeUTF8(gFont, detab(s).c_str(), &w, &h);
    return w;
}

void drawText(SDL_Renderer* r, const std::string& s, int x, int y, SDL_Color c) {
    if (s.empty() || c.a == 0) return;  // 空白トークンは透明色なので描かない
    SDL_Surface* sf = TTF_RenderUTF8_Blended(gFont, detab(s).c_str(), c);
    if (!sf) return;
    SDL_Texture* t = SDL_CreateTextureFromSurface(r, sf);
    SDL_Rect dst{ x, y, sf->w, sf->h };
    SDL_FreeSurface(sf);
    if (!t) return;
    SDL_RenderCopy(r, t, nullptr, &dst);
    SDL_DestroyTexture(t);
}

void fillRect(SDL_Renderer* r, SDL_Rect rc, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, c.a == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rc);
}

void drawRectOutline(SDL_Renderer* r, SDL_Rect rc, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderDrawRect(r, &rc);
}

int hitCol(const std::string& ln, int x) {
    int best = 0, bestD = INT_MAX;
    for (int i = 0;; i = utf8::next(ln, i)) {
        int d = std::abs(textW(ln.substr(0, i)) - x);
        if (d < bestD) { bestD = d; best = i; }
        if (i >= (int)ln.size()) break;
    }
    return best;
}

std::string lowerAscii(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

bool inRect(const SDL_Rect& r, int x, int y) {
    SDL_Point p{ x, y };
    return SDL_PointInRect(&p, &r) == SDL_TRUE;
}

std::string readFile(const std::string& path) {
    std::ifstream ifs(str2path(path), std::ios::binary);
    if (!ifs) return "";
    std::stringstream ss;
    ss << ifs.rdbuf();
    std::string s = ss.str();
    s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
    return s;
}

bool writeFile(const std::string& path, const std::string& data) {
    std::ofstream ofs(str2path(path), std::ios::binary);
    if (!ofs) return false;
    ofs << data;
    return true;
}

}  // namespace ui

// ============================================================
// line_edit
// ============================================================

static void pasteSingleLine(Editor& e) {
    if (!SDL_HasClipboardText()) return;
    char* txt = SDL_GetClipboardText();
    if (!txt) return;
    std::string s(txt);
    SDL_free(txt);
    auto nl = s.find_first_of("\r\n");
    if (nl != std::string::npos) s = s.substr(0, nl);
    e.insertText(s);
}

LineKeyResult lineEditKey(Editor& e, const SDL_KeyboardEvent& k) {
    using R = LineKeyResult;
    const SDL_Keycode key = k.keysym.sym;
    const bool ctrl = (k.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
    const bool shift = (k.keysym.mod & KMOD_SHIFT) != 0;

    if (ctrl) {
        switch (key) {
        case SDLK_a: e.selectAll(); return R::Handled;
        case SDLK_c: e.copy(); return R::Handled;
        case SDLK_x: e.cut(); return R::Modified;
        case SDLK_v: pasteSingleLine(e); return R::Modified;
        case SDLK_z: shift ? e.doRedo() : e.doUndo(); return R::Modified;
        case SDLK_y: e.doRedo(); return R::Modified;
        case SDLK_LEFT:  e.moveLeft(shift, true); return R::Handled;
        case SDLK_RIGHT: e.moveRight(shift, true); return R::Handled;
        case SDLK_HOME:  e.moveHome(shift, true); return R::Handled;
        case SDLK_END:   e.moveEnd(shift, true); return R::Handled;
        default: return R::Ignored;
        }
    }
    if (!e.imeComposing.empty()) return R::Handled;   // 変換中はIMEに任せる(Enter等も握りつぶす)

    switch (key) {
    case SDLK_BACKSPACE: e.backspace(); return R::Modified;
    case SDLK_DELETE:    e.deleteForward(); return R::Modified;
    case SDLK_LEFT:      e.moveLeft(shift, false); return R::Handled;
    case SDLK_RIGHT:     e.moveRight(shift, false); return R::Handled;
    case SDLK_HOME:      e.moveHome(shift, false); return R::Handled;
    case SDLK_END:       e.moveEnd(shift, false); return R::Handled;
    default: return R::Ignored;
    }
}

void lineEditText(Editor& e, const char* text) {
    std::string s = text;
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '\n' || c == '\r'; }), s.end());
    e.imeComposing.clear();
    e.imeCursor = 0;
    e.insertText(s);
}

void lineEditComposition(Editor& e, const SDL_TextEditingEvent& ev) {
    e.imeComposing = ev.text;
    e.imeCursor = ev.start;
}

static void adjustScroll(Editor& e, int viewW) {
    int cx = textW(e.buf.line(0).substr(0, e.cursor.col));
    if (cx < e.scrollX) e.scrollX = cx;
    else if (cx > e.scrollX + viewW - 10) e.scrollX = cx - viewW + 10;
    if (e.scrollX < 0) e.scrollX = 0;
}

void drawLineEdit(SDL_Renderer* ren, Editor& e, SDL_Rect in, bool focused, bool caretOn) {
    e.lineH = gLineH;
    e.viewRows = 1;
    adjustScroll(e, in.w - 8);

    fillRect(ren, in, { 25, 25, 30, 255 });
    drawRectOutline(ren, in, focused ? SDL_Color{ 100, 150, 220, 255 } : SDL_Color{ 80, 80, 95, 255 });

    SDL_RenderSetClipRect(ren, &in);
    const std::string& q = e.buf.line(0);
    const int ix0 = in.x + 4 - e.scrollX;
    const int iy = in.y + (in.h - gLineH) / 2;

    if (e.hasSelection) {
        auto a = e.selMin(), b = e.selMax();
        int xf = textW(q.substr(0, a.col)), xt = textW(q.substr(0, b.col));
        fillRect(ren, { ix0 + xf, iy, xt - xf, gLineH }, kSel);
    }

    std::string pre = q.substr(0, e.cursor.col), suf = q.substr(e.cursor.col);
    int preW = textW(pre);
    drawText(ren, pre, ix0, iy, kWhite);
    int pw = textW(e.imeComposing);
    if (!e.imeComposing.empty()) {
        fillRect(ren, { ix0 + preW, iy, pw, gLineH }, kImeBg);
        drawText(ren, e.imeComposing, ix0 + preW, iy, kIme);
        SDL_SetRenderDrawColor(ren, kIme.r, kIme.g, kIme.b, 220);
        SDL_RenderDrawLine(ren, ix0 + preW, iy + gLineH - 2, ix0 + preW + pw, iy + gLineH - 2);
        int icx = ix0 + preW + textW(utf8_substr(e.imeComposing, e.imeCursor));
        fillRect(ren, { icx, iy, CURSOR_WIDTH, gLineH }, kIme);
    }
    drawText(ren, suf, ix0 + preW + pw, iy, kWhite);
    if (e.imeComposing.empty() && focused && caretOn)
        fillRect(ren, { ix0 + preW, iy, CURSOR_WIDTH, gLineH }, kCaret);
    SDL_RenderSetClipRect(ren, nullptr);
}

// ============================================================
// tab_bar
// ============================================================

namespace tabbar {

SDL_Rect tabRect(int index, int count, int winW) {
    int w = std::min(200, (winW - gLeft) / std::max(1, count));
    w = std::max(w, 40);
    return { gLeft + index * w, gTop, w, tabH() };
}

static SDL_Rect closeRect(const SDL_Rect& t) {
    int s = tabH();
    return { t.x + t.w - s, t.y, s, s };
}

Hit hitTest(int x, int y, int count, int winW) {
    Hit h;
    if (y < gTop || y >= gTop + tabH()) return h;
    for (int i = 0; i < count; ++i) {
        SDL_Rect t = tabRect(i, count, winW);
        if (!inRect(t, x, y)) continue;
        h.index = i;
        h.kind = inRect(closeRect(t), x, y) ? Kind::Close : Kind::Tab;
        return h;
    }
    return h;
}

// 幅に収まるよう末尾を切り詰める
static std::string fit(const std::string& s, int maxW) {
    if (textW(s) <= maxW) return s;
    int n = (int)utf8_length(s);
    while (n > 0 && textW(utf8_substr(s, n) + "..") > maxW) --n;
    return utf8_substr(s, n) + "..";
}

void render(SDL_Renderer* ren, const std::vector<Item>& items, int winW) {
    fillRect(ren, { gLeft, gTop, winW - gLeft, tabH() }, kStatusBg);
    const int n = (int)items.size();
    for (int i = 0; i < n; ++i) {
        SDL_Rect t = tabRect(i, n, winW);
        SDL_Rect c = closeRect(t);
        fillRect(ren, t, items[i].selected ? SDL_Color{ 55, 55, 72, 255 } : SDL_Color{ 28, 28, 34, 255 });
        if (items[i].selected) fillRect(ren, { t.x, t.y, t.w, 2 }, { 100, 150, 220, 255 });
        fillRect(ren, { t.x + t.w - 1, t.y + 4, 1, t.h - 8 }, { 60, 60, 72, 255 });

        int markW = items[i].modified ? textW("*") + 4 : 0;
        int avail = t.w - 8 - c.w - markW;
        drawText(ren, fit(items[i].title, avail), t.x + 8, t.y + 3, items[i].selected ? kWhite : kLineNo);
        if (items[i].modified) drawText(ren, "*", c.x - markW + 2, t.y + 3, { 230, 200, 100, 255 });

        // x ボタン(フォントに依存しないよう線で描く)
        int cx = c.x + c.w / 2, cy = c.y + c.h / 2, r = 4;
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(ren, 160, 160, 175, 255);
        SDL_RenderDrawLine(ren, cx - r, cy - r, cx + r, cy + r);
        SDL_RenderDrawLine(ren, cx - r, cy + r, cx + r, cy - r);
    }
}

}  // namespace tabbar

// ============================================================
// file_dialog
// ============================================================

// ---------------- 状態 ----------------
void FileDialog::open(Mode mode, const fs::path& startDir, const std::string& defaultName,
                      const std::string& title, const std::string& note,
                      const std::vector<std::string>& exts) {
    mode_ = mode;
    exts_ = exts.empty() ? std::vector<std::string>{ ".lua" } : exts;
    title_ = title;
    note_ = note;
    finished_ = accepted_ = false;
    result_.clear();
    message_.clear();
    pendingOverwrite_.clear();
    showAll_ = false;

    std::error_code ec;
    dir_ = (!startDir.empty() && fs::is_directory(startDir, ec)) ? startDir : fs::current_path(ec);
    {
        std::error_code e2;
        fs::path c = fs::weakly_canonical(dir_, e2);
        if (!e2) dir_ = c;
    }

    name_ = Editor();
    name_.set_init({ 0, 0, 100, 20 }, defaultName, gLineH);
    name_.cursor = { 0, (int)defaultName.size() };
    if (!defaultName.empty()) name_.selectAll();
    refresh();
}

void FileDialog::refresh() {
    entries_.clear();
    sel_ = -1;
    scroll_ = 0;
    if (dir_.has_parent_path() && dir_ != dir_.root_path()) entries_.push_back({ "..", true });

    std::vector<Entry> dirs, files;
    std::error_code ec;
    fs::directory_iterator it(dir_, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::string n = path2string_s(it->path().filename());
        if (n.empty() || n[0] == '.') continue;   // 隠しファイルは出さない
        std::error_code e2;
        if (it->is_directory(e2)) {
            dirs.push_back({ n, true });
        }
        else if (mode_ != Mode::Folder && (showAll_ || matchesExt(it->path()))) {
            files.push_back({ n, false });
        }
    }
    auto byName = [](const Entry& a, const Entry& b) { return lowerAscii(a.name) < lowerAscii(b.name); };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    entries_.insert(entries_.end(), dirs.begin(), dirs.end());
    entries_.insert(entries_.end(), files.begin(), files.end());
}

void FileDialog::enter(const fs::path& p) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(p, ec);
    dir_ = ec ? p : c;
    refresh();
}

void FileDialog::goUp() {
    fs::path parent = dir_.parent_path();
    if (!parent.empty() && parent != dir_) enter(parent);
}

void FileDialog::setName(const std::string& text) {
    name_.buf.setAllText(text);
    name_.cursor = { 0, (int)text.size() };
    name_.selAnchor = name_.cursor;
    name_.hasSelection = false;
}

fs::path FileDialog::resolve(const std::string& text) const {
    fs::path t = str2path(text);
    return t.is_absolute() ? t : dir_ / t;
}

void FileDialog::finish(const fs::path& p) {
    result_ = path2string_s(p);
    accepted_ = true;
    finished_ = true;
}

void FileDialog::cancel() {
    accepted_ = false;
    finished_ = true;
}

bool FileDialog::matchesExt(const fs::path& p) const {
    for (const auto& e : exts_)
        if (equals_ext(p, e)) return true;
    return false;
}

std::string FileDialog::extText() const {
    std::string s;
    for (const auto& e : exts_) s += (s.empty() ? "" : "/") + e;
    return s;
}

// 元の File_Open / File_Save_as の「+Dir」ボタンに相当。作ったフォルダへそのまま移動する。
void FileDialog::makeDir() {
    std::string text = name_.buf.line(0);
    size_t a = text.find_first_not_of(" \t"), b = text.find_last_not_of(" \t");
    text = (a == std::string::npos) ? "" : text.substr(a, b - a + 1);
    if (text.empty()) { message_ = "Enter a folder name"; return; }

    fs::path p = resolve(text);
    std::error_code ec;
    if (fs::exists(p, ec)) { message_ = "Already exists"; return; }
    fs::create_directories(p, ec);
    if (ec || !fs::is_directory(p, ec)) { message_ = "Cannot create folder"; return; }

    enter(p);
    setName("");
    pendingOverwrite_.clear();
    message_ = "Created folder";
}

void FileDialog::confirm() {
    std::string text = name_.buf.line(0);
    // 前後の空白を除去
    size_t a = text.find_first_not_of(" \t"), b = text.find_last_not_of(" \t");
    text = (a == std::string::npos) ? "" : text.substr(a, b - a + 1);
    std::error_code ec;

    if (mode_ == Mode::Folder) {
        fs::path p = dir_;
        if (!text.empty()) {
            fs::path c = resolve(text);
            if (!fs::is_directory(c, ec)) { message_ = "Not a folder"; return; }
            p = c;
        }
        finish(p);
        return;
    }

    if (text.empty()) { message_ = "Enter a file name"; return; }
    fs::path p = resolve(text);
    if (fs::is_directory(p, ec)) {      // フォルダ名ならそこへ移動
        enter(p);
        setName("");
        message_.clear();
        return;
    }
    if (mode_ == Mode::Open) {
        if (fs::is_regular_file(p, ec)) finish(p);
        else message_ = "File not found";
        return;
    }
    // SaveAs
    if (!p.has_extension()) p += exts_.front();
    std::string ps = path2string_s(p);
    if (fs::exists(p, ec) && pendingOverwrite_ != ps) {
        pendingOverwrite_ = ps;
        message_ = "File exists. Press Enter again to overwrite";
        return;
    }
    finish(p);
}

void FileDialog::activate(int idx) {
    if (idx < 0 || idx >= (int)entries_.size()) return;
    const Entry& e = entries_[idx];
    if (e.name == "..") { goUp(); return; }
    if (e.isDir) {
        enter(dir_ / str2path(e.name));
        setName("");
        message_.clear();
        return;
    }
    setName(e.name);
    confirm();
}

void FileDialog::ensureVisible(int rows) {
    if (sel_ < scroll_) scroll_ = sel_;
    if (sel_ >= scroll_ + rows) scroll_ = sel_ - rows + 1;
    scroll_ = std::max(0, scroll_);
}

void FileDialog::moveSel(int delta, int rows) {
    const int n = (int)entries_.size();
    if (n == 0) return;
    int next = (sel_ < 0) ? (delta > 0 ? 0 : n - 1) : sel_ + delta;
    sel_ = std::clamp(next, 0, n - 1);
    ensureVisible(rows);
    const Entry& e = entries_[sel_];
    if (e.name != ".." && (mode_ == Mode::Folder ? e.isDir : !e.isDir)) setName(e.name);
    pendingOverwrite_.clear();
    message_.clear();
}

// ---------------- レイアウト ----------------
FileDialog::Layout FileDialog::layout(int winW, int winH) const {
    Layout L;
    const int bw = std::min(720, winW - 40), bh = std::min(520, winH - 40);
    L.box = { (winW - bw) / 2, (winH - bh) / 2, bw, bh };
    const int th = gLineH + 6;
    const int rowH = gLineH + 4;
    L.pathLine = { L.box.x + 8, L.box.y + th + 4, bw - 16, gLineH };
    const int hintY = L.box.y + bh - gLineH - 6;
    const int msgY = hintY - gLineH - 2;
    const int inputY = msgY - rowH - 2;
    const int listY = L.pathLine.y + gLineH + 4;
    L.list = { L.box.x + 8, listY, bw - 16, std::max(gLineH, inputY - 6 - listY) };
    L.rows = std::max(1, L.list.h / gLineH);
    const int inW = std::max(60, bw - 340);          // 70(ラベル) + 入力欄 + 70(+Dir) + 90(OK) + 90(Cancel) + 余白
    L.input = { L.box.x + 70, inputY, inW, rowH };
    L.mkdir = { L.input.x + inW + 4, inputY, 70, rowH };
    L.ok = { L.mkdir.x + 74, inputY, 90, rowH };
    L.cancel = { L.ok.x + 94, inputY, 90, rowH };
    L.msg = { L.box.x + 8, msgY, bw - 16, gLineH };
    L.hint = { L.box.x + 8, hintY, bw - 16, gLineH };
    return L;
}

SDL_Rect FileDialog::imeRect(int winW, int winH) const {
    Layout L = layout(winW, winH);
    return { L.input.x + 4, L.input.y, 0, L.input.h };
}

// ---------------- イベント ----------------
void FileDialog::handleEvent(const SDL_Event& e, int winW, int winH) {
    if (finished_) return;
    const Layout L = layout(winW, winH);

    switch (e.type) {
    case SDL_KEYDOWN: {
        const SDL_Keycode key = e.key.keysym.sym;
        const bool alt = (e.key.keysym.mod & KMOD_ALT) != 0;
        if (key == SDLK_ESCAPE && name_.imeComposing.empty()) { cancel(); return; }

        LineKeyResult r = lineEditKey(name_, e.key);
        if (r == LineKeyResult::Modified) { pendingOverwrite_.clear(); message_.clear(); return; }
        if (r == LineKeyResult::Handled) return;

        switch (key) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER: confirm(); break;
        case SDLK_UP:       if (alt) goUp(); else moveSel(-1, L.rows); break;
        case SDLK_DOWN:     moveSel(1, L.rows); break;
        case SDLK_PAGEUP:   moveSel(-L.rows, L.rows); break;
        case SDLK_PAGEDOWN: moveSel(L.rows, L.rows); break;
        case SDLK_TAB:      if (mode_ != Mode::Folder) { showAll_ = !showAll_; refresh(); } break;
        default: break;
        }
        break;
    }
    case SDL_TEXTEDITING:
        lineEditComposition(name_, e.edit);
        break;
    case SDL_TEXTINPUT:
        lineEditText(name_, e.text.text);
        pendingOverwrite_.clear();
        message_.clear();
        break;
    case SDL_MOUSEWHEEL: {
        int maxScroll = std::max(0, (int)entries_.size() - L.rows);
        scroll_ = std::clamp(scroll_ - e.wheel.y * 3, 0, maxScroll);
        break;
    }
    case SDL_MOUSEBUTTONDOWN: {
        if (e.button.button != SDL_BUTTON_LEFT) break;
        const int mx = e.button.x, my = e.button.y;
        if (inRect(L.ok, mx, my)) { confirm(); break; }
        if (inRect(L.cancel, mx, my)) { cancel(); break; }
        if (inRect(L.mkdir, mx, my)) { makeDir(); break; }
        if (inRect(L.input, mx, my)) {
            int col = hitCol(name_.buf.line(0), mx - L.input.x - 4 + name_.scrollX);
            name_.hasSelection = false;
            name_.cursor = { 0, col };
            name_.selAnchor = name_.cursor;
            break;
        }
        if (inRect(L.list, mx, my)) {
            int idx = scroll_ + (my - L.list.y) / gLineH;
            if (idx < 0 || idx >= (int)entries_.size()) break;
            sel_ = idx;
            const Entry& en = entries_[idx];
            if (e.button.clicks >= 2) { activate(idx); break; }
            if (en.name != ".." && (mode_ == Mode::Folder ? en.isDir : !en.isDir)) setName(en.name);
            pendingOverwrite_.clear();
            message_.clear();
        }
        break;
    }
    default: break;
    }
}

// ---------------- 描画 ----------------
static std::string fitTail(const std::string& s, int maxW) {
    std::string r = s;
    bool cut = false;
    while (textW(cut ? ".." + r : r) > maxW && utf8_length(r) > 4) {
        r = r.substr(utf8::next(r, 0));
        cut = true;
    }
    return cut ? ".." + r : r;
}

void FileDialog::render(SDL_Renderer* ren, int winW, int winH, bool caretOn) {
    const Layout L = layout(winW, winH);
    fillRect(ren, { 0, 0, winW, winH }, { 0, 0, 0, 150 });
    fillRect(ren, L.box, { 50, 52, 62, 255 });
    drawRectOutline(ren, L.box, { 100, 100, 120, 255 });

    const std::string title = !title_.empty() ? title_
        : mode_ == Mode::Open ? "Open File" : mode_ == Mode::SaveAs ? "Save As" : "Select Project Folder";
    const char* okLabel = mode_ == Mode::Open ? "Open" : mode_ == Mode::SaveAs ? "Save" : "Select";
    fillRect(ren, { L.box.x, L.box.y, L.box.w, gLineH + 6 }, { 40, 80, 140, 255 });
    drawText(ren, title, L.box.x + 10, L.box.y + 3, kWhite);

    drawText(ren, fitTail(path2string_s(dir_), L.pathLine.w), L.pathLine.x, L.pathLine.y, { 160, 200, 255, 255 });

    // 一覧
    fillRect(ren, L.list, { 30, 30, 36, 255 });
    SDL_RenderSetClipRect(ren, &L.list);
    for (int i = 0; i < L.rows; ++i) {
        int idx = scroll_ + i;
        if (idx >= (int)entries_.size()) break;
        const Entry& en = entries_[idx];
        int y = L.list.y + i * gLineH;
        if (idx == sel_) fillRect(ren, { L.list.x, y, L.list.w, gLineH }, kSel);
        // アイコン(元の dir_icon / file_icon と同じ色)
        if (en.isDir) {
            fillRect(ren, { L.list.x + 6, y + 4, 6, 3 }, { 255, 200, 82, 255 });
            fillRect(ren, { L.list.x + 6, y + 6, 15, 10 }, { 255, 200, 82, 255 });
        }
        else {
            fillRect(ren, { L.list.x + 8, y + 3, 11, 14 }, { 245, 245, 245, 255 });
        }
        drawText(ren, en.name, L.list.x + 28, y, en.isDir ? SDL_Color{ 255, 225, 150, 255 } : kWhite);
    }
    SDL_RenderSetClipRect(ren, nullptr);
    drawRectOutline(ren, L.list, { 70, 70, 85, 255 });

    // 入力欄・ボタン
    drawText(ren, "Name:", L.box.x + 8, L.input.y + 2, kLineNo);
    drawLineEdit(ren, name_, L.input, true, caretOn);
    for (const auto& b : { std::make_pair(L.mkdir, std::string("+Dir")), std::make_pair(L.ok, std::string(okLabel)),
                           std::make_pair(L.cancel, std::string("Cancel")) }) {
        fillRect(ren, b.first, { 70, 70, 80, 255 });
        drawRectOutline(ren, b.first, { 120, 120, 135, 255 });
        drawText(ren, b.second, b.first.x + (b.first.w - textW(b.second)) / 2, b.first.y + (b.first.h - gLineH) / 2, kWhite);
    }

    // メッセージ・ヒントは枠からはみ出さないよう、枠の内側にクリップする
    SDL_Rect textClip{ L.box.x + 4, L.msg.y, L.box.w - 8, L.hint.y + L.hint.h - L.msg.y };
    SDL_RenderSetClipRect(ren, &textClip);
    if (!message_.empty()) drawText(ren, message_, L.msg.x, L.msg.y, { 235, 165, 90, 255 });
    else if (!note_.empty()) drawText(ren, note_, L.msg.x, L.msg.y, kLineNo);
    std::string hint = std::string("Enter: ") + okLabel;
    if (mode_ != Mode::Folder) hint += std::string("   Tab: ") + (showAll_ ? "only " + extText() : std::string("all files"));   // フォルダ選択ではファイルを出さない
    hint += "   Alt+Up: parent   Esc: cancel";
    drawText(ren, hint, L.hint.x, L.hint.y, kLineNo);
    SDL_RenderSetClipRect(ren, nullptr);
}

// ============================================================
// tree_explorer
// ============================================================

namespace {

// 三角形の開閉マーク(フォントに依存しないよう線で描く)
void drawArrow(SDL_Renderer* ren, int x, int y, bool expanded) {
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 170, 170, 185, 255);
    if (expanded) {
        for (int i = 0; i < 5; ++i) SDL_RenderDrawLine(ren, x + i, y + i, x + 8 - i, y + i);
    }
    else {
        for (int i = 0; i < 5; ++i) SDL_RenderDrawLine(ren, x + i, y + i, x + i, y + 8 - i);
    }
}

}  // namespace

void TreeExplorer::listDir(const fs::path& dir, std::vector<Node>& out) {
    std::vector<Node> dirs, files;
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    int count = 0;
    for (; !ec && it != end && count < 5000; it.increment(ec), ++count) {
        std::string n = path2string_s(it->path().filename());
        if (n.empty() || n[0] == '.') continue;   // 隠しファイルは出さない
        Node nd;
        nd.name = n;
        nd.path = it->path();
        std::error_code e2;
        nd.isDir = it->is_directory(e2);
        (nd.isDir ? dirs : files).push_back(std::move(nd));
    }
    auto byName = [](const Node& a, const Node& b) { return lowerAscii(a.name) < lowerAscii(b.name); };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    out = std::move(dirs);
    for (auto& f : files) out.push_back(std::move(f));
}

void TreeExplorer::loadChildren(Node& n) {
    std::vector<Node> fresh;
    listDir(n.path, fresh);

    // 前回の状態(開閉・子ノード)を名前で引き継ぐ
    std::unordered_map<std::string, Node*> old;
    for (auto& o : n.children) old[o.name] = &o;
    for (auto& c : fresh) {
        auto it = old.find(c.name);
        if (it != old.end() && it->second->isDir == c.isDir) {
            c.expanded = it->second->expanded;
            c.loaded = it->second->loaded;
            c.children = std::move(it->second->children);
        }
    }
    n.children = std::move(fresh);
    n.loaded = true;
    for (auto& c : n.children)
        if (c.isDir && c.expanded) loadChildren(c);
}

void TreeExplorer::toggle(Node& n) {
    n.expanded = !n.expanded;
    if (n.expanded) loadChildren(n);
}

void TreeExplorer::setRoot(const fs::path& root) {
    std::error_code ec;
    fs::path r = root.empty() ? fs::current_path(ec) : root;
    fs::path c = fs::weakly_canonical(r, ec);
    root_ = ec ? r : c;

    rootNode_ = Node();
    rootNode_.name = path2string_s(root_.filename());
    rootNode_.path = root_;
    rootNode_.isDir = true;
    rootNode_.expanded = true;
    loadChildren(rootNode_);

    selected_.clear();
    scroll_ = 0;
    lastRefresh_ = SDL_GetTicks();
}

TreeExplorer::Node* TreeExplorer::descend(const fs::path& dir, bool expandLast) {
    if (root_.empty()) return nullptr;
    std::error_code ec;
    fs::path d = fs::weakly_canonical(dir, ec);
    if (ec) return nullptr;
    fs::path rel = d.lexically_relative(root_);
    if (rel.empty() || *rel.begin() == "..") return nullptr;   // ルートの外

    Node* cur = &rootNode_;
    if (rel != ".") {
        for (const auto& comp : rel) {
            if (!cur->loaded) loadChildren(*cur);
            cur->expanded = true;
            const std::string name = path2string_s(comp);
            Node* next = nullptr;
            for (auto& c : cur->children)
                if (c.isDir && c.name == name) { next = &c; break; }
            if (!next) return nullptr;
            cur = next;
        }
    }
    if (expandLast) {
        cur->expanded = true;
        if (!cur->loaded) loadChildren(*cur);
    }
    return cur;
}

void TreeExplorer::expandTo(const fs::path& dir) { descend(dir, true); }

void TreeExplorer::reveal(const std::string& filePath) {
    if (root_.empty() || filePath.empty()) return;
    std::error_code ec;
    fs::path f = fs::weakly_canonical(str2path(filePath), ec);
    if (ec) return;
    Node* parent = descend(f.parent_path(), true);
    if (!parent) return;
    const std::string name = path2string_s(f.filename());
    for (auto& c : parent->children) {
        if (c.name == name) {
            selected_ = path2string_s(c.path);
            needReveal_ = true;
            return;
        }
    }
}

void TreeExplorer::setActivePath(const std::string& path) {
    if (path.empty()) { activeKey_.clear(); return; }
    std::error_code ec;
    fs::path c = fs::weakly_canonical(str2path(path), ec);
    activeKey_ = path2string_s(ec ? str2path(path) : c);
}

void TreeExplorer::refresh() {
    if (root_.empty()) return;
    loadChildren(rootNode_);
}

void TreeExplorer::tick() {
    const Uint32 now = SDL_GetTicks();
    if (now - lastRefresh_ > 2000) {
        lastRefresh_ = now;
        refresh();
    }
}

void TreeExplorer::flattenInto(Node& n, int depth, std::vector<Row>& out) {
    for (auto& c : n.children) {
        out.push_back({ &c, depth, &n });
        if (c.isDir && c.expanded) flattenInto(c, depth + 1, out);
    }
}

std::vector<TreeExplorer::Row> TreeExplorer::flatten() {
    std::vector<Row> out;
    flattenInto(rootNode_, 0, out);
    return out;
}

int TreeExplorer::indexOfSelected(const std::vector<Row>& rows) const {
    if (selected_.empty()) return -1;
    for (int i = 0; i < (int)rows.size(); ++i)
        if (path2string_s(rows[i].node->path) == selected_) return i;
    return -1;
}

bool TreeExplorer::isOpenable(const fs::path& p) const {
    for (const auto& e : openExts_)
        if (equals_ext(p, e)) return true;
    return false;
}

TreeExplorer::Action TreeExplorer::openFor(const Node& n) {
    if (!isOpenable(n.path)) return Action::NonLua;
    openRequest_ = path2string_s(n.path);
    return Action::OpenFile;
}

namespace {
constexpr int kHBarH = 12;   // 横スクロールバーの高さ
}

int TreeExplorer::textWidthCached(const std::string& name) {
    auto it = widthCache_.find(name);
    if (it != widthCache_.end()) return it->second;
    if (widthCache_.size() > 20000) widthCache_.clear();
    const int w = textW(name);
    widthCache_[name] = w;
    return w;
}

// 行の左端(8) + インデント + 矢印・アイコン(36) + 名前 + 右余白(8)
int TreeExplorer::rowWidth(const Row& r) {
    return 8 + r.depth * 14 + 36 + textWidthCached(r.node->name) + 8;
}

TreeExplorer::Layout TreeExplorer::layoutFor(SDL_Rect area, const std::vector<Row>& rows) {
    Layout L;
    L.viewW = area.w - 1;                                  // 右端の境界線の分
    for (const auto& r : rows) L.contentW = std::max(L.contentW, rowWidth(r));

    L.body = { area.x, area.y + tabH(), area.w, std::max(0, area.h - tabH()) };
    L.hbar = L.contentW > L.viewW;
    if (L.hbar) {
        L.bar = { area.x, L.body.y + L.body.h - kHBarH, L.viewW, kHBarH };
        L.body.h = std::max(0, L.body.h - kHBarH);
    }
    L.visible = std::max(1, L.body.h / gLineH);

    scrollX_ = std::clamp(scrollX_, 0, std::max(0, L.contentW - L.viewW));
    if (L.hbar) {
        const int trackW = L.bar.w;
        const int knobW = std::min(trackW, std::max(24, (int)((long long)trackW * L.viewW / L.contentW)));
        const int maxScroll = L.contentW - L.viewW;
        const int range = trackW - knobW;
        const int kx = L.bar.x + (maxScroll > 0 ? (int)((long long)scrollX_ * range / maxScroll) : 0);
        L.knob = { kx, L.bar.y + 2, knobW, L.bar.h - 4 };
    }
    return L;
}

void TreeExplorer::setScrollFromKnob(const Layout& L, int knobX) {
    const int range = L.bar.w - L.knob.w;
    const int maxScroll = L.contentW - L.viewW;
    if (range <= 0 || maxScroll <= 0) { scrollX_ = 0; return; }
    scrollX_ = (int)((long long)std::clamp(knobX - L.bar.x, 0, range) * maxScroll / range);
}

void TreeExplorer::dragScroll(SDL_Rect area, int x) {
    std::vector<Row> rows = flatten();
    const Layout L = layoutFor(area, rows);
    if (!L.hbar) { dragH_ = false; return; }
    setScrollFromKnob(L, x - dragOffset_);
}

TreeExplorer::Action TreeExplorer::click(SDL_Rect area, int x, int y, int clicks) {
    std::vector<Row> rows = flatten();
    const Layout L = layoutFor(area, rows);

    // 横スクロールバー: つまみを掴む / トラックをクリックでその位置へ
    if (L.hbar && inRect(L.bar, x, y)) {
        dragH_ = true;
        const SDL_Rect grab{ L.knob.x, L.bar.y, L.knob.w, L.bar.h };
        if (inRect(grab, x, y)) {
            dragOffset_ = x - L.knob.x;
        }
        else {
            dragOffset_ = L.knob.w / 2;
            setScrollFromKnob(L, x - dragOffset_);
        }
        return Action::None;
    }

    if (y < L.body.y || y >= L.body.y + L.body.h) return Action::None;
    const int idx = scroll_ + (y - L.body.y) / gLineH;
    if (idx < 0 || idx >= (int)rows.size()) return Action::None;

    Node& n = *rows[idx].node;
    selected_ = path2string_s(n.path);
    if (n.isDir) {
        if (clicks <= 1) toggle(n);          // ダブルクリックで開閉が打ち消し合わないように
        return Action::None;
    }
    if (clicks >= 2) return openFor(n);
    return Action::None;
}

TreeExplorer::Action TreeExplorer::key(SDL_Keycode key, SDL_Rect area) {
    std::vector<Row> rows = flatten();
    if (rows.empty()) return Action::None;
    const Layout L = layoutFor(area, rows);
    const int visible = L.visible;
    const int n = (int)rows.size();
    const int idx = indexOfSelected(rows);
    auto select = [&](int i) {
        i = std::clamp(i, 0, n - 1);
        selected_ = path2string_s(rows[i].node->path);
        needReveal_ = true;
    };

    switch (key) {
    case SDLK_DOWN:     select(idx < 0 ? 0 : idx + 1); break;
    case SDLK_UP:       select(idx < 0 ? 0 : idx - 1); break;
    case SDLK_PAGEDOWN: select(idx < 0 ? 0 : idx + visible); break;
    case SDLK_PAGEUP:   select(idx < 0 ? 0 : idx - visible); break;
    case SDLK_HOME:     select(0); break;
    case SDLK_END:      select(n - 1); break;
    case SDLK_RIGHT:
        if (idx >= 0 && rows[idx].node->isDir) {
            Node* nd = rows[idx].node;
            if (!nd->expanded) toggle(*nd);
            else if (!nd->children.empty()) { selected_ = path2string_s(nd->children[0].path); needReveal_ = true; }
        }
        break;
    case SDLK_LEFT:
        if (idx >= 0) {
            Node* nd = rows[idx].node;
            if (nd->isDir && nd->expanded) toggle(*nd);
            else if (rows[idx].parent && rows[idx].parent != &rootNode_) {
                selected_ = path2string_s(rows[idx].parent->path);
                needReveal_ = true;
            }
        }
        break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        if (idx >= 0) {
            Node* nd = rows[idx].node;
            if (nd->isDir) toggle(*nd);
            else return openFor(*nd);
        }
        break;
    default: break;
    }
    return Action::None;
}

void TreeExplorer::wheel(SDL_Rect area, int dx, int dy) {
    std::vector<Row> rows = flatten();
    const Layout L = layoutFor(area, rows);
    const int total = (int)rows.size();
    scroll_ = std::clamp(scroll_ - dy * 3, 0, std::max(0, total - L.visible));
    scrollX_ = std::clamp(scrollX_ + dx * 30, 0, std::max(0, L.contentW - L.viewW));
}

void TreeExplorer::render(SDL_Renderer* ren, SDL_Rect area, bool focused) {
    fillRect(ren, area, { 30, 31, 38, 255 });

    // ヘッダ(タブバーと同じ高さ)
    SDL_Rect head{ area.x, area.y, area.w, tabH() };
    fillRect(ren, head, kStatusBg);
    SDL_RenderSetClipRect(ren, &head);
    std::string title = path2string_s(root_.filename());
    if (title.empty()) title = path2string_s(root_);
    drawText(ren, title, area.x + 8, area.y + 3, kLineNo);
    SDL_RenderSetClipRect(ren, nullptr);

    std::vector<Row> rows = flatten();
    Layout L = layoutFor(area, rows);
    const SDL_Rect body = L.body;
    const int total = (int)rows.size();

    // 選択行が見えるように縦横にスクロール(キー操作・タブ切り替え・ファイルを開いたとき)
    if (needReveal_) {
        const int idx = indexOfSelected(rows);
        if (idx >= 0) {
            if (idx < scroll_) scroll_ = idx;
            if (idx >= scroll_ + L.visible) scroll_ = idx - L.visible + 1;

            // 行全体が入らないほど長い行は「行頭のアイコンと名前の数文字」が見えれば十分とし、
            // 不必要に動かさない(動かすと他の行の左側が切れてしまうため)
            const int left = 8 + rows[idx].depth * 14;
            const int need = std::min(rowWidth(rows[idx]), left + 36 + 60);
            if (need > scrollX_ + L.viewW) scrollX_ = need - L.viewW;
            if (left < scrollX_ + 8) scrollX_ = std::max(0, left - 8);   // 左に隠れているときは行頭へ
        }
        needReveal_ = false;
        L = layoutFor(area, rows);          // scrollX_ の範囲とつまみ位置を更新
    }
    scroll_ = std::clamp(scroll_, 0, std::max(0, total - L.visible));

    SDL_RenderSetClipRect(ren, &body);
    for (int i = 0; i < L.visible; ++i) {
        const int idx = scroll_ + i;
        if (idx >= total) break;
        const Row& r = rows[idx];
        const Node& n = *r.node;
        const int y = body.y + i * gLineH;
        const std::string pstr = path2string_s(n.path);

        // 選択の背景と「開いているファイル」の目印は、横スクロールしても動かさない
        if (pstr == selected_)
            fillRect(ren, { body.x, y, body.w - 1, gLineH }, focused ? kSel : SDL_Color{ 55, 60, 80, 255 });
        const bool active = !n.isDir && pstr == activeKey_;
        if (active) fillRect(ren, { body.x, y, 2, gLineH }, { 100, 150, 220, 255 });

        const int x = body.x + 8 + r.depth * 14 - scrollX_;
        if (n.isDir) drawArrow(ren, x, y + (gLineH - (n.expanded ? 5 : 9)) / 2, n.expanded);

        const int ix = x + 14;
        if (n.isDir) {   // 元の dir_icon / file_icon と同じ配色
            fillRect(ren, { ix, y + (gLineH - 12) / 2, 6, 3 }, { 255, 200, 82, 255 });
            fillRect(ren, { ix, y + (gLineH - 12) / 2 + 2, 15, 10 }, { 255, 200, 82, 255 });
        }
        else {
            fillRect(ren, { ix + 2, y + (gLineH - 14) / 2, 11, 14 }, { 245, 245, 245, 255 });
        }

        SDL_Color tc;
        if (n.isDir) tc = { 255, 225, 150, 255 };
        else if (isOpenable(n.path)) tc = active ? SDL_Color{ 255, 255, 255, 255 } : kWhite;
        else tc = { 125, 125, 140, 255 };   // .lua 以外は開けないので暗く
        drawText(ren, n.name, ix + 22, y, tc);
    }
    SDL_RenderSetClipRect(ren, nullptr);

    // 横スクロールバー(元の Hscroll_slider に相当)
    if (L.hbar) {
        fillRect(ren, L.bar, { 45, 47, 58, 255 });
        fillRect(ren, L.knob, dragH_ ? SDL_Color{ 150, 150, 175, 255 } : SDL_Color{ 105, 105, 128, 255 });
    }

    fillRect(ren, { area.x + area.w - 1, area.y, 1, area.h }, { 60, 60, 72, 255 });   // 境界線
}

// ============================================================
// menu_bar
// ============================================================

MenuBar::Item* MenuBar::find(int id) {
    for (auto& m : menus_)
        for (auto& it : m.items)
            if (it.id == id) return &it;
    return nullptr;
}

SDL_Rect MenuBar::titleRect(int i) const {
    int x = 4;
    for (int k = 0; k < i; ++k) x += textW(menus_[k].title) + 20;
    return { x, 0, textW(menus_[i].title) + 20, gTop };
}

int MenuBar::hitTitle(int x, int y) const {
    for (int i = 0; i < (int)menus_.size(); ++i)
        if (inRect(titleRect(i), x, y)) return i;
    return -1;
}

// m 番目のメニューのドロップダウンの枠と、各項目の矩形(区切り線を含む)
void MenuBar::layoutDrop(int m, SDL_Rect& box, std::vector<SDL_Rect>& rects) const {
    const auto& items = menus_[m].items;
    int w = 0;
    for (const auto& it : items) {
        if (it.id == 0) continue;
        int iw = textW(it.label) + (it.shortcut.empty() ? 0 : 32 + textW(it.shortcut));
        w = std::max(w, iw);
    }
    w = std::max(w + 24 + 16, 200);   // 左: チェック欄 / 右: 余白

    const SDL_Rect t = titleRect(m);
    const int rowH = gLineH + 4;
    int cy = gTop + 3;
    rects.clear();
    for (const auto& it : items) {
        const int h = (it.id == 0) ? 9 : rowH;
        rects.push_back({ t.x, cy, w, h });
        cy += h;
    }
    box = { t.x, gTop, w, cy - gTop + 3 };
}

bool MenuBar::openByMnemonic(char c) {
    for (int i = 0; i < (int)menus_.size(); ++i) {
        if (menus_[i].mnemonic && std::tolower((unsigned char)menus_[i].mnemonic) == std::tolower((unsigned char)c)) {
            open_ = i;
            hover_ = -1;
            return true;
        }
    }
    return false;
}

const MenuBar::Item* MenuBar::click(int x, int y) {
    const int t = hitTitle(x, y);
    if (t >= 0) {                       // タイトル: 開閉
        open_ = (open_ == t) ? -1 : t;
        hover_ = -1;
        return nullptr;
    }
    if (open_ < 0) return nullptr;

    SDL_Rect box;
    std::vector<SDL_Rect> rects;
    layoutDrop(open_, box, rects);
    auto& items = menus_[open_].items;
    for (int i = 0; i < (int)rects.size(); ++i) {
        if (!inRect(rects[i], x, y)) continue;
        if (items[i].id == 0 || !items[i].enabled) return nullptr;   // 区切り線・無効項目では閉じない
        const Item* it = &items[i];
        close();
        return it;
    }
    if (!inRect(box, x, y)) close();    // 外側のクリックで閉じる
    return nullptr;
}

void MenuBar::hover(int x, int y) {
    if (open_ < 0) return;
    const int t = hitTitle(x, y);
    if (t >= 0 && t != open_) { open_ = t; hover_ = -1; return; }

    SDL_Rect box;
    std::vector<SDL_Rect> rects;
    layoutDrop(open_, box, rects);
    hover_ = -1;
    for (int i = 0; i < (int)rects.size(); ++i) {
        if (inRect(rects[i], x, y) && menus_[open_].items[i].id != 0) { hover_ = i; break; }
    }
}

const MenuBar::Item* MenuBar::key(SDL_Keycode k) {
    if (open_ < 0) return nullptr;
    auto& items = menus_[open_].items;
    const int n = (int)items.size();
    const int m = (int)menus_.size();

    // 区切り線と無効項目を飛ばして移動
    auto move = [&](int d) {
        if (n == 0) return;
        int i = hover_;
        for (int c = 0; c <= n; ++c) {
            i = (i < 0) ? (d > 0 ? 0 : n - 1) : (i + d + n) % n;
            if (items[i].id != 0 && items[i].enabled) { hover_ = i; return; }
        }
    };

    switch (k) {
    case SDLK_DOWN:  move(1); break;
    case SDLK_UP:    move(-1); break;
    case SDLK_LEFT:  open_ = (open_ - 1 + m) % m; hover_ = -1; break;
    case SDLK_RIGHT: open_ = (open_ + 1) % m; hover_ = -1; break;
    case SDLK_ESCAPE: close(); break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        if (hover_ >= 0 && items[hover_].id != 0 && items[hover_].enabled) {
            const Item* it = &items[hover_];
            close();
            return it;
        }
        break;
    default: break;
    }
    return nullptr;
}

void MenuBar::render(SDL_Renderer* ren, int winW) {
    // バー
    fillRect(ren, { 0, 0, winW, gTop }, { 36, 38, 48, 255 });
    fillRect(ren, { 0, gTop - 1, winW, 1 }, { 60, 60, 72, 255 });
    for (int i = 0; i < (int)menus_.size(); ++i) {
        SDL_Rect t = titleRect(i);
        if (open_ == i) fillRect(ren, t, { 60, 70, 100, 255 });
        drawText(ren, menus_[i].title, t.x + 10, (gTop - gLineH) / 2, open_ == i ? kWhite : SDL_Color{ 190, 190, 205, 255 });
    }
    if (open_ < 0) return;

    // ドロップダウン
    SDL_Rect box;
    std::vector<SDL_Rect> rects;
    layoutDrop(open_, box, rects);
    fillRect(ren, box, { 45, 47, 58, 255 });
    drawRectOutline(ren, box, { 100, 100, 125, 255 });

    const auto& items = menus_[open_].items;
    for (int i = 0; i < (int)items.size(); ++i) {
        const Item& it = items[i];
        const SDL_Rect r = rects[i];
        if (it.id == 0) {
            fillRect(ren, { r.x + 8, r.y + r.h / 2, r.w - 16, 1 }, { 80, 80, 95, 255 });
            continue;
        }
        if (hover_ == i && it.enabled) fillRect(ren, { r.x + 1, r.y, r.w - 2, r.h }, kSel);
        const SDL_Color tc = it.enabled ? kWhite : SDL_Color{ 110, 110, 125, 255 };
        const int ty = r.y + (r.h - gLineH) / 2;
        drawText(ren, it.label, r.x + 24, ty, tc);
        if (!it.shortcut.empty())
            drawText(ren, it.shortcut, r.x + r.w - 12 - textW(it.shortcut), ty,
                it.enabled ? SDL_Color{ 150, 150, 170, 255 } : SDL_Color{ 95, 95, 110, 255 });
        if (it.checked) {   // チェックマーク(線で描く)
            const int cx = r.x + 8, cy = r.y + r.h / 2;
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(ren, tc.r, tc.g, tc.b, 255);
            SDL_RenderDrawLine(ren, cx, cy, cx + 3, cy + 4);
            SDL_RenderDrawLine(ren, cx + 3, cy + 4, cx + 9, cy - 3);
            SDL_RenderDrawLine(ren, cx, cy + 1, cx + 3, cy + 5);
            SDL_RenderDrawLine(ren, cx + 3, cy + 5, cx + 9, cy - 2);
        }
    }
}
