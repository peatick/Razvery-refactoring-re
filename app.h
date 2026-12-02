// app.h : エディタ本体(ドキュメント / 検索バー / App)
// (旧 document.h, search.h, app.h を統合)
#pragma once
#include "LuaLexer.h"
#include <memory>
#include <vector>
#include "ui.h"
#include "lang.h"

// ============================================================
// document
// ============================================================

// document.h : 1タブ分のドキュメント(本文・パス・字句解析結果)

class Document {
public:
    Editor ed;
    std::string path;        // 空なら未保存の新規ドキュメント
    std::string key;         // ProjectScripts のキー(パス or "untitled:N")
    std::string savedText;   // 最後に保存/読み込みした内容
    std::unique_ptr<lualex::LuaLexer> lexer;
    bool dirty = true;       // 再トークン化が必要
    bool modified = false;   // savedText と違うか(relex で更新)
    int untitledNo = 0;

    std::string title() const;
    void load(const std::string& p);   // 存在しないパスなら空のドキュメントになる
    bool save();                       // path へ書き出す
    void relex();
};

// ============================================================
// search
// ============================================================

// search.h : 検索バー(入力欄・一致計算・移動・描画)

struct Match { int row, col, len; };

class SearchBar {
public:
    Editor input;                 // 検索語の1行エディタ
    bool visible = false;
    std::vector<Match> matches;
    int curMatch = -1;

    void init() { input.init(); }

    // バーを開く(本文で1行選択中ならそれを初期値に)。フォーカスは呼び出し側で移す。
    void show(Editor& text);
    void hide();

    void recompute(const Editor& text);
    // 検索語が変わったとき: 再計算して最初の一致へ
    void onQueryChanged(Editor& text, int viewRows);
    // dir=+1 次 / -1 前
    void jump(Editor& text, int dir, int viewRows);

    // 本文の row 行目(画面y, 描画開始x0)にある一致をハイライト
    void drawHighlights(SDL_Renderer* ren, const Editor& text, int row, int y, int x0) const;

    SDL_Rect rect(int winW) const;
    SDL_Rect inputRect(int winW) const;
    void render(SDL_Renderer* ren, int winW, bool focused, bool caretOn);

private:
    TextBuffer::Pos matchPos(int i) const { return { matches[i].row, matches[i].col }; }
    bool selIsMatch(const Editor& text, int i) const;
    void selectMatch(Editor& text, int i, int viewRows);
    void jumpNearest(Editor& text, int viewRows);
};

// ============================================================
// app
// ============================================================

// app.h : エディタ本体(タブ・イベント処理・本文の描画・ファイル操作)

enum class Focus { Text, Search, Tree };

// メニュー項目の ID
enum class MenuCmd {
    None = 0,
    New, Open, OpenFolder, Save, SaveAs, CloseTab, Quit,
    Undo, Redo, Cut, Copy, Paste, SelectAll, Find, FindNext, FindPrev,
    ToggleExplorer, NextTab, PrevTab,
    Completion, Rescan
};

class App {
public:
    // files: 起動時に開くファイル(空なら新規ドキュメント1つ) / fontPath は nullptr 可
    bool init(const std::vector<std::string>& files, const char* fontPath);
    void run();
    void shutdown();

private:
    enum class Modal { None, FileDialog, ConfirmClose, ConfirmQuit };
    enum class Purpose { Open, SaveAs, Folder };

    // --- 状態 ---
    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    int winW_ = 1000, winH_ = 650;
    bool running_ = false;

    std::vector<std::unique_ptr<Document>> docs_;
    int cur_ = 0;
    int untitledCounter_ = 0;

    SearchBar search_;
    Focus focus_ = Focus::Text;
    ProjectScripts project_;

    // 左側のエクスプローラー
    TreeExplorer tree_;
    MenuBar menu_;
    bool treeVisible_ = true;
    int treeW_ = 220;
    bool draggingSplit_ = false;
    SDL_Cursor* cursorSplit_ = nullptr;
    Completion completion_;
    bool complDirty_ = false;     // 本文が変わった: 次のフレームで候補を更新する
    bool complForce_ = false;     // Ctrl+Space: 単語が空でも候補を出す

    FileDialog dialog_;
    Modal modal_ = Modal::None;
    Purpose purpose_ = Purpose::Open;
    int dialogDoc_ = -1;          // 「名前を付けて保存」の対象タブ
    int closeIdx_ = -1;           // 閉じる確認中のタブ
    bool closeAfterSave_ = false;
    bool swallowText_ = false;    // 確認ダイアログを閉じたキーの TEXTINPUT を捨てる

    bool dragging_ = false;
    Uint32 lastAction_ = 0;
    std::string lastTitle_;
    std::string statusMsg_;
    Uint32 statusUntil_ = 0;

    // --- ヘルパ ---
    Document& doc() { return *docs_[cur_]; }
    Editor& textEd() { return doc().ed; }
    Editor& focusEd() { return focus_ == Focus::Search ? search_.input : textEd(); }
    int left() const { return treeVisible_ ? treeW_ : 0; }          // エディタ領域の左端
    SDL_Rect treeRect() const { return { 0, ui::gTop, treeW_, winH_ - ui::kStatusH - ui::gTop }; }
    int textX() const { return left() + ui::kGutterW + ui::kTextPad; }
    int top() const { return ui::gTop + ui::tabH(); }                  // 本文領域の上端(メニュー + タブ)
    int viewRows() const { return std::max(1, (winH_ - ui::kStatusH - top() - ui::kPadTop) / ui::gLineH); }
    void touch() { lastAction_ = SDL_GetTicks(); }
    void status(const std::string& msg);
    fs::path defaultDir();

    // --- タブ・ファイル ---
    void newDoc();
    void openFile(const std::string& path);
    void switchTo(int index);
    void onDocChanged();
    void closeTab(int index);
    void requestClose(int index);
    void saveAndClose(int index);
    bool saveDoc(int index);
    void requestQuit();
    void registerDocDefs(Document& d);
    void setProjectRoot(const std::string& dir);

    // --- エクスプローラー ---
    void initTree();
    void syncTree();                       // 現在のタブのファイルをツリーに反映
    void syncLeft() { ui::gLeft = left(); }
    void handleTreeAction(TreeExplorer::Action a);
    void toggleTree();

    // --- メニュー ---
    void initMenus();
    void updateMenuState();
    void runMenuItem(const MenuBar::Item& it);
    void editViaKey(SDL_Keycode key);      // Edit メニュー: 対応する Ctrl+キー として処理する
    void rescanProject();

    // --- ダイアログ ---
    void beginOpen();
    void beginSaveAs(int index);
    void beginFolder();
    void afterDialog();
    void handleConfirmKey(SDL_Keycode key);

    // --- 検索 ---
    void openSearch();
    void closeSearch();

    // --- 入力 ---
    TextBuffer::Pos hit(int px, int py);
    void onKey(const SDL_KeyboardEvent& k);
    void handleEvent(const SDL_Event& e);

    // --- 描画 ---
    void relexIfNeeded();
    void updateTitle();
    void render();
};
