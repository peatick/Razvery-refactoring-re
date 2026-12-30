// lang.cpp : Lua の解析と補助(関数定義の照合 / 組み込みAPI / プロジェクト / 関数ヒント / 候補)
// (旧 defs_util.cpp, builtins.cpp, project.cpp, hint.cpp, completion.cpp を統合)
#include "lang.h"
#include "config_reader.h"
#include <cctype>
#include <unordered_set>

using namespace ui;

// ============================================================
// builtins
// ============================================================

namespace builtins {

// 「function 名前(引数)」と書くだけで定義として登録される(LD.h と同じ方式)。
static const char* kScript = R"(
-- ===== Engine API =====
function keyBind(key, fn_name)
function keyPressed(fn_name)
function keyPressDown(fn_name)
function keyPressUp(fn_name)
function Sys_Reg(system_func)
function create_entity()
function remove_entity(entity_id)
function add_newCom(entity_id, data, com_type)
function add_newLuaCom(entity_id, data, com_type)
function get_all_entities()
function get_lua_com(entity_id, com_type)
function get_all_any_com()
function get_entity_with(...)
function for_each(com_names, callback)

-- ===== Lua base =====
function print(...)
function type(v)
function tostring(v)
function tonumber(v, base)
function pairs(t)
function ipairs(t)
function next(t, key)
function select(index, ...)
function pcall(f, ...)
function xpcall(f, handler, ...)
function error(message, level)
function assert(v, message)
function require(name)
function setmetatable(t, mt)
function getmetatable(t)
function rawget(t, k)
function rawset(t, k, v)
function rawequal(a, b)
function rawlen(v)

-- ===== table =====
function table.insert(list, pos, value)
function table.remove(list, pos)
function table.concat(list, sep, i, j)
function table.sort(list, comp)
function table.unpack(list, i, j)
function table.pack(...)

-- ===== string =====
function string.len(s)
function string.sub(s, i, j)
function string.upper(s)
function string.lower(s)
function string.rep(s, n, sep)
function string.reverse(s)
function string.byte(s, i, j)
function string.char(...)
function string.format(fmt, ...)
function string.find(s, pattern, init, plain)
function string.match(s, pattern, init)
function string.gmatch(s, pattern)
function string.gsub(s, pattern, repl, n)

-- ===== math =====
function math.abs(x)
function math.ceil(x)
function math.floor(x)
function math.sqrt(x)
function math.sin(x)
function math.cos(x)
function math.tan(x)
function math.asin(x)
function math.acos(x)
function math.atan(y, x)
function math.exp(x)
function math.log(x, base)
function math.fmod(x, y)
function math.max(x, ...)
function math.min(x, ...)
function math.random(m, n)
function math.randomseed(seed)

-- ===== os / io =====
function os.time(t)
function os.clock()
function os.date(format, time)
function os.getenv(name)
function io.write(...)
function io.read(format)
function io.open(filename, mode)
function io.lines(filename)
function io.close(file)

-- ===== coroutine / utf8 / bit32 =====
function coroutine.create(f)
function coroutine.resume(co, ...)
function coroutine.yield(...)
function coroutine.status(co)
function coroutine.wrap(f)
function utf8.char(...)
function utf8.len(s)
function utf8.codepoint(s, i, j)
function utf8.offset(s, n, i)
function bit32.band(...)
function bit32.bor(...)
function bit32.bxor(...)
function bit32.bnot(x)
function bit32.lshift(x, n)
function bit32.rshift(x, n)
)";

const std::vector<lualex::FunctionDefinition>& definitions() {
    static const lualex::LuaLexer lexer{ std::string(kScript) };
    return lexer.definedFunctions();
}

const std::vector<std::string>& constants() {
    static const std::vector<std::string> c = { "math.pi", "math.huge" };
    return c;
}

const lualex::FunctionDefinition* find(const std::string& name, const std::string& qual, int& rank) {
    return pickDefinition(definitions(), name, qual, rank);
}

}  // namespace builtins

// ============================================================
// project
// ============================================================

