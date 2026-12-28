// tools.h : ペイントとマップエディタ(元の Widget_Paint_v2 / Widget_Map_Ed_u に相当)
//
// 既存の Paint_v2.h/.cpp、canvas.hpp、tileset.hpp、palette_canvas.hpp、map_canvas.hpp は
// そのまま使い、ここではそれらをエディタの画面にはめ込む部分だけを持つ。
#pragma once
#include "ui.h"
#include "Paint_v2.h"
#include "tileset.hpp"
#include "palette_canvas.hpp"
#include "map_canvas.hpp"
#include <memory>
#include <string>

// ---------------------------------------------------------------
// ペイント
//   PaintWidget は bounds の左 200px を「ツリーエクスプローラーの置き場所」として空けた
//   レイアウトになっている(元のアプリはウィンドウ全体を bounds にして、その上にツリーを重ねていた)。
//   App が bounds.x = ツリーの幅 - 200 として渡すので、ツールバーはちょうどツリーの右端から始まる。
// ---------------------------------------------------------------
class PaintPane {
public:
    static constexpr int kReservedLeft = 200;

    bool active() const { return w_ != nullptr; }
    void ensure(SDL_Renderer* ren, SDL_Rect bounds, TTF_Font* font);   // 初回だけ生成(「New Canvas」が開く)
    void setBounds(SDL_Rect b);          // 大きさが変わったときだけキャンバス用テクスチャを作り直す
    void handleEvent(const SDL_Event& e);
    void render();

    bool load(const std::string& path);
    bool save(const std::string& path);
    void newCanvas();                    // 「New Canvas」ダイアログを開き、ファイル名を空にする
    void dismissDialog();                // 開いている「New Canvas」を閉じる(ファイルを開く前に使う)

    std::string path() const { return w_ ? w_->savepath : std::string(); }
    bool modified() const { return w_ && w_->save_dirt; }
    void shutdown();

private:
    std::unique_ptr<PaintWidget> w_;
};

// ---------------------------------------------------------------
// マップエディタ(左: タイルパレット / 右: マップ)
// ---------------------------------------------------------------
class MapPane {
public:
    void setBounds(SDL_Rect rec);
    void handleEvent(const SDL_Event& e);
    void render(SDL_Renderer* ren);

    // タイルセット(.png)。すでにマップがあれば、タイル番号を保ったまま差し替える。
    bool loadTileset(SDL_Renderer* ren, const std::string& png, std::string* err = nullptr);
    bool loadMap(const std::string& dat);       // タイルセットを先に読んでおくこと
    void clear();                               // 新規マップ(名前も空にする)
    bool save();                                // mapName() が空なら false
    bool saveAs(const std::string& dat);

    bool hasTileset() const { return tileset_ != nullptr; }
    const std::string& mapName() const { return mapName_; }
    bool modified() const { return modified_; }
    void shutdown();

private:
    void applyViewports();

    // 破棄の順序のため、タイルセット → パレット → マップ の順に宣言する
    std::unique_ptr<Tileset> tileset_;
    std::unique_ptr<PaletteCanvas> palette_;
    std::unique_ptr<MapCanvas> map_;
    SDL_Rect rec_{ 0, 0, 0, 0 };
    SDL_Rect paletteVp_{ 0, 0, 1, 1 };
    SDL_Rect mapVp_{ 0, 0, 1, 1 };
    std::string mapName_;
    bool modified_ = false;
};
