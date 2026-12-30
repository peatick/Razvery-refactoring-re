// app.cpp : エディタ本体(ドキュメント / 検索バー / App)
// (旧 document.cpp, search.cpp, app.cpp を統合)
#include "app.h"

using namespace ui;

// ============================================================
// document
// ============================================================

std::string Document::title() const {
    if (!path.empty()) return path2string_s(str2path(path).filename());
    return untitledNo > 1 ? "untitled " + std::to_string(untitledNo) : "untitled";
}

void Document::load(const std::string& p) {
    path = p;
    key = ProjectScripts::keyOf(p);
    ed.buf.setAllText(ui::readFile(p));
    ed.cursor = { 0, 0 };
    ed.selAnchor = { 0, 0 };
    ed.hasSelection = false;
    savedText = ed.buf.allText();
    dirty = true;
}

bool Document::save() {
    if (path.empty()) return false;
    std::string t = ed.buf.allText();
    if (!ui::writeFile(path, t)) return false;
    savedText = t;
    modified = false;
    dirty = true;
    return true;
}

void Document::relex() {
    std::string src = ed.buf.allText();
    lexer = std::make_unique<lualex::LuaLexer>(src);
    modified = (src != savedText);
    dirty = false;
}

// ============================================================
// search
// ============================================================

void SearchBar::show(Editor& text) {
    if (!visible) {
        visible = true;
        if (text.hasSelection && text.selMin().row == text.selMax().row) {
            std::string s = text.selectedText();
            if (!s.empty()) input.buf.setAllText(s);
        }
    }
    input.selectAll();
    recompute(text);
}

void SearchBar::hide() {
    visible = false;
    matches.clear();
    curMatch = -1;
}

void SearchBar::recompute(const Editor& text) {
    matches.clear();
    curMatch = -1;
    std::string q = lowerAscii(input.buf.line(0));
    if (q.empty()) return;
    for (int r = 0; r < text.buf.numLines(); ++r) {
        std::string ln = lowerAscii(text.buf.line(r));
        size_t p = ln.find(q);
        while (p != std::string::npos) {
            matches.push_back({ r, (int)p, (int)q.size() });
            p = ln.find(q, p + q.size());
        }
    }
}

bool SearchBar::selIsMatch(const Editor& text, int i) const {
    if (i < 0 || i >= (int)matches.size() || !text.hasSelection) return false;
    const Match& m = matches[i];
    return text.selMin() == TextBuffer::Pos{ m.row, m.col } &&
           text.selMax() == TextBuffer::Pos{ m.row, m.col + m.len };
}

void SearchBar::selectMatch(Editor& text, int i, int viewRows) {
    const Match& m = matches[i];
    text.selAnchor = { m.row, m.col };
    text.cursor = { m.row, m.col + m.len };
    text.hasSelection = true;
    if (m.row < text.scrollRow || m.row >= text.scrollRow + viewRows)
        text.scrollRow = std::max(0, m.row - viewRows / 2);
}

void SearchBar::jumpNearest(Editor& text, int viewRows) {
    if (matches.empty()) return;
    TextBuffer::Pos start = text.hasSelection ? text.selMin() : text.cursor;
    int idx = 0;
    for (int i = 0; i < (int)matches.size(); ++i)
        if (!(matchPos(i) < start)) { idx = i; break; }
    curMatch = idx;
    selectMatch(text, idx, viewRows);
}

void SearchBar::onQueryChanged(Editor& text, int viewRows) {
    recompute(text);
    jumpNearest(text, viewRows);
}

void SearchBar::jump(Editor& text, int dir, int viewRows) {
    const int n = (int)matches.size();
    if (n == 0) return;
    int idx;
    if (selIsMatch(text, curMatch)) {
        idx = (curMatch + dir + n) % n;
    }
    else {
        TextBuffer::Pos ref = text.hasSelection ? (dir > 0 ? text.selMax() : text.selMin()) : text.cursor;
        if (dir > 0) {
            idx = 0;
            for (int i = 0; i < n; ++i) if (!(matchPos(i) < ref)) { idx = i; break; }
        }
        else {
            idx = n - 1;
            for (int i = n - 1; i >= 0; --i) if (matchPos(i) < ref) { idx = i; break; }
        }
    }
    curMatch = idx;
    selectMatch(text, idx, viewRows);
}

void SearchBar::drawHighlights(SDL_Renderer* ren, const Editor& text, int row, int y, int x0) const {
    if (!visible) return;
    const std::string& ln = text.buf.line(row);
    for (int i = 0; i < (int)matches.size(); ++i) {
        const Match& m = matches[i];
        if (m.row != row) continue;
        int xf = textW(ln.substr(0, m.col));
        int xt = textW(ln.substr(0, m.col + m.len));
        fillRect(ren, { x0 + xf, y, xt - xf, gLineH }, i == curMatch ? kMatchCur : kMatch);
    }
}

SDL_Rect SearchBar::rect(int winW) const { return { winW - 380, gTop + tabH(), 380, gLineH + 10 }; }

SDL_Rect SearchBar::inputRect(int winW) const {
    SDL_Rect s = rect(winW);
    return { s.x + 60, s.y + 4, s.w - 60 - 100, gLineH + 2 };
}

void SearchBar::render(SDL_Renderer* ren, int winW, bool focused, bool caretOn) {
    SDL_Rect sr = rect(winW);
    SDL_Rect in = inputRect(winW);
    fillRect(ren, sr, { 55, 55, 66, 255 });
    drawRectOutline(ren, sr, { 90, 90, 110, 255 });
    drawText(ren, "Find:", sr.x + 6, sr.y + 5, kLineNo);

    drawLineEdit(ren, input, in, focused, caretOn);

    // 件数表示
    const std::string& q = input.buf.line(0);
    std::string cnt;
    SDL_Color cc = kLineNo;
    if (q.empty()) cnt = "";
    else if (matches.empty()) { cnt = "No results"; cc = { 230, 110, 110, 255 }; }
    else cnt = std::to_string(curMatch >= 0 ? curMatch + 1 : 0) + " / " + std::to_string(matches.size());
    drawText(ren, cnt, sr.x + sr.w - 8 - textW(cnt), sr.y + 5, cc);
}

// ============================================================
// app
// ============================================================

namespace {

void drawMessageBox(SDL_Renderer* ren, int winW, int winH, const std::string& line1, const std::string& line2) {
    fillRect(ren, { 0, 0, winW, winH }, { 0, 0, 0, 150 });
    int w = std::min(std::max(textW(line1), textW(line2)) + 40, winW - 20);
    int h = gLineH * 2 + 40;
    SDL_Rect b{ (winW - w) / 2, (winH - h) / 2, w, h };
    fillRect(ren, b, { 50, 52, 62, 255 });
    drawRectOutline(ren, b, { 100, 100, 120, 255 });
    drawText(ren, line1, b.x + 20, b.y + 14, kWhite);
    drawText(ren, line2, b.x + 20, b.y + 14 + gLineH + 8, kLineNo);
}

}  // namespace

// ================= 初期化・終了 =================
bool App::init(const std::vector<std::string>& files, const char* fontPath) {
    win_ = SDL_CreateWindow("Lua Editor", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        winW_, winH_, SDL_WINDOW_RESIZABLE);
    if (!win_) return false;
    ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_ACCELERATED);
    if (!ren_) ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_SOFTWARE);
    if (!ren_) return false;

    gFont = openFont(fontPath);
    if (!gFont) {
        SDL_Log("font not found: %s", TTF_GetError());
        return false;
    }
    gLineH = TTF_FontLineSkip(gFont) + 2;
    smallFont_ = openFontSized(fontPath, FONTSML_SIZE);
    if (!smallFont_) smallFont_ = gFont;
    bigFont_ = openFontSized(fontPath, 44);
    if (!bigFont_) bigFont_ = gFont;
    gTop = gLineH + 6;                 // メニューバーの高さ

    search_.init();
    const bool projectLoaded = project_.loadConfig();   // Project.MDGW があればプロジェクトを読み込む
    for (const auto& f : files) openFile(f);
    if (docs_.empty()) newDoc();

    cursorSplit_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_SIZEWE);
    initMenus();
    initTree();
    if (!projectLoaded) beginNewProject();   // 設定が無い(または指す先が無い)ときはフォルダを選んで作成

    SDL_StartTextInput();
    return true;
}

void App::run() {
    running_ = true;
    while (running_) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) handleEvent(e);
        pollGame();
        render();
        SDL_Delay(8);
    }
}