std::string ProjectScripts::keyOf(const std::string& path) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(str2path(path), ec);
    return path2string_s(ec ? str2path(path) : c);
}

// 既存の設定ファイルの他の項目([Key_Binds] など)を壊さないよう、
// Project_Current_Path の行だけを書き換える。
static bool writeConfigPath(const std::string& cfg, const std::string& path) {
    std::vector<std::string> lines;
    {
        std::ifstream in(str2path(cfg));
        std::string l;
        while (std::getline(in, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
        }
    }
    const std::string newLine = "Project_Current_Path = " + path;
    bool replaced = false;
    for (auto& l : lines) {
        size_t p = l.find_first_not_of(" \t");
        if (p != std::string::npos && l.compare(p, 20, "Project_Current_Path") == 0) {
            l = newLine;
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        auto it = std::find(lines.begin(), lines.end(), "[Path]");
        if (it != lines.end()) lines.insert(it + 1, newLine);
        else lines.insert(lines.begin(), { "[Path]", newLine, "" });
    }
    std::ofstream out(str2path(cfg), std::ios::trunc);
    if (!out) return false;
    for (auto& l : lines) out << l << "\n";
    return true;
}

bool ProjectScripts::loadConfig(const std::string& cfgPath) {
    Config c;
    if (!c.load(cfgPath)) return false;
    std::string p = c.get("Path", "Project_Current_Path");
    if (p.empty()) return false;
    fs::path rp = str2path(p);
    std::error_code ec;
    if (!fs::is_directory(rp, ec)) return false;
    root_ = rp;
    rescan();
    loadBinds(cfgPath);
    return true;
}

bool ProjectScripts::setRoot(const std::string& dir, const std::string& cfgPath) {
    fs::path rp = str2path(dir);
    std::error_code ec;
    if (!fs::is_directory(rp, ec)) return false;
    root_ = rp;
    configWritten_ = writeConfigPath(cfgPath, path2string_s(root_));
    rescan();
    loadBinds(cfgPath);
    return true;
}

bool ProjectScripts::newProject(const std::string& dir, const std::string& cfgPath) {
    fs::path rp = str2path(dir);
    std::error_code ec;
    if (!fs::is_directory(rp, ec)) return false;
    for (const char* sub : { "img", "script", "maps", "music" })   // 既にあれば何もしない
        fs::create_directories(rp / sub, ec);
    return setRoot(dir, cfgPath);
}

fs::path ProjectScripts::scriptDir() const {
    std::error_code ec;
    fs::path s = root_ / "script";
    return fs::is_directory(s, ec) ? s : root_;
}

bool ProjectScripts::inProject(const std::string& path) const {
    if (root_.empty()) return false;
    std::error_code ec;
    fs::path r = fs::weakly_canonical(root_, ec);
    fs::path p = fs::weakly_canonical(str2path(path), ec);
    auto m = std::mismatch(r.begin(), r.end(), p.begin(), p.end());
    return m.first == r.end();
}

void ProjectScripts::rescan() {
    defs_.clear();
    if (root_.empty()) return;
    std::error_code ec;
    fs::recursive_directory_iterator it(scriptDir(), fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2)) continue;
        if (!equals_ext(it->path(), ".lua")) continue;
        if (fs::file_size(it->path(), e2) > 4u * 1024u * 1024u) continue;
        setFromFile(path2string_s(it->path()));
    }
}

void ProjectScripts::setDefinitions(const std::string& key, const std::vector<lualex::FunctionDefinition>& defs) {
    defs_[key] = defs;
}

void ProjectScripts::setFromFile(const std::string& path) {
    std::ifstream ifs(str2path(path), std::ios::binary);
    if (!ifs) return;
    std::stringstream ss;
    ss << ifs.rdbuf();
    lualex::LuaLexer lx(ss.str());
    defs_[keyOf(path)] = lx.definedFunctions();
}

void ProjectScripts::remove(const std::string& key) { defs_.erase(key); }

