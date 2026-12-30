// engine.h : ゲームの実行(元の GameEngine / scene / GameEngine_W に相当)
//
// 元の core.h / comp.h は古い Renderer / EventHandler に依存していたので、
// Lua の API はそのまま、SDL_Renderer / SDL_Event だけで動くように移植した。
// ヘッダのみの構成(engine.cpp は不要)。
#pragma once
#include "sdlutil.h"
#include "ui.h"
#include "sol2/sol.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// どのウィンドウ宛てのイベントか(ウィンドウに属さないイベントは 0)
inline Uint32 eventWindowID(const SDL_Event& e);

// ゲーム用の別ウィンドウ「MDGW GameEngine」(800x600)を開いて、entry.lua を実行する。
class GameRunner {
public:
    GameRunner();
    ~GameRunner();
    GameRunner(const GameRunner&) = delete;
    GameRunner& operator=(const GameRunner&) = delete;

    // entryLua を読み込んでウィンドウを開く。binds は Project.MDGW の [Key_Binds]。
    // font: エラー画面の本文 / bigFont: 見出し。Lua のエラーでも true を返す(エラー画面を出すため)。
    bool start(const std::string& entryLua, const std::unordered_map<std::string, SDL_Keycode>& binds,
        TTF_Font* font, TTF_Font* bigFont);
    void stop();
    bool running() const { return p_ != nullptr; }

    bool owns(const SDL_Event& e) const;     // ゲームのウィンドウ宛てのイベントか
    void handleEvent(const SDL_Event& e);    // キー入力を渡す / ウィンドウを閉じたら停止
    void frame();                            // 1フレーム分の更新と描画(60fps に間引く)

    bool crashed() const;
    const std::string& errorMessage() const;
    Uint32 windowID() const;
    SDL_Renderer* renderer() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

// ################# ここから実装(外から直接使わない) #################
namespace engine_detail {

    // ================= コンポーネント(元の comp.h) =================
    struct pos {
        uint32_t Entity_ID = 0;
        double x = 0;
        double y = 0;
    };
    struct Render_body {
        uint32_t Entity_ID = 0;
        double w = 0;
        double h = 0;
    };
    struct Name {
        uint32_t Entity_ID = 0;
        std::string name;
    };
    struct LuaCom {
        uint32_t Entity_ID = 0;
        sol::table data;
    };

    // ================= シーン(元の comp.h の scene) =================
    class scene {
    private:
        uint32_t next_entity_id = 1;
        std::vector<uint32_t> free_ids;
        std::unordered_set<uint32_t> active_entities;   // 生きている Entity の ID

    public:
        std::vector<pos> Pos;
        std::vector<Render_body> Render_Body;
        std::vector<Name> Name_Body;
        std::unordered_map<std::string, std::vector<LuaCom>> LuaCom_Body;