void App::shutdown() {
    game_.stop();                       // ゲームのウィンドウ(と Lua)を先に片付ける
    paint_.shutdown();                  // レンダラーを壊す前に、テクスチャを持つものを片付ける
    map_.shutdown();
    sound_.shutdown();
    if (smallFont_ && smallFont_ != gFont) TTF_CloseFont(smallFont_);
    smallFont_ = nullptr;
    if (bigFont_ && bigFont_ != gFont) TTF_CloseFont(bigFont_);
    bigFont_ = nullptr;
    docs_.clear();
    if (cursorSplit_) { SDL_FreeCursor(cursorSplit_); cursorSplit_ = nullptr; }
    if (gFont) { TTF_CloseFont(gFont); gFont = nullptr; }
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    ren_ = nullptr;
    win_ = nullptr;
}

void App::status(const std::string& msg) {
    statusMsg_ = msg;
    statusUntil_ = SDL_GetTicks() + 4000;
}

fs::path App::defaultDir() {
    if (!docs_.empty() && !doc().path.empty()) return str2path(doc().path).parent_path();
    if (project_.hasRoot()) return project_.scriptDir();
    return fs::current_path();
}

// ================= タブ・ファイル =================
void App::registerDocDefs(Document& d) {
    if (d.lexer) project_.setDefinitions(d.key, d.lexer->definedFunctions());
}

void App::onDocChanged() {
    dragging_ = false;
    completion_.hide();
    complDirty_ = false;
    if (search_.visible) search_.recompute(doc().ed);
    syncTree();
}

void App::newDoc() {
    auto d = std::make_unique<Document>();
    d->untitledNo = ++untitledCounter_;
    d->key = "untitled:" + std::to_string(d->untitledNo);
    d->ed.init();
    d->relex();
    docs_.push_back(std::move(d));
    cur_ = (int)docs_.size() - 1;
    onDocChanged();
}

void App::openFile(const std::string& path) {
    const std::string key = ProjectScripts::keyOf(path);
    for (int i = 0; i < (int)docs_.size(); ++i) {
        if (docs_[i]->key == key) { switchTo(i); return; }   // 既に開いている
    }

    auto d = std::make_unique<Document>();
    d->ed.init();
    d->load(path);
    d->relex();

    // 空の新規ドキュメントが1つだけなら置き換える
    if (docs_.size() == 1 && doc().path.empty() && doc().ed.buf.allText().empty()) {
        project_.remove(doc().key);
        docs_[0] = std::move(d);
        cur_ = 0;
    }
    else {
        docs_.push_back(std::move(d));
        cur_ = (int)docs_.size() - 1;
    }
    registerDocDefs(doc());
    onDocChanged();
    status("Opened " + doc().title());
}

void App::switchTo(int index) {
    if (docs_.empty()) return;
    int n = (int)docs_.size();
    cur_ = ((index % n) + n) % n;
    onDocChanged();
}

void App::closeTab(int index) {
    if (index < 0 || index >= (int)docs_.size()) return;
    {
        Document& d = *docs_[index];
        project_.remove(d.key);
        // プロジェクト内のファイルなら、ディスク上の内容で索引を戻す
        std::error_code ec;
        if (!d.path.empty() && fs::exists(str2path(d.path), ec) && project_.inProject(d.path))
            project_.setFromFile(d.path);
    }
    docs_.erase(docs_.begin() + index);
    if (docs_.empty()) { newDoc(); return; }
    if (index < cur_) --cur_;
    cur_ = std::clamp(cur_, 0, (int)docs_.size() - 1);
    onDocChanged();
}

void App::requestClose(int index) {
    if (index < 0 || index >= (int)docs_.size()) return;
    Document& d = *docs_[index];
    if (d.dirty) d.relex();
    if (d.modified) {
        closeIdx_ = index;
        modal_ = Modal::ConfirmClose;
    }
    else {
        closeTab(index);
    }
}

void App::saveAndClose(int index) {
    if (index < 0 || index >= (int)docs_.size()) return;
    if (docs_[index]->path.empty()) {
        closeAfterSave_ = true;
        beginSaveAs(index);
    }
    else if (saveDoc(index)) {
        closeTab(index);
    }
}

bool App::saveDoc(int index) {
    if (index < 0 || index >= (int)docs_.size()) return false;
    Document& d = *docs_[index];
    if (d.path.empty()) { beginSaveAs(index); return false; }
    if (!d.save()) { status("Save failed: " + d.title()); return false; }
    status("Saved " + d.title());
    return true;
}

void App::requestQuit() {
    for (auto& d : docs_) {
        if (d->dirty) d->relex();
        if (d->modified) { modal_ = Modal::ConfirmQuit; return; }
    }
    if (toolsModified()) { modal_ = Modal::ConfirmQuit; return; }
    running_ = false;
}

void App::setProjectRoot(const std::string& dir, bool create) {
    if (!(create ? project_.newProject(dir) : project_.setRoot(dir))) { status("Invalid folder"); return; }
    for (auto& d : docs_) registerDocDefs(*d);   // 開いているファイルの(未保存の)定義を戻す
    tree_.setRoot(project_.root());
    tree_.expandTo(project_.scriptDir());
    syncTree();
    std::string msg = std::string(create ? "Project created: " : "Project: ") +
        path2string_s(project_.root().filename()) +
        " (" + std::to_string(project_.fileCount()) + " scripts)";
    if (!project_.configWritten()) msg += "  [Project.MDGW could not be written]";
    status(msg);
}

// ================= ダイアログ =================
void App::beginOpen() {
    purpose_ = Purpose::Open;
    fs::path start = defaultDir();
    if (mode_ == EditMode::Music) start = musicDir();
    else if (mode_ != EditMode::Script && project_.hasRoot()) {      // 画像は img、マップは maps から始める
        std::error_code ec;
        const fs::path sub = project_.root() / (mode_ == EditMode::Paint ? "img" : "maps");
        if (fs::is_directory(sub, ec)) start = sub;
    }
    dialog_.open(FileDialog::Mode::Open, start, "", "", "", openExts());
    modal_ = Modal::FileDialog;
}

void App::beginSaveAs(int index) {
    if (index < 0 || index >= (int)docs_.size()) return;
    purpose_ = Purpose::SaveAs;
    dialogDoc_ = index;
    Document& d = *docs_[index];
    std::string name = d.path.empty() ? "" : path2string_s(str2path(d.path).filename());
    fs::path start = d.path.empty() ? defaultDir() : str2path(d.path).parent_path();
    dialog_.open(FileDialog::Mode::SaveAs, start, name);
    modal_ = Modal::FileDialog;
}

void App::beginNewProject() {
    purpose_ = Purpose::NewProject;
    std::error_code ec;
    dialog_.open(FileDialog::Mode::Folder, project_.hasRoot() ? project_.root() : fs::current_path(ec), "",
        "New Project - Select Folder",
        "Creates img / script / maps / music and Project.MDGW here");
    modal_ = Modal::FileDialog;
}

void App::beginFolder() {
    purpose_ = Purpose::Folder;
    dialog_.open(FileDialog::Mode::Folder, project_.hasRoot() ? project_.root() : defaultDir());
    modal_ = Modal::FileDialog;
}

void App::afterDialog() {
    modal_ = Modal::None;
    const bool ok = dialog_.accepted();
    const std::string res = dialog_.result();

    switch (purpose_) {
    case Purpose::Open:
        if (ok) openPath(res);
        break;
    case Purpose::SaveAs:
        if (mode_ != EditMode::Script) { if (ok) saveToolAs(res); break; }
        if (ok && dialogDoc_ >= 0 && dialogDoc_ < (int)docs_.size()) {
            Document& d = *docs_[dialogDoc_];
            project_.remove(d.key);
            d.path = res;
            d.key = ProjectScripts::keyOf(res);
            if (d.save()) {
                registerDocDefs(d);
                tree_.refresh();      // 新しいファイルをツリーに出す
                syncTree();
                status("Saved " + d.title());
                if (closeAfterSave_) closeTab(dialogDoc_);
            }
            else {
                status("Save failed: " + d.title());
            }
        }
        closeAfterSave_ = false;
        break;
        case Purpose::ExportWave:
    case Purpose::ExportSong: {
        if (!ok) break;
        const auto what = purpose_ == Purpose::ExportSong ? SoundWidget::Request::ExportSong
                                                          : SoundWidget::Request::ExportWave;
        if (sound_.exportTo(what, res)) { tree_.refresh(); status("Exported " + path2string_s(str2path(res).filename())); }
        else status("Export failed");
        break;
    }
    case Purpose::Folder:
        if (ok) setProjectRoot(res);
        break;
    case Purpose::NewProject:
        if (ok) setProjectRoot(res, true);
        else status("No project. Use File > New Project... to create one");
        break;
    }
}