const lualex::FunctionDefinition* ProjectScripts::find(const std::string& name, const std::string& qual, int& rank) const {
    const lualex::FunctionDefinition* best = nullptr;
    for (const auto& [key, defs] : defs_) {
        if (const auto* p = pickDefinition(defs, name, qual, rank)) {
            best = p;
            if (rank == 0) break;
        }
    }
    return best;
}

// ============================================================
// hint
// ============================================================

Hint computeHint(const lualex::LuaLexer* lexer, const FuncLookup& lookup, int row, int col) {
    Hint none;
    if (!lexer) return none;
    auto [tokens, colors, types] = lexer->getLineTokensWithTypes(row);
    (void)colors;
    if (tokens.size() != types.size()) return none;

    struct Entry { bool has = false; Hint h; };
    std::vector<Entry> st;
    using TT = lualex::TokenType;

    int pos = 0;
    std::string lastText, prevText, prev2Text;   // 直前の有効トークン 3 つ
    TT lastType = TT::Unknown;
    int lastEnd = 0;
    bool sawFunctionKw = false;   // この行で "function" を見て、まだ "(" に達していない

    for (size_t i = 0; i < tokens.size(); ++i) {
        const int len = (int)tokens[i].size();
        if (pos + len > col) break;   // カーソルより前に完全に収まるトークンだけ見る
        const int end = pos + len;
        const TT ty = types[i];
        if (ty == TT::Whitespace || ty == TT::Comment) { pos = end; continue; }

        if (ty == TT::Keyword && tokens[i] == "function") sawFunctionKw = true;

        if (ty == TT::Symbol && tokens[i] == "(") {
            Entry e;
            const bool isDefinition = sawFunctionKw;   // function foo( / function Obj.foo( / function(
            sawFunctionKw = false;
            if (!isDefinition && lastType == TT::Function && lookup) {
                // obj.name( / obj:name( の obj を修飾子として渡す
                std::string qual = (prevText == "." || prevText == ":") ? prev2Text : "";
                if (const lualex::FunctionDefinition* d = lookup(lastText, qual)) {
                    e.h.name = d->name;
                    e.h.params = d->params;
                    // obj:method(...) の呼び出しでは self を省略表示
                    if (prevText == ":" && !e.h.params.empty() && e.h.params[0] == "self")
                        e.h.params.erase(e.h.params.begin());
                    e.h.bytePos = lastEnd;
                    e.h.active = 0;
                    e.h.valid = true;
                    e.has = true;
                }
            }
            st.push_back(e);
        }
        else if (ty == TT::Symbol && tokens[i] == "{") {
            st.push_back(Entry{});  // テーブル内のカンマは引数区切りではない
        }
        else if (ty == TT::Symbol && (tokens[i] == ")" || tokens[i] == "}")) {
            if (!st.empty()) st.pop_back();
        }
        else if (ty == TT::Symbol && tokens[i] == ",") {
            if (!st.empty() && st.back().has) st.back().h.active++;
        }

        prev2Text = prevText;
        prevText = lastText;
        lastText = tokens[i];
        lastType = ty;
        lastEnd = end;
        pos = end;
    }
    for (int i = (int)st.size() - 1; i >= 0; --i)
        if (st[i].has) return st[i].h;
    return none;
}