        void init(sol::state& lua) {
            lua.new_usertype<pos>("pos",
                "Entity_ID", &pos::Entity_ID,
                "x", &pos::x,
                "y", &pos::y);
            lua.new_usertype<Render_body>("Render_body",
                "Entity_ID", &Render_body::Entity_ID,
                "w", &Render_body::w,
                "h", &Render_body::h);
            lua.new_usertype<Name>("Name",
                "Entity_ID", &Name::Entity_ID,
                "name", &Name::name);
            lua.new_usertype<LuaCom>("LuaCom",
                "Entity_ID", &LuaCom::Entity_ID,
                "data", &LuaCom::data);

            lua["create_entity"] = [this]() { return this->create_entity(); };
            lua["add_newCom"] = [this](uint32_t entity_id, sol::table data, std::string com_type) {
                if (com_type == "Render_body") {
                    Render_Body.push_back({ entity_id, data.get_or("w", 0.0), data.get_or("h", 0.0) });
                }
                else if (com_type == "pos") {
                    Pos.push_back({ entity_id, data.get_or("x", 0.0), data.get_or("y", 0.0) });
                }
                else if (com_type == "Name") {
                    Name_Body.push_back({ entity_id, data.get_or<std::string>("name", "") });
                }
                };
            lua["add_newLuaCom"] = [this](uint32_t entity_id, sol::table data, std::string com_type) {
                LuaCom_Body[com_type].push_back({ entity_id, data });
                };
            lua["get_all_entities"] = [this]() { return this->get_all_entities(); };
            lua["get_lua_com"] = [this](uint32_t entity_id, std::string com_type) -> sol::optional<sol::table> {
                auto it = LuaCom_Body.find(com_type);
                if (it != LuaCom_Body.end()) {
                    for (const auto& lua_com : it->second)
                        if (lua_com.Entity_ID == entity_id) return lua_com.data;
                }
                return sol::nullopt;     // 見つからなければ nil
                };
            lua["remove_entity"] = [this](uint32_t entity_id) { this->destroy_entity(entity_id); };
            lua["get_all_any_com"] = [this, &lua]() {
                sol::table all_lua_com = lua.create_table();
                for (const auto& [com_type, vec] : LuaCom_Body) {
                    sol::table com_table = lua.create_table();
                    for (const auto& lua_com : vec) com_table[lua_com.Entity_ID] = lua_com.data;
                    all_lua_com[com_type] = com_table;
                }
                all_lua_com["Render_body"] = lua.create_table();
                for (auto& r : Render_Body) all_lua_com["Render_body"][r.Entity_ID] = std::ref(r);
                all_lua_com["pos"] = lua.create_table();
                for (auto& p : Pos) all_lua_com["pos"][p.Entity_ID] = std::ref(p);
                all_lua_com["Name"] = lua.create_table();
                for (auto& n : Name_Body) all_lua_com["Name"][n.Entity_ID] = std::ref(n);
                return all_lua_com;
                };
            lua.script(R"(
            function get_entity_with(...)
                local com_types = {...}
                local match_entities = {}
                local entitys = get_all_entities()
                local all_coms = get_all_any_com()
                for _, entity_id in ipairs(entitys) do
                    local has_all = true
                    local ent_components = {}
                    for _, com_type in ipairs(com_types) do
                        local com_table = all_coms[com_type]
                        if com_table and com_table[entity_id] then
                            ent_components[com_type] = com_table[entity_id]
                        else
                            has_all = false
                            break
                        end
                    end
                    if has_all then
                        match_entities[entity_id] = ent_components
                    end
                end
                return match_entities
            end
            function for_each(com_name, callback_func)
                for ent_id, com_data in pairs(get_entity_with(table.unpack(com_name))) do
                    callback_func(com_data)
                end
            end
        )");
        }

        uint32_t create_entity() {
            uint32_t id;
            if (!free_ids.empty()) { id = free_ids.back(); free_ids.pop_back(); }
            else id = next_entity_id++;
            active_entities.insert(id);
            return id;
        }

        void destroy_entity(uint32_t entity_id) {
            auto remove_by_id = [entity_id](auto& vec) {
                vec.erase(std::remove_if(vec.begin(), vec.end(),
                    [entity_id](const auto& item) { return item.Entity_ID == entity_id; }), vec.end());
                };
            remove_by_id(Pos);
            remove_by_id(Render_Body);
            remove_by_id(Name_Body);
            for (auto& [com_type, vec] : LuaCom_Body) remove_by_id(vec);
            active_entities.erase(entity_id);
            free_ids.push_back(entity_id);
        }

        const std::unordered_set<uint32_t>& get_all_entities() const { return active_entities; }