void App::handleConfirmKey(SDL_Keycode key) {
    const bool yes = (key == SDLK_y), no = (key == SDLK_n), esc = (key == SDLK_ESCAPE);
    if (!yes && !no && !esc) return;

    if (modal_ == Modal::ConfirmClose) {
        modal_ = Modal::None;
        int idx = closeIdx_;
        closeIdx_ = -1;
        if (yes) saveAndClose(idx);
        else if (no) closeTab(idx);
    }
    else if (modal_ == Modal::ConfirmQuit) {
        if (yes) running_ = false;
        else modal_ = Modal::None;
    }
    swallowText_ = true;   // 押したキー(y/n)の TEXTINPUT が本文に入らないようにする
}

// ================= 検索 =================
void App::openSearch() {
    completion_.hide();
    search_.show(textEd());
    focus_ = Focus::Search;
}

void App::closeSearch() {
    search_.hide();
    focus_ = Focus::Text;
}

// ================= 入力 =================
TextBuffer::Pos App::hit(int px, int py) {
    Editor& ed = textEd();
    int row = ed.scrollRow + (py - top() - kPadTop) / gLineH;
    row = std::clamp(row, 0, ed.buf.numLines() - 1);
    int x = px - textX() + ed.scrollX;
    return { row, hitCol(ed.buf.line(row), x) };
}

void App::onKey(const SDL_KeyboardEvent& k) {
    const SDL_Keycode key = k.keysym.sym;
    const bool ctrl = (k.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
    const bool shift = (k.keysym.mod & KMOD_SHIFT) != 0;
    touch();

    // --- グローバルなショートカット ---
    // Alt+頭文字でメニューを開く(File: Alt+F など)
    if ((k.keysym.mod & KMOD_ALT) && !ctrl && key >= SDLK_a && key <= SDLK_z) {
        if (menu_.openByMnemonic(static_cast<char>(key))) { completion_.hide(); return; }
    }
    if (key == SDLK_F5) { if (shift) stopGame(); else playGame(); return; }      // F5: 実行 / Shift+F5: 停止
    if (ctrl) {
        switch (key) {
        case SDLK_f: if (mode_ == EditMode::Script) openSearch(); return;
        case SDLK_s: if (shift) saveAsForMode(); else saveForMode(); return;
        case SDLK_o: if (shift) beginFolder(); else beginOpen(); return;
        case SDLK_n: if (shift) beginNewProject(); else newForMode(); return;
        case SDLK_b: toggleTree(); return;   // エクスプローラーの表示/非表示
        case SDLK_e:   // Ctrl+Shift+E: エクスプローラーへフォーカス
            if (shift) {
                treeVisible_ = true;
                syncLeft();
                completion_.hide();
                focus_ = Focus::Tree;
                return;
            }
            break;
        case SDLK_SPACE:   // 候補を強制表示
            if (mode_ == EditMode::Script && focus_ == Focus::Text) { complDirty_ = true; complForce_ = true; }
            return;
        case SDLK_w: if (mode_ == EditMode::Script) requestClose(cur_); return;
        case SDLK_q: requestQuit(); return;
        case SDLK_1: setMode(EditMode::Script); return;
        case SDLK_2: setMode(EditMode::Paint); return;
        case SDLK_3: setMode(EditMode::Map); return;
        case SDLK_4: setMode(EditMode::Music); return;
        case SDLK_TAB: if (mode_ == EditMode::Script) switchTo(cur_ + (shift ? -1 : 1)); return;
        case SDLK_PAGEDOWN: if (mode_ == EditMode::Script) switchTo(cur_ + 1); return;
        case SDLK_PAGEUP: if (mode_ == EditMode::Script) switchTo(cur_ - 1); return;
        default: break;
        }
    }
    // ペイント / マップでは、残りのキーはそのツールへ渡す(ツリーにフォーカスがあるときを除く)
    if (mode_ != EditMode::Script && focus_ != Focus::Tree) {
        SDL_Event ev{};
        ev.type = SDL_KEYDOWN;
        ev.key = k;
        forwardToTool(ev);
        return;
    }

    if (key == SDLK_ESCAPE) {
        if (completion_.visible) { completion_.hide(); return; }
        if (focus_ == Focus::Tree) { focus_ = Focus::Text; return; }
        if (focusEd().imeComposing.empty() && search_.visible) closeSearch();
        return;
    }
    if (key == SDLK_F3 && search_.visible) { search_.jump(textEd(), shift ? -1 : 1, viewRows()); return; }

    // --- エクスプローラーにフォーカスがあるとき ---
    if (focus_ == Focus::Tree) {
        handleTreeAction(tree_.key(key, treeRect()));
        return;
    }

    // --- 検索ボックスにフォーカスがあるとき ---
    if (focus_ == Focus::Search) {
        LineKeyResult r = lineEditKey(search_.input, k);
        if (r == LineKeyResult::Modified) {
            search_.onQueryChanged(textEd(), viewRows());
        }
        else if (r == LineKeyResult::Ignored && (key == SDLK_RETURN || key == SDLK_KP_ENTER)) {
            search_.jump(textEd(), shift ? -1 : 1, viewRows());
        }
        return;
    }

    // --- 本文 ---
    Editor& te = textEd();
    bool mod = false;

    // 候補ポップアップの操作(↑↓で選択、Tab で確定、↑↓で選んだ後なら Enter でも確定)
    if (completion_.visible && !ctrl) {
        if (key == SDLK_DOWN) { completion_.move(1); return; }
        if (key == SDLK_UP) { completion_.move(-1); return; }
        const bool enter = (key == SDLK_RETURN || key == SDLK_KP_ENTER);
        if (key == SDLK_TAB || (enter && completion_.navigated)) {
            if (completion_.accept(te)) doc().dirty = true;
            return;
        }
    }

    if (ctrl) {
        switch (key) {
        case SDLK_a: te.selectAll(); break;
        case SDLK_c: te.copy(); break;
        case SDLK_x: te.cut(); mod = true; break;
        case SDLK_v: te.paste(); mod = true; break;
        case SDLK_z: shift ? te.doRedo() : te.doUndo(); mod = true; break;
        case SDLK_y: te.doRedo(); mod = true; break;
        case SDLK_LEFT:  te.moveLeft(shift, true); break;
        case SDLK_RIGHT: te.moveRight(shift, true); break;
        case SDLK_HOME:  te.moveHome(shift, true); break;
        case SDLK_END:   te.moveEnd(shift, true); break;
        default: break;
        }
    }
    else if (te.imeComposing.empty()) {   // 変換中はIMEに任せる
        switch (key) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER: {
            // オートインデント: 現在行の先頭の空白をコピー
            const std::string& ln = te.buf.line(te.cursor.row);
            std::string indent;
            for (int i = 0; i < te.cursor.col && i < (int)ln.size() && (ln[i] == ' ' || ln[i] == '\t'); ++i)
                indent += ln[i];
            te.insertText("\n" + indent);
            mod = true;
            break;
        }
        case SDLK_TAB:       te.insertText(std::string(kTabSpaces, ' ')); mod = true; break;
        case SDLK_BACKSPACE: te.backspace(); mod = true; break;
        case SDLK_DELETE:    te.deleteForward(); mod = true; break;
        case SDLK_LEFT:      te.moveLeft(shift, false); break;
        case SDLK_RIGHT:     te.moveRight(shift, false); break;
        case SDLK_HOME:      te.moveHome(shift, false); break;
        case SDLK_END:       te.moveEnd(shift, false); break;
        case SDLK_UP:        te.moveUp(shift); break;
        case SDLK_DOWN:      te.moveDown(shift); break;
        case SDLK_PAGEUP:    te.moveCursor({ te.cursor.row - viewRows(), te.cursor.col }, shift); break;
        case SDLK_PAGEDOWN:  te.moveCursor({ te.cursor.row + viewRows(), te.cursor.col }, shift); break;
        default: break;
        }
    }
    if (mod) {
        doc().dirty = true;
        if (key == SDLK_BACKSPACE) complDirty_ = true;   // 単語が縮んだら候補を絞り直す
        else completion_.hide();
    }
    else {
        const bool isModifierKey = key == SDLK_LCTRL || key == SDLK_RCTRL || key == SDLK_LSHIFT ||
            key == SDLK_RSHIFT || key == SDLK_LALT || key == SDLK_RALT || key == SDLK_LGUI || key == SDLK_RGUI;
        if (!isModifierKey) completion_.hide();          // カーソル移動などで閉じる
    }
}

