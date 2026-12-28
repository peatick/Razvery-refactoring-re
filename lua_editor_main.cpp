// lua_editor_main.cpp : エントリポイント
//
// 使い方:  lua_editor [--font フォント.ttf] [ファイル.lua ...]
//
// 必要なファイル:
//   既存:  sdlutil.h/.cpp  LuaLexer.h/.cpp  config_reader.h
//   追加:  ui.h/.cpp  lang.h/.cpp  tools.h/.cpp  app.h/.cpp  lua_editor_main.cpp
//   既存(そのまま使用): Paint_v2.h/.cpp  canvas.hpp  tileset.hpp  palette_canvas.hpp  map_canvas.hpp
//          (依存の向き: ui <- lang <- app <- main)

#include "app.h"

int main(int argc, char* argv[]) {
    std::vector<std::string> files;
    const char* font = nullptr;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--font" && i + 1 < argc) font = argv[++i];
        else files.push_back(a);
    }

    if (SDL_Init(SDL_INIT_VIDEO) < 0) return 1;
    if (TTF_Init() < 0) return 1;
    IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);   // ペイント / マップエディタが画像を読み書きする

    int ret = 0;
    {
        App app;
        if (app.init(files, font)) app.run();
        else ret = 1;
        app.shutdown();
    }

    IMG_Quit();
    TTF_Quit();
    SDL_Quit();
    return ret;
}