        // pos と Render_body を持つ Entity を、赤い四角(中心に緑の点)で描く
        void update_Renderer(SDL_Renderer* ren) {
            for (auto& r : Render_Body) {
                for (auto& p : Pos) {
                    if (r.Entity_ID != p.Entity_ID) continue;
                    SDL_Rect te = { static_cast<int>(p.x) - static_cast<int>(r.w) / 2, static_cast<int>(p.y) - static_cast<int>(r.h) / 2,
                                    static_cast<int>(r.w), static_cast<int>(r.h) };
                    SDL_Rect Po = { static_cast<int>(p.x) - 1, static_cast<int>(p.y) - 1, 3, 3 };
                    SDL_SetRenderDrawColor(ren, 255, 0, 0, 255);
                    SDL_RenderFillRect(ren, &te);
                    SDL_SetRenderDrawColor(ren, 0, 255, 0, 255);
                    SDL_RenderFillRect(ren, &Po);
                }
            }
        }
    };

    // ================= キー入力(元の core.h の keybord_states) =================
    class keybord_states {
    private:
        struct key_b {
            SDL_Keycode ev;        // イベント用(SDL_KEYDOWN / SDL_KEYUP)
            SDL_Scancode p;        // ポーリング用(SDL_GetKeyboardState)
            bool press_U = false;
            bool press_D = false;
            bool pressed = false;
        };

    public:
        std::unordered_map<std::string, key_b> key_bind;

        void set_keybinds(const std::unordered_map<std::string, SDL_Keycode>& binds) {
            for (const auto& [fn_name, e_key] : binds) set_keybind(e_key, fn_name);
        }
        void set_keybind(SDL_Keycode e_key, const std::string& fn_name) {
            key_bind[fn_name] = { e_key, SDL_GetScancodeFromKey(e_key) };
        }
        void eventH(const SDL_Event& e) {
            for (auto& [name, kb] : key_bind) {
                if (e.type == SDL_KEYDOWN && e.key.keysym.sym == kb.ev && e.key.repeat == 0) kb.press_D = true;
                else if (e.type == SDL_KEYUP && e.key.keysym.sym == kb.ev) kb.press_U = true;
            }
        }
        void update() {
            const Uint8* state = SDL_GetKeyboardState(nullptr);
            for (auto& [name, kb] : key_bind) kb.pressed = state[kb.p] != 0;
        }
        void reset() {
            for (auto& [name, kb] : key_bind) { kb.press_U = false; kb.press_D = false; }
        }
    };

    // ================= エンジン(元の core.h の GameEngine) =================
    class GameEngine {
    public:
        bool crash = false;
        std::string error_msg;

        sol::state lua;
        sol::protected_function lua_update;      // Lua のエラーを例外ではなく結果で受ける
        keybord_states ks;
        std::unordered_map<std::string, scene> scenes;
        scene* Now_Scene = nullptr;

        void init() {
            lua = sol::state{};
            lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table, sol::lib::os,
                sol::lib::bit32, sol::lib::io, sol::lib::coroutine, sol::lib::utf8);
            lua.script("print('GameEngine Init!')");
            lua["keyBind"] = [this](SDL_Keycode e_key, std::string fn_name) { ks.set_keybind(e_key, fn_name); };
            lua["keyPressed"] = [this](std::string fn_name) {
                auto it = ks.key_bind.find(fn_name);
                return it != ks.key_bind.end() && it->second.pressed;
                };
            lua["keyPressDown"] = [this](std::string fn_name) {
                auto it = ks.key_bind.find(fn_name);
                return it != ks.key_bind.end() && it->second.press_D;
                };
            lua["keyPressUp"] = [this](std::string fn_name) {
                auto it = ks.key_bind.find(fn_name);
                return it != ks.key_bind.end() && it->second.press_U;
                };
            // 元は c_str() のポインタを返していて、戻る時点で文字列が消えていたので、文字列そのものを返す
            lua["str2char"] = [](const std::string& str) { return str; };
            lua.script(R"(
            local System = {}
            function Sys_Reg(sys_cync)
                table.insert(System, sys_cync)
                print("System Registered!")
            end
            function Update(dt)
                for i, sys in ipairs(System) do
                    sys(dt)
                end
            end
        )");
            lua_update = lua["Update"];
        }