void App::handleEvent(const SDL_Event& e) {
    syncLeft();
        if (e.type == SDL_DROPFILE) {          // Music モードではドロップした .wav / .song を開く
        if (mode_ == EditMode::Music && modal_ == Modal::None && !game_.running()) openPath(e.drop.file);
        SDL_free(e.drop.file);
        return;
    }
    if (e.type == SDL_QUIT) { if (game_.running()) game_.stop(); requestQuit(); return; }

    if (game_.running()) {
        if (game_.owns(e)) { game_.handleEvent(e); return; }     // ゲームのウィンドウ宛て
        // ゲームが動いている間は、エディタ側の入力を止める(元の Stop_MF)。
        // ただし、止めるためのボタンと F5 だけは通す。
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
            inRect(playRect(), e.button.x, e.button.y)) stopGame();
        else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F5) stopGame();
        return;
    }
    if (e.type == SDL_TEXTINPUT && swallowText_) { swallowText_ = false; return; }
    if (e.type == SDL_KEYDOWN) swallowText_ = false;

    // --- モーダル ---
    if (modal_ == Modal::FileDialog) {
        dialog_.handleEvent(e, winW_, winH_);
        if (dialog_.finished()) afterDialog();
        return;
    }
    if (modal_ == Modal::ConfirmClose || modal_ == Modal::ConfirmQuit) {
        if (e.type == SDL_KEYDOWN) handleConfirmKey(e.key.keysym.sym);
        return;
    }

    switch (e.type) {
    case SDL_KEYDOWN:
        if (menu_.isOpen()) {               // メニューが開いている間はキーを全て渡す
            if (const MenuBar::Item* it = menu_.key(e.key.keysym.sym)) runMenuItem(*it);
            break;
        }
        onKey(e.key);
        break;
    case SDL_TEXTEDITING:
        if (focus_ == Focus::Tree || menu_.isOpen() || mode_ != EditMode::Script) break;
        lineEditComposition(focusEd(), e.edit);
        touch();
        break;
    case SDL_TEXTINPUT:
        if (focus_ == Focus::Tree || menu_.isOpen()) break;   // ツリー・メニューでは文字入力しない
        if (mode_ != EditMode::Script) { forwardToTool(e); break; }
        if (focus_ == Focus::Search) {
            lineEditText(search_.input, e.text.text);
            search_.onQueryChanged(textEd(), viewRows());
        }
        else {
            Editor& te = textEd();
            te.imeComposing.clear();
            te.imeCursor = 0;
            te.insertText(e.text.text);
            doc().dirty = true;
            complDirty_ = true;
        }
        touch();
        break;
    case SDL_MOUSEBUTTONDOWN: {
        const int mx = e.button.x, my = e.button.y;
        touch();

        // モード切り替え(メニューバー右端)
        if (!menu_.isOpen() && my < gTop && e.button.button == SDL_BUTTON_LEFT) {
            if (inRect(playRect(), mx, my)) { if (game_.running()) stopGame(); else playGame(); break; }
            const int m = modeAt(mx, my);
            if (m >= 0) { setMode((EditMode)m); break; }
        }

        // メニューバー(開いている間は、ドロップダウンが全てのクリックを受ける)
        if (menu_.isOpen() || my < gTop) {
            if (e.button.button == SDL_BUTTON_LEFT) {
                completion_.hide();
                if (const MenuBar::Item* it = menu_.click(mx, my)) runMenuItem(*it);
            }
            else {
                menu_.close();
            }
            break;
        }

        // エクスプローラー(分割線のドラッグ / ツリーの操作)
        if (treeVisible_ && my < winH_ - kStatusH) {
            if (e.button.button == SDL_BUTTON_LEFT && std::abs(mx - treeW_) <= 3) {
                draggingSplit_ = true;
                break;
            }
            if (mx < treeW_) {
                if (e.button.button == SDL_BUTTON_LEFT) {
                    focus_ = Focus::Tree;
                    completion_.hide();
                    handleTreeAction(tree_.click(treeRect(), mx, my, e.button.clicks));
                }
                break;
            }
        }

        // ペイント / マップ: ツリーの右側はそのツールが受ける
        if (mode_ != EditMode::Script) {
            if (my < winH_ - kStatusH) { focus_ = Focus::Text; forwardToTool(e); }
            break;
        }

        // タブバー
        if (my < top()) {
            tabbar::Hit h = tabbar::hitTest(mx, my, (int)docs_.size(), winW_);
            if (h.kind == tabbar::Kind::None) break;
            if (e.button.button == SDL_BUTTON_MIDDLE) requestClose(h.index);
            else if (e.button.button == SDL_BUTTON_LEFT) {
                if (h.kind == tabbar::Kind::Close) requestClose(h.index);
                else switchTo(h.index);
            }
            break;
        }
        if (e.button.button != SDL_BUTTON_LEFT) break;

        // 検索バー
        if (search_.visible && inRect(search_.rect(winW_), mx, my)) {
            focus_ = Focus::Search;
            SDL_Rect in = search_.inputRect(winW_);
            Editor& si = search_.input;
            int col = hitCol(si.buf.line(0), mx - in.x - 4 + si.scrollX);
            si.hasSelection = false;
            si.cursor = { 0, col };
            si.selAnchor = si.cursor;
            break;
        }

        // 本文
        completion_.hide();
        focus_ = Focus::Text;
        dragging_ = true;
        Editor& ed = textEd();
        auto p = hit(mx, my);
        if (e.button.clicks == 2) {
            const std::string& ln = ed.buf.line(p.row);
            ed.hasSelection = true;
            ed.selAnchor = { p.row, utf8::prevWord(ln, p.col) };
            ed.cursor = { p.row, utf8::nextWord(ln, p.col) };
        }
        else {
            bool sh = (SDL_GetModState() & KMOD_SHIFT) != 0;
            if (sh) ed.startSelection(); else ed.clearSelection();
            ed.cursor = p;
            if (!sh) ed.selAnchor = p;
        }
        break;
    }
    case SDL_MOUSEBUTTONUP:
        if (e.button.button == SDL_BUTTON_LEFT) { dragging_ = false; draggingSplit_ = false; tree_.endDrag(); }
        if (mode_ != EditMode::Script) forwardToTool(e);   // ドラッグの終了(パン・スライダー)
        break;
    case SDL_MOUSEMOTION:
        if (menu_.isOpen()) { menu_.hover(e.motion.x, e.motion.y); break; }
        if (tree_.draggingScroll()) { tree_.dragScroll(treeRect(), e.motion.x); break; }   // 横スクロールバーのドラッグ
        if (draggingSplit_) {
            treeW_ = std::clamp(e.motion.x, 120, std::max(120, winW_ / 2));
            syncLeft();
            break;
        }
        if (treeVisible_ && cursorSplit_)
            SDL_SetCursor(std::abs(e.motion.x - treeW_) <= 3 ? cursorSplit_ : SDL_GetDefaultCursor());
        if (mode_ != EditMode::Script) { forwardToTool(e); break; }
        if (dragging_) {
            Editor& ed = textEd();
            ed.hasSelection = true;
            ed.cursor = hit(e.motion.x, e.motion.y);
        }
        break;
    case SDL_MOUSEWHEEL: {
        if (menu_.isOpen()) break;
        int wx = 0, wy = 0;
        SDL_GetMouseState(&wx, &wy);
        if (treeVisible_ && wx < treeW_) {
            // Shift+ホイール / タッチパッドの横スクロールで横へ、ふつうのホイールは縦へ
            const bool shift = (SDL_GetModState() & KMOD_SHIFT) != 0;
            if (shift) tree_.wheel(treeRect(), -e.wheel.y, 0);
            else tree_.wheel(treeRect(), e.wheel.x, e.wheel.y);
            break;
        }
        if (mode_ != EditMode::Script) { forwardToTool(e); break; }
        Editor& ed = textEd();
        ed.scrollRow = std::clamp(ed.scrollRow - e.wheel.y * 3, 0, ed.buf.numLines() - 1);
        break;
    }
    default: break;
    }
}

// ================= 描画 =================
void App::relexIfNeeded() {
    Document& d = doc();
    if (!d.dirty) return;
    d.relex();
    registerDocDefs(d);
    if (search_.visible) search_.recompute(d.ed);
}

void App::updateTitle() {
    Document& d = doc();
    std::string t = (d.modified ? "* " : "") + d.title() + " - Lua Editor";
    if (mode_ != EditMode::Script) {
        const std::string f = toolFileName();
        t = std::string(currentToolModified() ? "* " : "") + (f.empty() ? "untitled" : f) +
            (mode_ == EditMode::Paint ? " - Paint - Lua Editor" :
             mode_ == EditMode::Map ? " - Map - Lua Editor" : " - Music - Lua Editor");
    }
    if (t != lastTitle_) {
        SDL_SetWindowTitle(win_, t.c_str());
        lastTitle_ = t;
    }
}

