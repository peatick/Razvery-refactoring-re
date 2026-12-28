// ui.h : 描画と入力の部品(共通ユーティリティ / 1行入力欄 / タブバー / ファイルダイアログ)
// (旧 ui_util.h, line_edit.h, tab_bar.h, file_dialog.h を統合)
#pragma once
#include "sdlutil.h"
#include <string>
#include <vector>

// ============================================================
// ui_util
// ============================================================

// ui_util.h : 定数・色・フォント・テキスト描画などの共通ユーティリティ

namespace ui {

inline constexpr int kGutterW = 50;
inline constexpr int kPadTop = 4;
inline constexpr int kTextPad = 8;
inline constexpr int kStatusH = 24;
inline constexpr int kBlinkMs = 530;
inline constexpr int kTabSpaces = 4;

inline const SDL_Color kBg{ 30, 30, 35, 255 };
inline const SDL_Color kGutterBg{ 40, 40, 48, 255 };
inline const SDL_Color kStatusBg{ 20, 20, 25, 255 };
inline const SDL_Color kLineNo{ 110, 110, 130, 255 };
inline const SDL_Color kCaret{ 230, 200, 100, 255 };
inline const SDL_Color kSel{ 60, 100, 170, 180 };
inline const SDL_Color kIme{ 100, 200, 255, 255 };
inline const SDL_Color kImeBg{ 50, 60, 80, 220 };
inline const SDL_Color kCurLine{ 40, 40, 48, 255 };
inline const SDL_Color kWhite{ 230, 230, 230, 255 };
inline const SDL_Color kMatch{ 200, 160, 40, 110 };
inline const SDL_Color kMatchCur{ 255, 140, 0, 170 };
inline const SDL_Color kHintBg{ 225, 225, 230, 255 };
inline const SDL_Color kHintName{ 87, 128, 6, 255 };
inline const SDL_Color kHintText{ 20, 20, 20, 255 };
inline const SDL_Color kHintActive{ 0, 90, 200, 255 };

// フォントと行の高さ(起動時に App::init が設定する)
extern TTF_Font* gFont;
extern int gLineH;
// 左側の余白(ツリーエクスプローラーの幅。非表示なら 0)。エディタ領域はこの右から始まる。
extern int gLeft;
// 上側の余白(メニューバーの高さ)。タブバー・ツリー・本文はこの下から始まる。
extern int gTop;
// タブバーの高さ
inline int tabH() { return gLineH + 6; }

TTF_Font* openFont(const char* userPath);                       // 本文用(FONT_SIZE)
TTF_Font* openFontSized(const char* userPath, int size);        // 大きさを指定(ペイントの小さい文字用など)

// タブは1スペース幅として扱う(描画・幅計算で同じ変換をかけて桁位置のズレを防ぐ)
std::string detab(const std::string& s);
int textW(const std::string& s);
void drawText(SDL_Renderer* r, const std::string& s, int x, int y, SDL_Color c);
void fillRect(SDL_Renderer* r, SDL_Rect rc, SDL_Color c);
void drawRectOutline(SDL_Renderer* r, SDL_Rect rc, SDL_Color c);

// x(行頭からのpx)に最も近いバイト位置
int hitCol(const std::string& ln, int x);

std::string lowerAscii(std::string s);
bool inRect(const SDL_Rect& r, int x, int y);

std::string readFile(const std::string& path);
bool writeFile(const std::string& path, const std::string& data);

}  // namespace ui

// ============================================================
// line_edit
// ============================================================

// line_edit.h : 1行入力欄の共通処理(検索バー・ファイルダイアログで共用)

enum class LineKeyResult {
    Ignored,    // この関数では扱わないキー(Enter, Tab, ↑↓ など)
    Handled,    // 処理した(テキストは変化なし)
    Modified    // 処理した(テキストが変化した)
};

LineKeyResult lineEditKey(Editor& e, const SDL_KeyboardEvent& k);
void lineEditText(Editor& e, const char* text);                       // SDL_TEXTINPUT
void lineEditComposition(Editor& e, const SDL_TextEditingEvent& ev);  // SDL_TEXTEDITING (IME)

// 入力欄を in の矩形に描く(背景・枠・選択・IME変換中・キャレット)
void drawLineEdit(SDL_Renderer* ren, Editor& e, SDL_Rect in, bool focused, bool caretOn);

// ============================================================
// tab_bar
// ============================================================

