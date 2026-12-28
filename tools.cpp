#include "tools.h"

using namespace ui;

// ================= PaintPane =================
void PaintPane::ensure(SDL_Renderer* ren, SDL_Rect bounds, TTF_Font* font) {
    if (w_) return;
    w_ = std::make_unique<PaintWidget>();
    w_->init(ren, bounds, 512, 512, font);
}

void PaintPane::setBounds(SDL_Rect b) {
    if (!w_) return;
    const SDL_Rect& c = w_->getBounds();
    if (c.x == b.x && c.y == b.y && c.w == b.w && c.h == b.h) return;
    w_->destroyCanvasTexture();          // 描画用テクスチャは大きさ固定なので、変わったら作り直す
    w_->setBounds(b);
}

void PaintPane::handleEvent(const SDL_Event& e) {
    if (w_) w_->handleEvent(e);
}

void PaintPane::render() {
    if (!w_) return;
    if (w_->canvasDirty()) w_->save_dirt = true;      // 元の Widget_Paint_v2::Render と同じ
    w_->render();
}

void PaintPane::dismissDialog() {
    if (!w_ || !w_->wantsTextInput()) return;
    SDL_Event esc{};
    esc.type = SDL_KEYDOWN;
    esc.key.keysym.sym = SDLK_ESCAPE;
    w_->handleEvent(esc);
}

bool PaintPane::load(const std::string& path) {
    if (!w_) return false;
    SDL_Surface* probe = IMG_Load(path.c_str());      // 読めない画像でキャンバスを壊さないよう先に確かめる
    if (!probe) return false;
    SDL_FreeSurface(probe);
    dismissDialog();
    w_->LoadTextureFromPath(path);
    w_->savepath = path;
    w_->save_dirt = false;
    return true;
}

bool PaintPane::save(const std::string& path) {
    if (!w_) return false;
    std::error_code ec;
    const fs::path p = str2path(path);
    const bool existed = fs::exists(p, ec);
    fs::file_time_type before{};
    if (existed) before = fs::last_write_time(p, ec);

    w_->SaveTextureToPNG(path);

    if (!fs::exists(p, ec)) return false;
    if (existed && fs::last_write_time(p, ec) == before && fs::file_size(p, ec) == 0) return false;
    w_->savepath = path;
    w_->save_dirt = false;
    return true;
}

void PaintPane::newCanvas() {
    if (!w_) return;
    w_->dlgNew_OUT();
    w_->savepath.clear();
}

void PaintPane::shutdown() {
    if (w_) {
        w_->cleanup();
        w_->destroyCanvasTexture();
        w_.reset();
    }
    PaintWidget::shutdownShared(true);   // フォントは App のものを借りているので閉じない
}

// ================= MapPane =================
// 元の Widget_Map_Ed_u と同じ配置: 左に 1/5 のパレット、右に 4/5 のマップ。上の 20px は名前の表示用。
void MapPane::applyViewports() {
    const int wid = rec_.w / 5;
    paletteVp_ = { rec_.x, rec_.y + 20, std::max(1, wid), std::max(1, rec_.h - 200) };
    mapVp_ = { rec_.x + wid, rec_.y + 20, std::max(1, wid * 4), std::max(1, rec_.h - 20) };
    if (palette_) palette_->setViewport(paletteVp_);
    if (map_) map_->setViewport(mapVp_);
}

void MapPane::setBounds(SDL_Rect rec) {
    rec_ = rec;
    applyViewports();
}

bool MapPane::loadTileset(SDL_Renderer* ren, const std::string& png, std::string* err) {
    std::unique_ptr<Tileset> ts;
    try {
        ts = std::make_unique<Tileset>(ren, png);
    }
    catch (const std::exception& ex) {
        if (err) *err = ex.what();
        return false;
    }

    // 差し替え前のマップはタイル番号のまま引き継ぐ(元の実装は空のマップになっていた)
    fs::path tmp;
    if (map_) {
        std::error_code ec;
        tmp = fs::temp_directory_path(ec) / "mdgw_map_swap.dat";
        if (!map_->saveToFile(path2string_s(tmp))) tmp.clear();
    }

    map_.reset();                         // 参照先のタイルセットより先に破棄する
    palette_.reset();
    tileset_ = std::move(ts);
    palette_ = std::make_unique<PaletteCanvas>(ren, *tileset_, paletteVp_);
    map_ = std::make_unique<MapCanvas>(ren, *tileset_, mapVp_);
    palette_->setOnTileSelected([this](int index) { if (map_) map_->setPaintTile(index); });
    map_->setPaintTile(palette_->selectedTile());

    if (!tmp.empty()) {
        map_->loadFromFile(path2string_s(tmp));
        std::error_code ec;
        fs::remove(tmp, ec);
    }
    return true;
}