        // entry.lua を読み込んで実行する。構文エラー・実行時エラーは crash にして、メッセージを残す。
        void new_scene(const std::string& name, const std::string& file) {
            init();
            scenes[name] = scene{};
            Now_Scene = &scenes[name];
            Now_Scene->init(lua);

            const std::string src = ui::readFile(file);
            const std::string chunk = "@" + path2string_s(str2path(file).filename());
            sol::protected_function_result r = lua.safe_script(src, sol::script_pass_on_error, chunk);
            if (!r.valid()) {
                sol::error err = r;
                std::cout << "Lua error : " << err.what() << std::endl;
                crash = true;
                error_msg = err.what();
            }
        }
    };

    // ================= エラー画面(元の Renderer::Error_msg) =================
    inline void blit(SDL_Renderer* ren, TTF_Font* font, const std::string& s, int x, int y, SDL_Color c) {
        if (!font || s.empty()) return;
        SDL_Surface* surf = TTF_RenderUTF8_Blended(font, s.c_str(), c);
        if (!surf) return;
        SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, surf);
        SDL_Rect dst{ x, y, surf->w, surf->h };
        SDL_FreeSurface(surf);
        if (!tex) return;
        SDL_RenderCopy(ren, tex, nullptr, &dst);
        SDL_DestroyTexture(tex);
    }

    // 長い行は幅に収まるように折り返す(Lua のエラーは1行がとても長いことがある)
    inline std::vector<std::string> wrapLines(TTF_Font* font, const std::string& msg, int maxW) {
        std::vector<std::string> out;
        std::string text = msg;
        std::replace(text.begin(), text.end(), '\t', ' ');
        size_t start = 0;
        while (start <= text.size()) {
            size_t nl = text.find('\n', start);
            std::string line = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
            std::string cur;
            for (int i = 0; i < (int)line.size();) {
                int len = utf8::charLen(line, i);
                if (len <= 0) break;
                std::string next = cur + line.substr(i, len);
                int w = 0, h = 0;
                if (font) TTF_SizeUTF8(font, next.c_str(), &w, &h);
                if (w > maxW && !cur.empty()) { out.push_back(cur); cur.clear(); next = line.substr(i, len); }
                cur = next;
                i += len;
            }
            out.push_back(cur);
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
        return out;
    }

    inline void drawErrorScreen(SDL_Renderer* ren, TTF_Font* font, TTF_Font* big, const std::string& msg) {
        const SDL_Color white{ 220, 220, 220, 255 };
        SDL_SetRenderDrawColor(ren, 0, 60, 180, 255);
        SDL_RenderClear(ren);
        blit(ren, big, "Script Stop Error! (´・ω・`)", 10, 10, white);
        blit(ren, font, "This script has crashed. Please check the error message below.", 10, 70, white);
        int y = 100;
        for (const auto& line : wrapLines(font, msg, 780)) {
            blit(ren, font, line, 10, y, white);
            y += 20;
            if (y > 580) break;
        }
    }

}  // namespace engine_detail

// ================= GameRunner =================
struct GameRunner::Impl {
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    Uint32 id = 0;
    std::unique_ptr<engine_detail::GameEngine> ge;
    TTF_Font* font = nullptr;
    TTF_Font* bigFont = nullptr;
    Uint32 lastFrame = 0;
    Uint32 lastTick = 0;
};

inline Uint32 eventWindowID(const SDL_Event& e) {
    switch (e.type) {
    case SDL_WINDOWEVENT:                       return e.window.windowID;
    case SDL_KEYDOWN: case SDL_KEYUP:           return e.key.windowID;
    case SDL_TEXTEDITING:                       return e.edit.windowID;
    case SDL_TEXTINPUT:                         return e.text.windowID;
    case SDL_MOUSEMOTION:                       return e.motion.windowID;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: return e.button.windowID;
    case SDL_MOUSEWHEEL:                        return e.wheel.windowID;
    default:                                    return 0;
    }
}

