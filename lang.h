// lang.h : Lua の解析と補助(関数定義の照合 / 組み込みAPI / プロジェクト / 関数ヒント / 候補)
// (旧 defs_util.h, builtins.h, project.h, hint.h, completion.h を統合)
#pragma once
#include "LuaLexer.h"
#include <string>
#include <vector>
#include "sdlutil.h"
#include <map>
#include <functional>
#include "ui.h"

// ============================================================
// defs_util
// ============================================================

// defs_util.h : 関数定義の照合ユーティリティ(ヒントと候補の両方で使う)

// 0: 修飾子まで一致(table.insert) / 1: 名前だけ一致 / 2: 不一致
inline int defMatchRank(const lualex::FunctionDefinition& d, const std::string& name, const std::string& qual) {
    if (d.name != name) return 2;
    if (qual.empty()) return d.fullName == name ? 0 : 1;
    auto endsWith = [](const std::string& s, const std::string& suf) {
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
    };
    const std::string a = qual + "." + name, b = qual + ":" + name;
    if (d.fullName == a || d.fullName == b) return 0;
    if (endsWith(d.fullName, "." + a) || endsWith(d.fullName, ":" + a)) return 0;
    return 1;
}

// rank(入出力)より良い一致があればそれを返し、rank を更新する。無ければ nullptr。
inline const lualex::FunctionDefinition* pickDefinition(const std::vector<lualex::FunctionDefinition>& defs,
    const std::string& name, const std::string& qual, int& rank) {
    const lualex::FunctionDefinition* best = nullptr;
    for (const auto& d : defs) {
        int r = defMatchRank(d, name, qual);
        if (r < rank) { rank = r; best = &d; if (rank == 0) break; }
    }
    return best;
}

// ============================================================
// builtins
// ============================================================

// builtins.h : 組み込みAPIの定義(LD.h の template_script に相当)
//   エンジンAPI(keyPressed, create_entity ...)と Lua 標準ライブラリの関数を
//   LuaLexer で解析した FunctionDefinition として持つ。ヒントと候補の両方が使う。

namespace builtins {

const std::vector<lualex::FunctionDefinition>& definitions();
// math.pi など、関数ではない定数("修飾子.名前")
const std::vector<std::string>& constants();
// 名前(と修飾子)から探す。rank は defs_util.h の pickDefinition と同じ使い方。
const lualex::FunctionDefinition* find(const std::string& name, const std::string& qual, int& rank);

}  // namespace builtins

// ============================================================
// project
// ============================================================

// project.h : プロジェクト(LD.h の AssetLoader のうち、エディタに必要な部分だけ)
//   - Project.MDGW の [Path] Project_Current_Path を読み書き(既存ファイルと互換)
//   - プロジェクトの script フォルダ(無ければルート)内の .lua を走査して
//     関数定義の索引を作る(関数ヒントがファイルをまたいで効くようにする)

class ProjectScripts {
public:
    // パスを正規化したキーにする(同じファイルを別表記で開いても同一視するため)
    static std::string keyOf(const std::string& path);

    // Project.MDGW を読んでルートを設定し、走査する。成功で true。
    bool loadConfig(const std::string& cfgPath = "Project.MDGW");
    // ルートを変更して Project.MDGW に書き込み、走査する。
    bool setRoot(const std::string& dir, const std::string& cfgPath = "Project.MDGW");
    // 新規プロジェクト: img / script / maps を作り(元の AssetLoader::init と同じ)、setRoot する。
    bool newProject(const std::string& dir, const std::string& cfgPath = "Project.MDGW");
    // 直近の setRoot / newProject で Project.MDGW を書き込めたか
    bool configWritten() const { return configWritten_; }

