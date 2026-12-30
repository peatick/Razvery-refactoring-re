// sound_pane.hpp : SoundWidget をエディタの画面にはめ込む部分(PaintPane と同じ役割)
// オーディオと日本語フォントは、最初に Music モードを開いたときに用意する。
#pragma once
#include "sound_widget.hpp"
#include <memory>

class SoundPane {
public:
    bool active() const { return w_ != nullptr; }

    // fallback: 日本語フォントが見つからないときに借りるフォント
    bool ensure(SDL_Renderer* ren, TTF_Font* fallback) {
        if (w_) return true;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return false;
        // allowed_changes = 0 なので、必ず 44100Hz / S16 / ステレオになる
        if (Mix_OpenAudioDevice(SoundWidget::kRate, AUDIO_S16SYS, 2, 1024, nullptr, 0) != 0) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return false;
        }
        audioOpen_ = true;
        Mix_AllocateChannels(64);          // 和音と余韻が重なるので多めに
        const char* fonts[] = {
            "fonts/PixelMplus12-Bold.ttf",
            "C:\\Windows\\Fonts\\msgothic.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
            "/System/Library/Fonts/Hiragino Sans GB.ttc",
        };
        for (const char* f : fonts)
            if ((font_ = TTF_OpenFont(f, 18))) break;
        w_ = std::make_unique<SoundWidget>();
        if (!w_->init(ren, { 0, 0, 1, 1 }, font_ ? font_ : fallback)) { shutdown(); return false; }
        return true;
    }
    // 縦横比(1080:660)を保って area の中央に置く
    void setBounds(SDL_Rect area) {
        if (!w_) return;
        int w = area.w, h = w * 660 / 1080;
        if (h > area.h) { h = area.h; w = h * 1080 / 660; }
        w_->setBounds({ area.x + (area.w - w) / 2, area.y + (area.h - h) / 2, w, h });
    }
    void handleEvent(const SDL_Event& e) { if (w_) w_->handleEvent(e); }
    void render() { if (w_) w_->render(); }
    void stop() { if (w_) w_->stop(); }

    bool load(const std::string& path, bool wav) {
        if (!w_ || !(wav ? w_->loadWav(path) : w_->loadSong(path))) return false;
        (wav ? wavePath_ : songPath_) = path;
        return true;
    }
    // 今の画面のもの(作曲: 曲データ / 波形: WAV)を保存する
    bool save(const std::string& path, bool wavExt) {
        if (!w_) return false;
        if (w_->pianoView()) {
            if (wavExt) return w_->exportSong(path);   // .wav を指定されたら音声として書き出す
            if (!w_->saveSong(path)) return false;
            songPath_ = path;
        }
        else {
            if (!w_->saveWave(path)) return false;
            wavePath_ = path;
        }
        return true;
    }
    bool exportTo(SoundWidget::Request what, const std::string& path) {
        if (!w_) return false;
        return what == SoundWidget::Request::ExportSong ? w_->exportSong(path) : w_->exportSelection(path);
    }
    void newSong() { if (w_) { w_->newSong(); songPath_.clear(); } }

    SoundWidget::Request takeRequest() { return w_ ? w_->takeRequest() : SoundWidget::Request::None; }
    bool pianoView() const { return w_ && w_->pianoView(); }
    std::string path() const { return pianoView() ? songPath_ : wavePath_; }
    bool modified() const { return w_ && w_->modified(); }

    void shutdown() {
        w_.reset();                        // チャンクを解放してからオーディオを閉じる
        if (font_) { TTF_CloseFont(font_); font_ = nullptr; }
        if (audioOpen_) { Mix_CloseAudio(); SDL_QuitSubSystem(SDL_INIT_AUDIO); audioOpen_ = false; }
    }

private:
    std::unique_ptr<SoundWidget> w_;
    TTF_Font* font_ = nullptr;
    bool audioOpen_ = false;
    std::string songPath_, wavePath_;
};