void App::render() {
    SDL_GetWindowSize(win_, &winW_, &winH_);
    syncLeft();
    if (treeVisible_) tree_.tick();
    if (!SDL_IsTextInputActive()) SDL_StartTextInput();   // ペイントのダイアログが StopTextInput することがあるため
    if (mode_ != EditMode::Script) { renderToolMode(); return; }
    Document& d = doc();
    Editor& ed = d.ed;
    const int top = ui::gTop + tabH();

    ed.lineH = gLineH;
    ed.viewRows = viewRows();
    ed.ensureCursorVisible();
    relexIfNeeded();
    updateTitle();

    // 候補の更新(字句解析が済んだ後に行う)
    if (complDirty_) {
        complDirty_ = false;
        if (focus_ == Focus::Text && modal_ == Modal::None)
            completion_.update(ed, d.lexer.get(), project_, complForce_);
        complForce_ = false;
    }

    // 横スクロール調整
    const int viewW = winW_ - textX();
    const std::string& curLn = ed.buf.line(ed.cursor.row);
    int cx = textW(curLn.substr(0, ed.cursor.col));
    if (cx < ed.scrollX) ed.scrollX = cx;
    else if (cx > ed.scrollX + viewW - 30) ed.scrollX = cx - viewW + 30;
    if (ed.scrollX < 0) ed.scrollX = 0;

    fillRect(ren_, { 0, 0, winW_, winH_ }, kBg);

    const int last = std::min(ed.scrollRow + ed.viewRows + 1, ed.buf.numLines());
    const int x0 = textX() - ed.scrollX;
    const int textTop = top + kPadTop;
    const bool caretOn = ((SDL_GetTicks() - lastAction_) / kBlinkMs) % 2 == 0;
    const bool noModal = (modal_ == Modal::None);

    SDL_Rect clip{ left() + kGutterW, top, winW_ - left() - kGutterW, winH_ - kStatusH - top };
    SDL_RenderSetClipRect(ren_, &clip);

    int caretScreenX = 0, caretScreenY = textTop;
    for (int row = ed.scrollRow; row < last; ++row) {
        const int y = textTop + (row - ed.scrollRow) * gLineH;
        const std::string& ln = ed.buf.line(row);

        if (row == ed.cursor.row && !ed.hasSelection)
            fillRect(ren_, { left() + kGutterW, y, winW_, gLineH }, kCurLine);

        search_.drawHighlights(ren_, ed, row, y, x0);

        if (ed.hasSelection) {
            auto a = ed.selMin(), b = ed.selMax();
            if (row >= a.row && row <= b.row) {
                int xf = (row == a.row) ? textW(ln.substr(0, a.col)) : 0;
                int xt = (row == b.row) ? textW(ln.substr(0, b.col)) : textW(ln) + 8;
                fillRect(ren_, { x0 + xf, y, xt - xf, gLineH }, kSel);
            }
        }

        if (d.lexer && !ln.empty()) {
            int x = x0;
            for (const auto& t : d.lexer->getLineColoredTokens(row)) {
                drawText(ren_, t.text, x, y, t.color);
                x += textW(t.text);
            }
        }

        const int lineCx = x0 + textW(ln.substr(0, ed.cursor.col));
        if (row == ed.cursor.row) { caretScreenX = lineCx; caretScreenY = y; }

        if (!ed.imeComposing.empty() && row == ed.cursor.row) {
            int pw = textW(ed.imeComposing);
            fillRect(ren_, { lineCx, y, pw, gLineH }, kImeBg);
            SDL_SetRenderDrawColor(ren_, kIme.r, kIme.g, kIme.b, 220);
            SDL_RenderDrawLine(ren_, lineCx, y + gLineH - 2, lineCx + pw, y + gLineH - 2);
            drawText(ren_, ed.imeComposing, lineCx, y, kIme);
            int icx = lineCx + textW(utf8_substr(ed.imeComposing, ed.imeCursor));
            fillRect(ren_, { icx, y, CURSOR_WIDTH, gLineH }, kIme);
        }
        else if (focus_ == Focus::Text && noModal && caretOn && row == ed.cursor.row) {
            fillRect(ren_, { lineCx, y, CURSOR_WIDTH, gLineH }, kCaret);
        }
    }
    SDL_RenderSetClipRect(ren_, nullptr);

    // IME 候補ウィンドウの位置
    SDL_Rect imeRect{ caretScreenX, caretScreenY, 0, gLineH };
    if (modal_ == Modal::FileDialog) {
        imeRect = dialog_.imeRect(winW_, winH_);
    }
    else if (focus_ == Focus::Search) {
        SDL_Rect in = search_.inputRect(winW_);
        imeRect = { in.x + 4, in.y, 0, gLineH };
    }
    SDL_SetTextInputRect(&imeRect);

    // 行番号
    fillRect(ren_, { left(), top, kGutterW, winH_ - kStatusH - top }, kGutterBg);
    for (int r = ed.scrollRow; r < last; ++r) {
        std::string n = std::to_string(r + 1);
        int y = textTop + (r - ed.scrollRow) * gLineH;
        drawText(ren_, n, left() + kGutterW - 8 - textW(n), y,
            r == ed.cursor.row ? SDL_Color{ 200, 200, 210, 255 } : kLineNo);
    }

    // 関数ヒント(現在のファイル → プロジェクト内の他ファイル の順で定義を探す)
    // 照合の優先順位: 修飾子まで一致 > 名前のみ一致。同順位なら 現在のファイル > プロジェクト > 組み込み。
    if (focus_ == Focus::Text && noModal && !completion_.visible && ed.imeComposing.empty() &&
        ed.cursor.row >= ed.scrollRow && ed.cursor.row < last) {
        FuncLookup lookup = [&](const std::string& name, const std::string& qual) -> const lualex::FunctionDefinition* {
            int rank = 2;
            const lualex::FunctionDefinition* best = nullptr;
            if (d.lexer) {
                if (const auto* p = pickDefinition(d.lexer->definedFunctions(), name, qual, rank)) best = p;
            }
            if (rank > 0) if (const auto* p = project_.find(name, qual, rank)) best = p;
            if (rank > 0) if (const auto* p = builtins::find(name, qual, rank)) best = p;
            return best;
        };
        Hint h = computeHint(d.lexer.get(), lookup, ed.cursor.row, ed.cursor.col);
        if (h.valid) drawHint(ren_, h, curLn, x0, caretScreenY, winW_, winH_);
    }

    // 候補ポップアップ
    if (focus_ == Focus::Text && noModal && completion_.visible &&
        ed.cursor.row >= ed.scrollRow && ed.cursor.row < last) {
        completion_.render(ren_, curLn, x0, caretScreenY, winW_, winH_);
    }

    // ステータスバー
    fillRect(ren_, { 0, winH_ - kStatusH, winW_, kStatusH }, kStatusBg);
    std::string left = "Ln " + std::to_string(ed.cursor.row + 1) +
        "  Col " + std::to_string(utf8::countChars(curLn, ed.cursor.col) + 1) +
        "  Undo:" + std::to_string(ed.history.undoCount()) +
        "  Redo:" + std::to_string(ed.history.redoCount());
    drawText(ren_, left, 8, winH_ - kStatusH + 2, kLineNo);

    std::string right;
    if (SDL_GetTicks() < statusUntil_) right = statusMsg_;
    else if (project_.hasRoot())
        right = "Project: " + path2string_s(project_.root().filename()) +
                " (" + std::to_string(project_.fileCount()) + " scripts)";
    drawText(ren_, right, winW_ - 8 - textW(right), winH_ - kStatusH + 2, kLineNo);

    // エクスプローラー(左パネル)
    if (treeVisible_) {
        tree_.render(ren_, treeRect(), focus_ == Focus::Tree && noModal);
        if (focus_ == Focus::Tree && noModal)   // フォーカスの目印(分割線を強調)
            fillRect(ren_, { treeW_ - 2, gTop, 2, winH_ - kStatusH - gTop }, { 100, 150, 220, 255 });
    }

    // タブバー・検索バー
    std::vector<tabbar::Item> items;
    for (int i = 0; i < (int)docs_.size(); ++i)
        items.push_back({ docs_[i]->title(), docs_[i]->modified, i == cur_ });
    tabbar::render(ren_, items, winW_);

    if (search_.visible) search_.render(ren_, winW_, focus_ == Focus::Search && noModal, caretOn);

    // メニューバー(ドロップダウンが他の全てに重なるよう最後に描く)
    updateMenuState();
    menu_.render(ren_, winW_);
    drawModeTabs();

    // モーダル
    if (modal_ == Modal::FileDialog) {
        dialog_.render(ren_, winW_, winH_, caretOn);
    }
    else if (modal_ == Modal::ConfirmClose && closeIdx_ >= 0 && closeIdx_ < (int)docs_.size()) {
        drawMessageBox(ren_, winW_, winH_, "\"" + docs_[closeIdx_]->title() + "\" has unsaved changes.",
            "[Y] Save   [N] Don't save   [Esc] Cancel");
    }
    else if (modal_ == Modal::ConfirmQuit) {
        drawMessageBox(ren_, winW_, winH_, "There are unsaved changes.",
            "[Y] Quit without saving   [N / Esc] Cancel");
    }

    SDL_RenderPresent(ren_);
}