bool MapPane::loadMap(const std::string& dat) {
    if (!map_) return false;
    if (!map_->loadFromFile(dat)) return false;
    mapName_ = dat;
    modified_ = false;
    return true;
}

void MapPane::clear() {
    if (map_) map_->clearAll();
    mapName_.clear();
    modified_ = false;
}

bool MapPane::save() {
    if (!tileset_ || !map_ || mapName_.empty()) return false;
    tileset_->saveFlags();               // タイルのフラグは「画像名.flags」へ
    if (!map_->saveToFile(mapName_)) return false;
    modified_ = false;
    return true;
}

bool MapPane::saveAs(const std::string& dat) {
    mapName_ = dat;
    return save();
}

void MapPane::handleEvent(const SDL_Event& e) {
    if (!tileset_ || !palette_ || !map_) return;

    const bool paletteUsed = palette_->handleEvent(e);
    if (e.type == SDL_KEYDOWN && paletteUsed) modified_ = true;          // 0〜7 キーでフラグを変えた

    map_->handleEvent(e);

    // 元は「イベントを処理した」だけで未保存にしていて、ズームやパンでも * が付いた。
    // マップの範囲内で左/右ボタンを押した(ドラッグ含む)ときだけ未保存にする。
    auto inMap = [&](int x, int y) { const SDL_Point p{ x, y }; return SDL_PointInRect(&p, &mapVp_) == SDL_TRUE; };
    if (e.type == SDL_MOUSEBUTTONDOWN && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT) &&
        inMap(e.button.x, e.button.y)) modified_ = true;
    if (e.type == SDL_MOUSEMOTION && (e.motion.state & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK)) &&
        inMap(e.motion.x, e.motion.y)) modified_ = true;
}

void MapPane::render(SDL_Renderer* ren) {
    fillRect(ren, rec_, { 18, 18, 22, 255 });

    if (modified_) drawText(ren, "*", rec_.x + 10, rec_.y, kWhite);
    std::string title = mapName_.empty() ? "untitled map" : path2string_s(str2path(mapName_).filename());
    if (tileset_) title += "   [tileset: " + path2string_s(str2path(tileset_->imagePath()).filename()) + "]";
    drawText(ren, title, rec_.x + 25, rec_.y, { 220, 220, 220, 255 });

    fillRect(ren, paletteVp_, { 40, 40, 46, 255 });
    fillRect(ren, mapVp_, { 18, 18, 22, 255 });

    if (!tileset_) {   // タイルセット未読み込み
        const std::string a = "No tileset loaded";
        const std::string b = "Double-click a .png in the explorer, or use File > Open";
        drawText(ren, a, mapVp_.x + (mapVp_.w - textW(a)) / 2, mapVp_.y + mapVp_.h / 2 - gLineH, kWhite);
        drawText(ren, b, mapVp_.x + (mapVp_.w - textW(b)) / 2, mapVp_.y + mapVp_.h / 2, kLineNo);
        return;
    }

    palette_->render();
    drawText(ren, "Selected Tile: " + std::to_string(palette_->selectedTile()),
        paletteVp_.x, paletteVp_.y + paletteVp_.h, { 220, 220, 220, 255 });
    for (int i = 0; i < 8; ++i) {
        drawText(ren, " Flag " + std::to_string(i) + ": " + std::to_string(palette_->selected_flags[i]),
            paletteVp_.x, paletteVp_.y + paletteVp_.h + 20 + i * 20, { 220, 220, 220, 255 });
    }
    map_->render();
}

void MapPane::shutdown() {
    map_.reset();
    palette_.reset();
    tileset_.reset();
}