// tab_bar.h : タブバーの配置・当たり判定・描画

namespace tabbar {

struct Item {
    std::string title;
    bool modified = false;
    bool selected = false;
};

enum class Kind { None, Tab, Close };
struct Hit {
    Kind kind = Kind::None;
    int index = -1;
};

SDL_Rect tabRect(int index, int count, int winW);
Hit hitTest(int x, int y, int count, int winW);
void render(SDL_Renderer* ren, const std::vector<Item>& items, int winW);

}  // namespace tabbar

// ============================================================
// file_dialog
// ============================================================

// file_dialog.h : ウィンドウ内のモーダルなファイルダイアログ(開く / 名前を付けて保存 / フォルダ選択)

class FileDialog {
public:
    enum class Mode { Open, SaveAs, Folder };

    // title / note: 省略すると既定のタイトルになる。note は入力欄の下に薄く出す説明文。
    // exts: 表示する拡張子(保存では先頭が補われる)。例: { ".png", ".jpg" }
    void open(Mode mode, const fs::path& startDir, const std::string& defaultName = "",
              const std::string& title = "", const std::string& note = "",
              const std::vector<std::string>& exts = { ".lua" });

    bool finished() const { return finished_; }
    bool accepted() const { return accepted_; }
    const std::string& result() const { return result_; }

    void handleEvent(const SDL_Event& e, int winW, int winH);
    void render(SDL_Renderer* ren, int winW, int winH, bool caretOn);
    SDL_Rect imeRect(int winW, int winH) const;   // IME候補ウィンドウの位置

private:
    struct Entry { std::string name; bool isDir; };
    struct Layout { SDL_Rect box, pathLine, list, input, mkdir, ok, cancel, msg, hint; int rows; };

    Layout layout(int winW, int winH) const;
    void refresh();
    void enter(const fs::path& p);
    void goUp();
    void activate(int idx);
    void moveSel(int delta, int rows);
    void ensureVisible(int rows);
    void setName(const std::string& text);
    void confirm();
    void finish(const fs::path& p);
    void makeDir();                 // 「+Dir」: 入力欄の名前でフォルダを作って移動
    bool matchesExt(const fs::path& p) const;
    std::string extText() const;    // ".png/.jpg" のような表示用
    void cancel();
    fs::path resolve(const std::string& text) const;

    Mode mode_ = Mode::Open;
    fs::path dir_;
    std::vector<Entry> entries_;
    int sel_ = -1;
    int scroll_ = 0;
    Editor name_;
    bool showAll_ = false;          // false: .lua のみ表示
    bool finished_ = false;
    bool accepted_ = false;
    std::string result_;
    std::string message_;
    std::string pendingOverwrite_;
    std::string title_;
    std::string note_;
    std::vector<std::string> exts_{ ".lua" };
};

// ============================================================
// tree_explorer
// ============================================================

// 左側のファイルツリー。フォルダの展開・選択・スクロール・自動更新。
//   クリック: フォルダは開閉 / ファイルは選択(ダブルクリックで開く)
//   キー    : ↑↓ 移動 / → 開く / ← 閉じる・親へ / Enter 開閉・ファイルを開く
//   横スクロール: 内容が幅を超えたときだけ下端にバーが出る(ドラッグ / Shift+ホイール)
class TreeExplorer {
public:
    enum class Action { None, OpenFile, NonLua };

    void setRoot(const fs::path& root);
    const fs::path& root() const { return root_; }
    bool hasRoot() const { return !root_.empty(); }

    void expandTo(const fs::path& dir);            // dir までのフォルダを開く
    void reveal(const std::string& filePath);      // ファイルを選択して見える位置までスクロール
    void setActivePath(const std::string& path);   // 開いているタブのファイル(強調表示用)

    void tick();                                   // 一定間隔でディスクを再読み込み
    void refresh();

    // area: ツリーを描く領域(左端から全高)
    void render(SDL_Renderer* ren, SDL_Rect area, bool focused);
    Action click(SDL_Rect area, int x, int y, int clicks);
    Action key(SDL_Keycode key, SDL_Rect area);
    // dx: 横(正で右へ) / dy: 縦(ホイールの向き)
    void wheel(SDL_Rect area, int dx, int dy);

    // 横スクロールバーのドラッグ(マウスを押している間)
    bool draggingScroll() const { return dragH_; }
    void dragScroll(SDL_Rect area, int x);
    void endDrag() { dragH_ = false; }