// ================= エクスプローラー =================
void App::initTree() {
    fs::path root;
    if (project_.hasRoot()) {
        root = project_.root();
    }
    else if (!docs_.empty() && !doc().path.empty()) {
        std::error_code ec;
        root = fs::absolute(str2path(doc().path), ec).parent_path();
    }
    else {
        std::error_code ec;
        root = fs::current_path(ec);
    }
    tree_.setRoot(root);
    if (project_.hasRoot()) tree_.expandTo(project_.scriptDir());
    syncTree();
}

void App::syncTree() {
    if (docs_.empty() || !tree_.hasRoot()) return;
    tree_.setActivePath(doc().path);
    if (!doc().path.empty()) tree_.reveal(doc().path);
}

void App::handleTreeAction(TreeExplorer::Action a) {
    if (a == TreeExplorer::Action::OpenFile) {
        openPath(tree_.openRequest());               // 開いたら編集に戻る
    }
    else if (a == TreeExplorer::Action::NonLua) {
        std::string ex;
        for (const auto& x : openExts()) ex += (ex.empty() ? "" : "/") + x;
        status("Only " + ex + " files can be opened in this mode");
    }
}

// ================= メニュー =================
void App::toggleTree() {
    treeVisible_ = !treeVisible_;
    if (!treeVisible_ && focus_ == Focus::Tree) focus_ = Focus::Text;
    syncLeft();
}

void App::initMenus() {
    using I = MenuBar::Item;
    auto item = [](MenuCmd c, const char* label, const char* shortcut) {
        I i;
        i.label = label;
        i.shortcut = shortcut;
        i.id = (int)c;
        return i;
    };
    auto sep = [] { return I{}; };

    menu_.setMenus({
        { "File", 'f', {
            item(MenuCmd::NewProject, "New Project...", "Ctrl+Shift+N"),
            item(MenuCmd::New, "New", "Ctrl+N"),
            item(MenuCmd::Open, "Open...", "Ctrl+O"),
            item(MenuCmd::OpenFolder, "Open Folder...", "Ctrl+Shift+O"),
            sep(),
            item(MenuCmd::Save, "Save", "Ctrl+S"),
            item(MenuCmd::SaveAs, "Save As...", "Ctrl+Shift+S"),
            item(MenuCmd::CloseTab, "Close Tab", "Ctrl+W"),
            sep(),
            item(MenuCmd::Quit, "Quit", "Ctrl+Q"),
        } },
        { "Edit", 'e', {
            item(MenuCmd::Undo, "Undo", "Ctrl+Z"),
            item(MenuCmd::Redo, "Redo", "Ctrl+Y"),
            sep(),
            item(MenuCmd::Cut, "Cut", "Ctrl+X"),
            item(MenuCmd::Copy, "Copy", "Ctrl+C"),
            item(MenuCmd::Paste, "Paste", "Ctrl+V"),
            item(MenuCmd::SelectAll, "Select All", "Ctrl+A"),
            sep(),
            item(MenuCmd::Find, "Find...", "Ctrl+F"),
            item(MenuCmd::FindNext, "Find Next", "F3"),
            item(MenuCmd::FindPrev, "Find Previous", "Shift+F3"),
        } },
        { "View", 'v', {
            item(MenuCmd::ModeScript, "Script Editor", "Ctrl+1"),
            item(MenuCmd::ModePaint, "Paint", "Ctrl+2"),
            item(MenuCmd::ModeMap, "Map Editor", "Ctrl+3"),
            item(MenuCmd::ModeMusic, "Music Editor", "Ctrl+4"),
            sep(),
            item(MenuCmd::ToggleExplorer, "Explorer", "Ctrl+B"),
            sep(),
            item(MenuCmd::NextTab, "Next Tab", "Ctrl+Tab"),
            item(MenuCmd::PrevTab, "Previous Tab", "Ctrl+Shift+Tab"),
        } },
        { "Tools", 't', {
            item(MenuCmd::Play, "Run Game", "F5"),
            item(MenuCmd::Stop, "Stop Game", "Shift+F5"),
            sep(),
            item(MenuCmd::Completion, "Trigger Completion", "Ctrl+Space"),
            item(MenuCmd::Rescan, "Rescan Project Scripts", ""),
        } },
    });
}

// 開く直前だけでなく毎フレーム更新する(開いたままでも状態が正しい)
void App::updateMenuState() {
    Editor& te = focusEd();
    auto set = [&](MenuCmd c, bool enabled) {
        if (MenuBar::Item* it = menu_.find((int)c)) it->enabled = enabled;
    };
    set(MenuCmd::Undo, te.history.canUndo());
    set(MenuCmd::Redo, te.history.canRedo());
    set(MenuCmd::Cut, te.hasSelection);
    set(MenuCmd::Copy, te.hasSelection);
    set(MenuCmd::Paste, SDL_HasClipboardText() == SDL_TRUE);
    const bool hasMatches = search_.visible && !search_.matches.empty();
    set(MenuCmd::FindNext, hasMatches);
    set(MenuCmd::FindPrev, hasMatches);
    set(MenuCmd::Rescan, project_.hasRoot());
    if (MenuBar::Item* it = menu_.find((int)MenuCmd::ToggleExplorer)) it->checked = treeVisible_;

    // モードに応じた有効/無効(Script 専用の項目は他のモードで暗くする)
    const bool script = (mode_ == EditMode::Script);
    set(MenuCmd::CloseTab, script);
    set(MenuCmd::Find, script);
    set(MenuCmd::Completion, script);
    set(MenuCmd::NextTab, script);
    set(MenuCmd::PrevTab, script);
    if (!script) {
        set(MenuCmd::FindNext, false);
        set(MenuCmd::FindPrev, false);
        const bool paint = (mode_ == EditMode::Paint);       // 編集コマンドが効くのはペイントだけ
        for (MenuCmd c : { MenuCmd::Undo, MenuCmd::Redo, MenuCmd::Cut, MenuCmd::Copy, MenuCmd::Paste, MenuCmd::SelectAll })
            set(c, paint);
    }
    auto check = [&](MenuCmd c, bool on) { if (MenuBar::Item* it = menu_.find((int)c)) it->checked = on; };
    check(MenuCmd::ModeScript, mode_ == EditMode::Script);
    check(MenuCmd::ModePaint, mode_ == EditMode::Paint);
    check(MenuCmd::ModeMap, mode_ == EditMode::Map);
    check(MenuCmd::ModeMusic, mode_ == EditMode::Music);
    set(MenuCmd::Play, !game_.running() && project_.hasRoot());
    set(MenuCmd::Stop, game_.running());
}

// Edit メニューは、対応する Ctrl+キー を送ったものとして処理する
// (本文と検索ボックスのどちらにも、既存の処理がそのまま効く)
void App::editViaKey(SDL_Keycode key) {
    if (focus_ == Focus::Tree) focus_ = Focus::Text;
    SDL_KeyboardEvent k{};
    k.type = SDL_KEYDOWN;
    k.keysym.sym = key;
    k.keysym.mod = KMOD_LCTRL;
    onKey(k);
}

void App::rescanProject() {
    if (!project_.hasRoot()) { status("No project folder"); return; }
    project_.rescan();
    for (auto& d : docs_) registerDocDefs(*d);   // 開いているファイルの(未保存の)定義を戻す
    tree_.refresh();
    status("Rescanned " + std::to_string(project_.fileCount()) + " scripts");
}