    // Project.MDGW の [Key_Binds](Play で使う)。元の AssetLoader::load_binds に相当。
    //   [Key_Binds]
    //   forw = d
    void loadBinds(const std::string& cfgPath = "Project.MDGW");
    const std::unordered_map<std::string, SDL_Keycode>& binds() const { return binds_; }
    // "a"〜"z" / "0"〜"9" / space tab alt ctrl shift up down left right enter esc。不明なら SDLK_UNKNOWN。
    static SDL_Keycode toKeycode(const std::string& s);

    bool hasRoot() const { return !root_.empty(); }
    const fs::path& root() const { return root_; }
    fs::path scriptDir() const;
    bool inProject(const std::string& path) const;

    void rescan();
    void setDefinitions(const std::string& key, const std::vector<lualex::FunctionDefinition>& defs);
    void setFromFile(const std::string& path);
    void remove(const std::string& key);

    // 関数名(と修飾子)から定義を引く。rank は defs_util.h の pickDefinition と同じ使い方。
    const lualex::FunctionDefinition* find(const std::string& name, const std::string& qual, int& rank) const;
    // 全ファイルの定義(候補の収集用)
    const std::map<std::string, std::vector<lualex::FunctionDefinition>>& definitions() const { return defs_; }
    size_t fileCount() const { return defs_.size(); }

private:
    fs::path root_;
    bool configWritten_ = true;
    std::unordered_map<std::string, SDL_Keycode> binds_;
    std::map<std::string, std::vector<lualex::FunctionDefinition>> defs_;
};

// ============================================================
// hint
// ============================================================

// hint.h : 関数ヒント(インレイヒント)

struct Hint {
    std::string name;
    std::vector<std::string> params;
    int active = 0;      // 何番目の引数を入力中か
    int bytePos = 0;     // 関数名の終端(バイト位置)。ヒントの表示X位置に使う
    bool valid = false;
};

// 関数名と修飾子(table.insert の "table"。無ければ空)から定義を引く関数
using FuncLookup = std::function<const lualex::FunctionDefinition*(const std::string& name, const std::string& qualifier)>;

// row行目のcol(バイト位置)にカーソルがあるときに表示すべきヒントを求める。
Hint computeHint(const lualex::LuaLexer* lexer, const FuncLookup& lookup, int row, int col);

// lineText: カーソル行のテキスト / lineX0: 行頭の画面X / caretRowY: カーソル行の画面Y
void drawHint(SDL_Renderer* ren, const Hint& h, const std::string& lineText,
              int lineX0, int caretRowY, int winW, int winH);

// ============================================================
// completion
// ============================================================

// completion.h : 入力中の関数・変数名の候補(オートコンプリート)
//
// 候補の出どころ:
//   - 現在のファイルとプロジェクト内の関数定義(Obj.method / Obj:method も修飾子つきで)
//   - 組み込みAPI(エンジンAPI + Lua標準ライブラリ)
//   - 現在のファイルに出てくる識別子
//   - Lua のキーワード
// 「table.」のように . や : の直後なら、その修飾子のメンバだけを出す。

class Completion {
public:
    enum class Kind { Function, Builtin, Module, Variable, Keyword };
    struct Item {
        std::string text;
        std::string detail;   // 関数なら "(a, b)"
        Kind kind;
    };

    bool visible = false;
    bool navigated = false;   // ↑↓で選んだ後だけ Enter で確定する(普通の改行を邪魔しないため)

    // カーソル位置の単語から候補を作り直す。force=true なら単語が空でも出す。
    void update(const Editor& ed, const lualex::LuaLexer* lexer, const ProjectScripts& project, bool force);
    void hide();
    void move(int delta);
    // 選択中の候補で、入力中の単語を置き換える。置き換えたら true。
    bool accept(Editor& ed);

    void render(SDL_Renderer* ren, const std::string& lineText, int lineX0, int caretRowY,
                int winW, int winH) const;

private:
    std::vector<Item> items_;
    int sel_ = 0;
    int scroll_ = 0;
    int startCol_ = 0;   // 入力中の単語の先頭(バイト位置)
    int row_ = 0;
};