void drawHint(SDL_Renderer* ren, const Hint& h, const std::string& lineText,
              int lineX0, int caretRowY, int winW, int winH) {
    std::vector<std::pair<std::string, SDL_Color>> parts;
    std::vector<bool> underline;
    auto add = [&](const std::string& s, SDL_Color c, bool ul = false) {
        parts.push_back({ s, c });
        underline.push_back(ul);
    };
    add(h.name, kHintName);
    add("(", kHintText);
    for (size_t i = 0; i < h.params.size(); ++i) {
        bool act = (int)i == h.active;
        add(h.params[i], act ? kHintActive : kHintText, act);
        if (i + 1 < h.params.size()) add(", ", kHintText);
    }
    add(")", kHintText);

    int total = 0;
    for (auto& p : parts) total += textW(p.first);

    int x = lineX0 + textW(lineText.substr(0, h.bytePos));
    x = std::min(x, winW - total - 20);
    x = std::max(x, gLeft + kGutterW);
    int y = caretRowY + gLineH;
    if (y + gLineH > winH - kStatusH) y = caretRowY - gLineH;   // 下に収まらなければ上に出す

    SDL_Rect box{ x, y, total + 20, gLineH };
    fillRect(ren, box, kHintBg);
    drawRectOutline(ren, box, { 150, 150, 160, 255 });
    int cx = x + 10;
    for (size_t i = 0; i < parts.size(); ++i) {
        drawText(ren, parts[i].first, cx, y, parts[i].second);
        int w = textW(parts[i].first);
        if (underline[i]) {
            SDL_SetRenderDrawColor(ren, kHintActive.r, kHintActive.g, kHintActive.b, 255);
            SDL_RenderDrawLine(ren, cx, y + gLineH - 3, cx + w, y + gLineH - 3);
        }
        cx += w;
    }
}

// ============================================================
// completion
// ============================================================

namespace {

constexpr int kMaxRows = 8;
constexpr int kMaxItems = 60;

bool isIdentByte(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) || c == '_' || u >= 0x80;
}

// "A.B:foo" -> qual="A.B", member="foo"
void splitFull(const std::string& full, std::string& qual, std::string& member) {
    size_t p = full.find_last_of(".:");
    if (p == std::string::npos) { qual.clear(); member = full; }
    else { qual = full.substr(0, p); member = full.substr(p + 1); }
}
std::string lastSeg(const std::string& q) {
    size_t p = q.find_last_of(".:");
    return p == std::string::npos ? q : q.substr(p + 1);
}
std::string firstSeg(const std::string& q) {
    size_t p = q.find_first_of(".:");
    return p == std::string::npos ? q : q.substr(0, p);
}

std::string paramText(const lualex::FunctionDefinition& d) {
    std::string s = "(";
    for (size_t i = 0; i < d.params.size(); ++i) {
        if (i) s += ", ";
        s += d.params[i];
    }
    return s + ")";
}

// 文字列・コメントの中では候補を出さない(長い複数行のものは先頭行だけ判定できる)
bool inStringOrComment(const lualex::LuaLexer* lx, int row, int col) {
    if (!lx) return false;
    for (const auto& t : lx->getLineTokensRaw(row)) {
        const int s = t.column, e = t.column + (int)t.text.size();
        if (t.type == lualex::TokenType::Comment && col > s && col <= e) return true;
        if (t.type == lualex::TokenType::String && col > s && col < e) return true;
    }
    return false;
}

SDL_Color kindColor(Completion::Kind k) {
    switch (k) {
    case Completion::Kind::Function: return { 166, 226, 46, 255 };
    case Completion::Kind::Builtin:  return { 130, 210, 120, 255 };
    case Completion::Kind::Module:   return { 78, 201, 176, 255 };
    case Completion::Kind::Keyword:  return { 86, 156, 214, 255 };
    default:                         return { 220, 220, 220, 255 };
    }
}

}  // namespace

void Completion::hide() {
    visible = false;
    navigated = false;
    items_.clear();
    sel_ = 0;
    scroll_ = 0;
}