void App::runMenuItem(const MenuBar::Item& it) {
    completion_.hide();
    switch ((MenuCmd)it.id) {
    case MenuCmd::NewProject: beginNewProject(); break;
    case MenuCmd::New:        newForMode(); break;
    case MenuCmd::Open:       beginOpen(); break;
    case MenuCmd::OpenFolder: beginFolder(); break;
    case MenuCmd::Save:       saveForMode(); break;
    case MenuCmd::SaveAs:     saveAsForMode(); break;
    case MenuCmd::CloseTab:   requestClose(cur_); break;
    case MenuCmd::Quit:       requestQuit(); break;

    case MenuCmd::Undo:       editViaKey(SDLK_z); break;
    case MenuCmd::Redo:       editViaKey(SDLK_y); break;
    case MenuCmd::Cut:        editViaKey(SDLK_x); break;
    case MenuCmd::Copy:       editViaKey(SDLK_c); break;
    case MenuCmd::Paste:      editViaKey(SDLK_v); break;
    case MenuCmd::SelectAll:  editViaKey(SDLK_a); break;
    case MenuCmd::Find:       openSearch(); break;
    case MenuCmd::FindNext:   search_.jump(textEd(), 1, viewRows()); break;
    case MenuCmd::FindPrev:   search_.jump(textEd(), -1, viewRows()); break;

    case MenuCmd::ToggleExplorer: toggleTree(); break;
    case MenuCmd::NextTab:    switchTo(cur_ + 1); break;
    case MenuCmd::PrevTab:    switchTo(cur_ - 1); break;

    case MenuCmd::Completion:
        focus_ = Focus::Text;
        complDirty_ = true;
        complForce_ = true;
        break;
    case MenuCmd::ModeScript: setMode(EditMode::Script); break;
    case MenuCmd::ModePaint:  setMode(EditMode::Paint); break;
    case MenuCmd::ModeMap:    setMode(EditMode::Map); break;
    case MenuCmd::ModeMusic:  setMode(EditMode::Music); break;
    case MenuCmd::Play:       playGame(); break;
    case MenuCmd::Stop:       stopGame(); break;
    case MenuCmd::Rescan:     rescanProject(); break;
    default: break;
    }
}

// ================= モード(ペイント / マップエディタ) =================
namespace {
const char* const kModeNames[4] = { "Script", "Paint", "Map", "Music" };
}

std::vector<std::string> App::openExts() const {
    switch (mode_) {
    case EditMode::Paint: return { ".png", ".jpg", ".jpeg", ".bmp" };
    case EditMode::Map:   return { ".dat", ".png" };
    case EditMode::Music: return { ".song", ".wav" };           // マップ(.dat)とタイルセット(.png)
    default:              return { ".lua" };
    }
}

SDL_Rect App::toolArea() const {
    return { left(), gTop, std::max(1, winW_ - left()), std::max(1, winH_ - kStatusH - gTop) };
}

// PaintWidget は左 200px を「ツリーの置き場所」として空けたレイアウトなので、
// ツリーの右端にツールバーが来るよう、その分だけ左へずらした領域を渡す。
SDL_Rect App::paintBounds() const {
    const int x = left() - PaintPane::kReservedLeft;
    return { x, gTop, std::max(1, winW_ - x), std::max(1, winH_ - kStatusH - gTop) };
}

void App::updateToolBounds() {
    if (mode_ == EditMode::Paint) {
        paint_.ensure(ren_, paintBounds(), smallFont_);
        paint_.setBounds(paintBounds());
    }
    else if (mode_ == EditMode::Map) {
                map_.setBounds(toolArea());
    }
    else if (mode_ == EditMode::Music) {
        sound_.setBounds(toolArea());
    }
}

void App::setMode(EditMode m) {
    if (m == mode_) return;
    if (m == EditMode::Music && !sound_.ensure(ren_, gFont)) {
        status(std::string("Cannot open audio: ") + SDL_GetError());
        return;
    }
    sound_.stop();
    menu_.close();
    completion_.hide();
    complDirty_ = false;
    if (search_.visible) closeSearch();          // 検索は Script だけ
    mode_ = m;
    focus_ = Focus::Text;
    dragging_ = false;
    tree_.setOpenExts(openExts());               // ダブルクリックで開ける種類を切り替える
    if (m == EditMode::Paint) paint_.ensure(ren_, paintBounds(), smallFont_);
    if (m == EditMode::Map) map_.setBounds(toolArea());
    if (m == EditMode::Script) syncTree();
    if (m == EditMode::Music) { sound_.setBounds(toolArea()); musicDir(); tree_.refresh(); }
    if (!SDL_IsTextInputActive()) SDL_StartTextInput();
    lastTitle_.clear();
}

SDL_Rect App::modeRect(int i) const {
        int w[4], total = 0;
    for (int k = 0; k < 4; ++k) { w[k] = textW(kModeNames[k]) + 24; total += w[k]; }
    int x = winW_ - total - 8;
    for (int k = 0; k < i; ++k) x += w[k];
    return { x, 0, w[i], gTop };
}

int App::modeAt(int x, int y) const {
    for (int i = 0; i < 4; ++i)
        if (inRect(modeRect(i), x, y)) return i;
    return -1;
}

void App::drawModeTabs() {
    drawPlayButton();
    for (int i = 0; i < 4; ++i) {
        const SDL_Rect r = modeRect(i);
        const bool sel = ((int)mode_ == i);
        if (sel) {
            fillRect(ren_, r, { 60, 70, 100, 255 });
            fillRect(ren_, { r.x, r.y + r.h - 2, r.w, 2 }, { 100, 150, 220, 255 });
        }
        drawText(ren_, kModeNames[i], r.x + 12, (gTop - gLineH) / 2, sel ? kWhite : SDL_Color{ 150, 150, 170, 255 });
    }
}

void App::forwardToTool(const SDL_Event& e) {
    if (mode_ == EditMode::Paint) paint_.handleEvent(e);
    else if (mode_ == EditMode::Map) map_.handleEvent(e);
    else if (mode_ == EditMode::Music) { sound_.handleEvent(e); handleSoundRequest(); }
}

fs::path App::musicDir() {
    if (!project_.hasRoot()) return defaultDir();
    std::error_code ec;
    const fs::path d = project_.root() / "music";
    fs::create_directories(d, ec);              // music が無い既存プロジェクトにも作る
    return fs::is_directory(d, ec) ? d : project_.root();
}

// ウィジェット内のボタン(開く / WAV 書き出し)。ダイアログは music フォルダから始める。
void App::handleSoundRequest() {
    const auto r = sound_.takeRequest();
    if (r == SoundWidget::Request::None) return;
    if (r == SoundWidget::Request::Load) {
        purpose_ = Purpose::Open;
        dialog_.open(FileDialog::Mode::Open, musicDir(), "", "Open WAV", "", { ".wav" });
    }
    else {
        const bool song = (r == SoundWidget::Request::ExportSong);
        purpose_ = song ? Purpose::ExportSong : Purpose::ExportWave;
        dialog_.open(FileDialog::Mode::SaveAs, musicDir(), "", "Export WAV", "", { ".wav" });
    }
    modal_ = Modal::FileDialog;
}

bool App::currentToolModified() {
    if (mode_ == EditMode::Paint) return paint_.active() && paint_.modified();
    if (mode_ == EditMode::Map) return map_.modified();
    if (mode_ == EditMode::Music) return sound_.modified();
    return false;
}

bool App::toolsModified() {
    return (paint_.active() && paint_.modified()) || map_.modified() || sound_.modified();
}

std::string App::toolFileName() const {
    std::string p;
    if (mode_ == EditMode::Paint) p = paint_.path();
    else if (mode_ == EditMode::Map) p = map_.mapName();
    else if (mode_ == EditMode::Music) p = sound_.path();
    return p.empty() ? std::string() : path2string_s(str2path(p).filename());
}

void App::renderToolMode() {
    updateToolBounds();
    updateTitle();
    const bool noModal = (modal_ == Modal::None);
    const bool caretOn = ((SDL_GetTicks() - lastAction_) / kBlinkMs) % 2 == 0;

    fillRect(ren_, { 0, 0, winW_, winH_ }, kBg);
    if (mode_ == EditMode::Paint) paint_.render();
    else if (mode_ == EditMode::Map) map_.render(ren_);
    else sound_.render();

    // ステータスバー
    fillRect(ren_, { 0, winH_ - kStatusH, winW_, kStatusH }, kStatusBg);
    const std::string f = toolFileName();
    const std::string left = std::string(mode_ == EditMode::Paint ? "Paint" : mode_ == EditMode::Map ? "Map Editor" : "Music") + "  " +
        (f.empty() ? "untitled" : f) + (currentToolModified() ? "  [modified]" : "");
    drawText(ren_, left, 8, winH_ - kStatusH + 2, kLineNo);
    std::string right;
    if (SDL_GetTicks() < statusUntil_) right = statusMsg_;
    else if (project_.hasRoot())
        right = "Project: " + path2string_s(project_.root().filename()) +
                " (" + std::to_string(project_.fileCount()) + " scripts)";
    drawText(ren_, right, winW_ - 8 - textW(right), winH_ - kStatusH + 2, kLineNo);

    // エクスプローラー(ペイントの左 200px 分の上に重なる)
    if (treeVisible_) {
        tree_.render(ren_, treeRect(), focus_ == Focus::Tree && noModal);
        if (focus_ == Focus::Tree && noModal)
            fillRect(ren_, { treeW_ - 2, gTop, 2, winH_ - kStatusH - gTop }, { 100, 150, 220, 255 });
    }

    updateMenuState();
    menu_.render(ren_, winW_);
    drawModeTabs();

    if (modal_ == Modal::FileDialog) {
        dialog_.render(ren_, winW_, winH_, caretOn);
        SDL_Rect r = dialog_.imeRect(winW_, winH_);
        SDL_SetTextInputRect(&r);
    }
    else if (modal_ == Modal::ConfirmQuit) {
        drawMessageBox(ren_, winW_, winH_, "There are unsaved changes.",
            "[Y] Quit without saving   [N / Esc] Cancel");
    }
    SDL_RenderPresent(ren_);
}

