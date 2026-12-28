// engine.h : ゲームの実行(元の GameEngine / scene / GameEngine_W に相当)
//
// 元の core.h / comp.h は古い Renderer / EventHandler に依存していたので、
// Lua の API はそのまま、SDL_Renderer / SDL_Event だけで動くように移植した(engine.cpp)。
// sol2 と Lua への依存は engine.cpp に閉じ込めてあり、このヘッダは Lua を必要としない。
#pragma once
#include "sdlutil.h"
#include <memory>
#include <string>
#include <unordered_map>

// どのウィンドウ宛てのイベントか(ウィンドウに属さないイベントは 0)
Uint32 eventWindowID(const SDL_Event& e);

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