void Completion::update(const Editor& ed, const lualex::LuaLexer* lexer, const ProjectScripts& project, bool force) {
    hide();
    if (!ed.imeComposing.empty() || ed.hasSelection) return;

    const int row = ed.cursor.row, col = ed.cursor.col;
    const std::string& line = ed.buf.line(row);
    if (col > (int)line.size()) return;

    // --- 入力中の単語と修飾子 ---
    int start = col;
    while (start > 0 && isIdentByte(line[start - 1])) --start;
    const std::string word = line.substr(start, col - start);
    if (!word.empty() && std::isdigit(static_cast<unsigned char>(word[0]))) return;

    std::string qual;
    bool hasQual = false;
    if (start > 0 && (line[start - 1] == '.' || line[start - 1] == ':')) {
        const char sep = line[start - 1];
        if (start >= 2 && line[start - 2] == sep) return;   // ".." 連結 / "::" ラベル
        const int qe = start - 1;
        int qs = qe;
        while (qs > 0 && isIdentByte(line[qs - 1])) --qs;
        if (qs == qe) return;                                // foo(). のように修飾子が識別子でない
        qual = line.substr(qs, qe - qs);
        hasQual = true;
    }
    if (!force && !hasQual && word.empty()) return;
    if (inStringOrComment(lexer, row, col)) return;

    // --- 候補の収集(先に追加したものが重複時に残る) ---
    std::vector<Item> all;
    std::unordered_set<std::string> seen;
    auto add = [&](const std::string& text, const std::string& detail, Kind k) {
        if (text.empty() || text == word) return;
        if (!seen.insert(text).second) return;
        all.push_back({ text, detail, k });
    };
    auto addDef = [&](const lualex::FunctionDefinition& d, Kind k) {
        std::string q, m;
        splitFull(d.fullName, q, m);
        if (hasQual) {
            if (!q.empty() && lastSeg(q) == qual) add(m, paramText(d), k);
        }
        else if (q.empty()) {
            add(m, paramText(d), k);
        }
        else {
            add(firstSeg(q), "", k == Kind::Builtin ? Kind::Module : Kind::Variable);
        }
    };

    if (lexer) for (const auto& d : lexer->definedFunctions()) addDef(d, Kind::Function);
    for (const auto& [key, defs] : project.definitions())
        for (const auto& d : defs) addDef(d, Kind::Function);
    for (const auto& d : builtins::definitions()) addDef(d, Kind::Builtin);
    for (const auto& c : builtins::constants()) {
        std::string q, m;
        splitFull(c, q, m);
        if (hasQual) { if (lastSeg(q) == qual) add(m, "const", Kind::Builtin); }
        else add(firstSeg(q), "", Kind::Module);
    }

    // 現在のファイルに出てくる識別子
    if (lexer) {
        using TT = lualex::TokenType;
        std::string last, prev;
        for (const auto& t : lexer->tokens()) {
            if (t.type == TT::Whitespace || t.type == TT::Comment) continue;
            if (t.type == TT::Identifier || t.type == TT::Function) {
                const bool afterSep = (last == "." || last == ":");
                const Kind k = t.type == TT::Function ? Kind::Function : Kind::Variable;
                if (hasQual) { if (afterSep && prev == qual) add(t.text, "", k); }
                else if (!afterSep) add(t.text, "", k);
            }
            prev = last;
            last = t.text;
        }
    }

    if (!hasQual) {
        static const char* kw[] = { "and", "break", "do", "else", "elseif", "end", "false", "for",
            "function", "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return",
            "then", "true", "until", "while" };
        for (const char* k : kw) add(k, "", Kind::Keyword);
    }

    // --- 絞り込みと並べ替え ---
    const std::string lw = lowerAscii(word);
    struct Scored { Item item; int rank; std::string key; };
    std::vector<Scored> hits;
    for (auto& it : all) {
        std::string lt = lowerAscii(it.text);
        if (lt.compare(0, lw.size(), lw) != 0) continue;
        int rank = (it.text.compare(0, word.size(), word) == 0) ? 0 : 1;   // 大文字小文字まで一致を優先
        hits.push_back({ it, rank, lt });
    }
    if (hits.empty()) return;
    std::stable_sort(hits.begin(), hits.end(), [](const Scored& a, const Scored& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        if (a.item.kind != b.item.kind) return a.item.kind < b.item.kind;
        return a.key < b.key;
    });
    for (int i = 0; i < (int)hits.size() && i < kMaxItems; ++i) items_.push_back(hits[i].item);

    visible = true;
    startCol_ = start;
    row_ = row;
}

void Completion::move(int delta) {
    const int n = (int)items_.size();
    if (n == 0) return;
    sel_ = ((sel_ + delta) % n + n) % n;
    navigated = true;
    if (sel_ < scroll_) scroll_ = sel_;
    if (sel_ >= scroll_ + kMaxRows) scroll_ = sel_ - kMaxRows + 1;
}