    const std::string& openRequest() const { return openRequest_; }   // OpenFile のときのパス
    // ダブルクリックで開けるファイルの種類(モードごとに切り替える)。それ以外は暗く表示する。
    void setOpenExts(std::vector<std::string> exts) { openExts_ = std::move(exts); }
    const std::vector<std::string>& openExts() const { return openExts_; }
private:
    struct Node {
        std::string name;
        fs::path path;
        bool isDir = false;
        bool expanded = false;
        bool loaded = false;
        std::vector<Node> children;
    };
    struct Row { Node* node; int depth; Node* parent; };
    // 描画・クリック・キーで共通に使う配置(横スクロールバーの有無で本体の高さが変わるため)
    struct Layout {
        SDL_Rect body{};      // 行を並べる領域
        SDL_Rect bar{};       // 横スクロールバーのトラック(hbar のとき)
        SDL_Rect knob{};      // つまみ
        bool hbar = false;
        int contentW = 0;     // 全行の最大幅
        int viewW = 0;        // 表示幅
        int visible = 1;      // 縦に見える行数
    };

    static void listDir(const fs::path& dir, std::vector<Node>& out);
    void loadChildren(Node& n);                    // 再読み込み(開閉状態は引き継ぐ)
    void toggle(Node& n);
    Node* descend(const fs::path& dir, bool expandLast);
    std::vector<Row> flatten();
    void flattenInto(Node& n, int depth, std::vector<Row>& out);
    int indexOfSelected(const std::vector<Row>& rows) const;
    Action openFor(const Node& n);
    bool isOpenable(const fs::path& p) const;
    int textWidthCached(const std::string& name);
    int rowWidth(const Row& r);                               // その行が必要とする幅(インデント + アイコン + 名前)
    Layout layoutFor(SDL_Rect area, const std::vector<Row>& rows);   // scrollX_ もここで範囲内に直す
    void setScrollFromKnob(const Layout& L, int knobX);

    fs::path root_;
    Node rootNode_;
    std::string selected_;      // 選択中のノードのパス
    std::string activeKey_;     // 開いているタブのファイル
    std::string openRequest_;
    int scroll_ = 0;
    bool needReveal_ = false;
    Uint32 lastRefresh_ = 0;

    std::vector<std::string> openExts_{ ".lua" };
    int scrollX_ = 0;                          // 横スクロール量(px)
    bool dragH_ = false;                       // つまみをドラッグ中
    int dragOffset_ = 0;                       // つまみの左端からの掴み位置
    std::unordered_map<std::string, int> widthCache_;   // 名前 -> テキスト幅
};

// ============================================================
// menu_bar
// ============================================================

// 上部のメニューバー(File / Edit ... とドロップダウン)。
//   マウス: タイトルをクリックで開閉 / 開いている間はタイトルにホバーで切り替え
//   キー  : Alt+頭文字で開く / ←→ メニュー切替 / ↑↓ 項目 / Enter 実行 / Esc 閉じる
class MenuBar {
public:
    struct Item {
        std::string label;
        std::string shortcut;     // 表示のみ(右寄せ)
        int id = 0;               // 0 = 区切り線
        bool enabled = true;
        bool checked = false;
    };
    struct Menu {
        std::string title;
        char mnemonic = 0;        // Alt+この文字で開く
        std::vector<Item> items;
    };

    void setMenus(std::vector<Menu> menus) { menus_ = std::move(menus); close(); }
    Item* find(int id);           // 有効/チェック状態の更新用

    bool isOpen() const { return open_ >= 0; }
    void close() { open_ = -1; hover_ = -1; }
    bool openByMnemonic(char c);

    // 項目が実行されたらそのポインタを返す(それ以外は nullptr)。
    const Item* click(int x, int y);
    void hover(int x, int y);
    const Item* key(SDL_Keycode key);        // 開いている間のキー入力(全て消費する)

    void render(SDL_Renderer* ren, int winW);

private:
    SDL_Rect titleRect(int i) const;
    int hitTitle(int x, int y) const;
    void layoutDrop(int m, SDL_Rect& box, std::vector<SDL_Rect>& rects) const;

    std::vector<Menu> menus_;
    int open_ = -1;     // 開いているメニュー
    int hover_ = -1;    // 開いているメニュー内で選択中の項目
};