inline GameRunner::GameRunner() = default;
inline GameRunner::~GameRunner() { stop(); }

inline bool GameRunner::start(const std::string& entryLua, const std::unordered_map<std::string, SDL_Keycode>& binds,
    TTF_Font* font, TTF_Font* bigFont) {
    if (p_) return false;
    auto p = std::make_unique<Impl>();
    p->font = font;
    p->bigFont = bigFont;

    p->win = SDL_CreateWindow("MDGW GameEngine", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 800, 600, SDL_WINDOW_RESIZABLE);
    if (!p->win) return false;
    p->ren = SDL_CreateRenderer(p->win, -1, SDL_RENDERER_ACCELERATED);
    if (!p->ren) p->ren = SDL_CreateRenderer(p->win, -1, SDL_RENDERER_SOFTWARE);
    if (!p->ren) { SDL_DestroyWindow(p->win); return false; }
    SDL_RenderSetLogicalSize(p->ren, 800, 600);      // Lua からは 800x600 の座標で見える
    p->id = SDL_GetWindowID(p->win);

    p->ge = std::make_unique<engine_detail::GameEngine>();
    p->ge->new_scene("entry", entryLua);
    p->ge->ks.set_keybinds(binds);                    // 元と同じ順序(スクリプトの keyBind より後に上書き)

    p_ = std::move(p);
    return true;
}

inline void GameRunner::stop() {
    if (!p_) return;
    p_->ge.reset();                                   // Lua の状態を先に片付ける
    if (p_->ren) SDL_DestroyRenderer(p_->ren);
    if (p_->win) SDL_DestroyWindow(p_->win);
    p_.reset();
}

inline bool GameRunner::owns(const SDL_Event& e) const {
    return p_ && eventWindowID(e) == p_->id;
}

inline void GameRunner::handleEvent(const SDL_Event& e) {
    if (!p_) return;
    if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE) { stop(); return; }
    p_->ge->ks.eventH(e);
}

inline void GameRunner::frame() {
    if (!p_) return;
    Impl& p = *p_;
    const Uint32 now = SDL_GetTicks();
    if (now - p.lastFrame < 16) return;               // 60fps に間引く
    p.lastFrame = now;
    const float dt = p.lastTick ? (now - p.lastTick) / 1000.0f : 0.0f;
    p.lastTick = now;

    engine_detail::GameEngine& ge = *p.ge;
    SDL_SetRenderDrawColor(p.ren, 50, 50, 50, 255);
    SDL_RenderClear(p.ren);

    if (!ge.crash) {
        ge.ks.update();                               // 先にキーの状態を取ってから Lua を呼ぶ
        sol::protected_function_result r = ge.lua_update(dt);
        if (!r.valid()) {
            sol::error err = r;
            std::cout << "Lua error : " << err.what() << std::endl;
            ge.crash = true;
            ge.error_msg = err.what();
        }
        else if (ge.Now_Scene) {
            ge.Now_Scene->update_Renderer(p.ren);
        }
        ge.ks.reset();
    }
    if (ge.crash) engine_detail::drawErrorScreen(p.ren, p.font, p.bigFont, ge.error_msg);
    SDL_RenderPresent(p.ren);
}

inline bool GameRunner::crashed() const { return p_ && p_->ge && p_->ge->crash; }

inline const std::string& GameRunner::errorMessage() const {
    static const std::string empty;
    return (p_ && p_->ge) ? p_->ge->error_msg : empty;
}

inline Uint32 GameRunner::windowID() const { return p_ ? p_->id : 0; }
inline SDL_Renderer* GameRunner::renderer() const { return p_ ? p_->ren : nullptr; }