bool Completion::accept(Editor& ed) {
    if (!visible || items_.empty() || sel_ >= (int)items_.size()) return false;
    if (ed.cursor.row != row_) { hide(); return false; }
    const std::string text = items_[sel_].text;
    ed.selAnchor = { row_, startCol_ };    // 入力済みの部分を選択して置き換える(Undo も1回で戻る)
    ed.hasSelection = true;
    ed.insertText(text);
    hide();
    return true;
}

void Completion::render(SDL_Renderer* ren, const std::string& lineText, int lineX0, int caretRowY,
                        int winW, int winH) const {
    if (!visible || items_.empty()) return;
    const int n = (int)items_.size();
    const int rows = std::min(n, kMaxRows);

    int maxW = 0;
    for (int i = 0; i < rows; ++i) {
        const Item& it = items_[scroll_ + i];
        int w = textW(it.text) + (it.detail.empty() ? 0 : 14 + textW(it.detail));
        maxW = std::max(maxW, w);
    }
    const int w = std::clamp(maxW + 20, 120, 460);
    const int h = rows * gLineH + 4;

    int x = lineX0 + textW(lineText.substr(0, startCol_));
    x = std::max(gLeft + kGutterW, std::min(x, winW - w - 4));
    int y = caretRowY + gLineH;
    if (y + h > winH - kStatusH) y = caretRowY - h;   // 下に収まらなければ上に出す

    SDL_Rect box{ x, y, w, h };
    fillRect(ren, box, { 45, 47, 58, 255 });
    drawRectOutline(ren, box, { 100, 100, 125, 255 });

    SDL_RenderSetClipRect(ren, &box);
    for (int i = 0; i < rows; ++i) {
        const int idx = scroll_ + i;
        const Item& it = items_[idx];
        const int ry = y + 2 + i * gLineH;
        if (idx == sel_) fillRect(ren, { x + 1, ry, w - 2, gLineH }, kSel);
        drawText(ren, it.text, x + 8, ry, kindColor(it.kind));
        if (!it.detail.empty())
            drawText(ren, it.detail, x + 8 + textW(it.text) + 14, ry, { 130, 130, 150, 255 });
    }
    SDL_RenderSetClipRect(ren, nullptr);

    // 件数が多いときの位置表示
    if (n > rows) {
        std::string pos = std::to_string(sel_ + 1) + "/" + std::to_string(n);
        int pw = textW(pos);
        fillRect(ren, { x + w - pw - 8, y + h, pw + 8, gLineH }, { 45, 47, 58, 255 });
        drawText(ren, pos, x + w - pw - 4, y + h, kLineNo);
    }
}

// ================= Key_Binds =================
SDL_Keycode ProjectScripts::toKeycode(const std::string& s) {
    const std::string t = lowerAscii(s);
    if (t.size() == 1) {
        const char c = t[0];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return c;   // SDLK_a〜SDLK_z / SDLK_0〜9 は ASCII と同じ値
    }
    if (t == "space") return SDLK_SPACE;
    if (t == "tab") return SDLK_TAB;
    if (t == "alt") return SDLK_LALT;
    if (t == "ctrl") return SDLK_LCTRL;
    if (t == "shift") return SDLK_LSHIFT;
    if (t == "up") return SDLK_UP;
    if (t == "down") return SDLK_DOWN;
    if (t == "left") return SDLK_LEFT;
    if (t == "right") return SDLK_RIGHT;
    if (t == "enter" || t == "return") return SDLK_RETURN;
    if (t == "esc" || t == "escape") return SDLK_ESCAPE;
    return SDLK_UNKNOWN;
}

void ProjectScripts::loadBinds(const std::string& cfgPath) {
    binds_.clear();
    Config c;
    if (!c.load(cfgPath)) return;
    for (const auto& [name, value] : c.get_section("Key_Binds")) {
        const SDL_Keycode k = toKeycode(value);
        if (k != SDLK_UNKNOWN) binds_[name] = k;
    }
}