// ================= モードごとのファイル操作(元の main の File メニューと同じ使い分け) =================
void App::openPath(const std::string& path) {
    const std::string name = path2string_s(str2path(path).filename());
    const std::string ext = lowerAscii(path2string_s(str2path(path).extension()));
    focus_ = Focus::Text;

    switch (mode_) {
    case EditMode::Script:
        openFile(path);
        break;
    case EditMode::Paint:
        if (paint_.load(path)) status("Opened " + name);
        else status("Cannot open image: " + name);
        break;
    case EditMode::Map:
        if (ext == ".png") {
            std::string err;
            if (map_.loadTileset(ren_, path, &err)) status("Tileset: " + name);
            else status("Cannot load tileset: " + err);
        }
        else if (ext == ".dat") {
            if (!map_.hasTileset()) status("Load a tileset (.png) first");
            else if (map_.loadMap(path)) status("Opened " + name);
            else status("Cannot open map: " + name);
        }
        else {
                        status("Unsupported file: " + name);
        }
        break;
    case EditMode::Music:
        if (ext != ".wav" && ext != ".song") status("Unsupported file: " + name);
        else if (sound_.load(path, ext == ".wav")) status("Opened " + name);
        else status("Cannot open: " + name);
        break;
    }
}

void App::newForMode() {
    switch (mode_) {
    case EditMode::Script: newDoc(); break;
    case EditMode::Paint:  paint_.newCanvas(); break;          // 「New Canvas」ダイアログ
    case EditMode::Map:
        if (map_.hasTileset()) { map_.clear(); status("New map"); }
        else status("Load a tileset (.png) first");
        break;
    case EditMode::Music:  sound_.newSong(); status("New song"); break;
    }
}

void App::saveForMode() {
    switch (mode_) {
    case EditMode::Script:
        saveDoc(cur_);
        break;
    case EditMode::Paint: {
        if (!paint_.active()) break;
        const std::string p = paint_.path();
        std::error_code ec;
        if (!p.empty() && fs::exists(str2path(p), ec)) {         // 既存のファイルなら、そのまま上書き
            const std::string name = path2string_s(str2path(p).filename());
            if (paint_.save(p)) { status("Saved " + name); }
            else status("Save failed: " + name);
        }
        else {
            beginSaveAsTool();
        }
        break;
    }
    case EditMode::Map:
        if (!map_.hasTileset()) { status("Load a tileset (.png) first"); break; }
        if (map_.mapName().empty()) { beginSaveAsTool(); break; }
        if (map_.save()) status("Saved " + path2string_s(str2path(map_.mapName()).filename()));
                else status("Save failed");
        break;
    case EditMode::Music: {
        const std::string p = sound_.path();
        bool inMusic = !p.empty();
        if (inMusic && project_.hasRoot()) {     // music の外から開いたファイルは上書きしない
            std::error_code ec;
            const fs::path rel = fs::weakly_canonical(str2path(p), ec)
                .lexically_relative(fs::weakly_canonical(musicDir(), ec));
            inMusic = !rel.empty() && *rel.begin() != "..";
        }
        if (!inMusic) { beginSaveAsTool(); break; }
        if (sound_.save(p, !sound_.pianoView())) { tree_.refresh(); status("Saved " + path2string_s(str2path(p).filename())); }
        else status("Save failed");
        break;
    }
    }
}

void App::saveAsForMode() {
    if (mode_ == EditMode::Script) { beginSaveAs(cur_); return; }
    if (mode_ == EditMode::Paint && !paint_.active()) return;
    if (mode_ == EditMode::Map && !map_.hasTileset()) { status("Load a tileset (.png) first"); return; }
    beginSaveAsTool();
}

void App::beginSaveAsTool() {
    purpose_ = Purpose::SaveAs;
        dialogDoc_ = -1;
    if (mode_ == EditMode::Music) {
        const std::string ext = sound_.pianoView() ? ".song" : ".wav";
        const std::string p = sound_.path();
        const std::string file = p.empty() ? "" : path2string_s(str2path(p).filename());
        dialog_.open(FileDialog::Mode::SaveAs, musicDir(), file, "", "", { ext });
        modal_ = Modal::FileDialog;
        return;
    }
    const bool paint = (mode_ == EditMode::Paint);
    const std::string cur = paint ? paint_.path() : map_.mapName();

    fs::path start;
    if (!cur.empty()) {
        start = str2path(cur).parent_path();
    }
    else if (project_.hasRoot()) {                               // 画像は img、マップは maps へ
        std::error_code ec;
        start = project_.root() / (paint ? "img" : "maps");
        if (!fs::is_directory(start, ec)) start = project_.root();
    }
    else {
        start = defaultDir();
    }
    const std::string name = cur.empty() ? "" : path2string_s(str2path(cur).filename());
    dialog_.open(FileDialog::Mode::SaveAs, start, name, "", "", { paint ? ".png" : ".dat" });
    modal_ = Modal::FileDialog;
}

void App::saveToolAs(const std::string& path) {
    const std::string name = path2string_s(str2path(path).filename());
    const bool ok = (mode_ == EditMode::Paint) ? paint_.save(path)
        : (mode_ == EditMode::Map) ? map_.saveAs(path)
        : sound_.save(path, equals_ext(str2path(path), ".wav"));
    if (ok) { tree_.refresh(); status("Saved " + name); }
    else status("Save failed: " + name);
}

// ================= ゲームの実行(元の GameEngine_Play ボタン) =================
SDL_Rect App::playRect() const {
    const int w = std::max(textW("Play"), textW("Stop")) + 34;
    return { modeRect(0).x - 12 - w, 3, w, gTop - 6 };
}

void App::drawPlayButton() {
    const SDL_Rect r = playRect();
    const bool on = game_.running();
    fillRect(ren_, r, on ? SDL_Color{ 150, 60, 60, 255 } : SDL_Color{ 45, 105, 60, 255 });
    drawRectOutline(ren_, r, on ? SDL_Color{ 200, 100, 100, 255 } : SDL_Color{ 90, 160, 105, 255 });

    const int cy = r.y + r.h / 2;                  // フォントに依存しないよう、アイコンは線と四角で描く
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren_, 235, 235, 235, 255);
    if (on) {
        const SDL_Rect sq{ r.x + 9, cy - 5, 10, 10 };
        SDL_RenderFillRect(ren_, &sq);
    }
    else {
        for (int i = 0; i < 6; ++i) SDL_RenderDrawLine(ren_, r.x + 9 + i, cy - 6 + i, r.x + 9 + i, cy + 6 - i);
    }
    drawText(ren_, on ? "Stop" : "Play", r.x + 26, (gTop - gLineH) / 2, kWhite);
}

// script/entry.lua を、別ウィンドウで実行する(元と同じ)。
void App::playGame() {
    if (game_.running()) { status("Game is already running"); return; }
    if (!project_.hasRoot()) { status("No project. Use File > New Project... first"); return; }

    const fs::path entry = project_.root() / "script" / "entry.lua";
    std::error_code ec;
    if (!fs::is_regular_file(entry, ec)) { status("entry.lua not found: " + path2string_s(entry)); return; }

    // ゲームはディスク上のファイルを読む。保存していない変更は含まれない(元と同じ)ので、数だけ知らせる。
    int unsaved = 0;
    for (auto& d : docs_) {
        if (d->dirty) d->relex();
        if (d->modified) ++unsaved;
    }

    project_.loadBinds();                           // Project.MDGW の [Key_Binds] を読み直す
    if (!game_.start(path2string_s(entry), project_.binds(), gFont, bigFont_)) {
        status("Cannot start the game window");
        return;
    }
    gameRunning_ = true;

    std::string msg = "Game running - close its window (or press F5) to return";
    if (unsaved > 0) msg += "   [" + std::to_string(unsaved) + " unsaved file(s) not included]";
    status(msg);
    statusUntil_ = 0xFFFFFFFFu;                     // 動いている間は出し続ける
}

void App::stopGame() {
    game_.stop();
}

void App::pollGame() {
    game_.frame();
    const bool now = game_.running();
    if (gameRunning_ && !now) {                     // ウィンドウを閉じた / 止めた
        statusUntil_ = 0;
        status("Game closed");
    }
    gameRunning_ = now;
}
