// sound_widget.hpp : 波形エディタ + 作曲ロール(PaintWidget と同じ使い方の部品)
// 必要: SDL2, SDL2_ttf, SDL2_mixer, C++20
#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_mixer.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

class SoundWidget {
public:
    static constexpr int kRate = 44100;          // ホスト側は 44100Hz / S16 / ステレオで開くこと
    static constexpr int kSteps = 64, kPitches = 24;

    // ファイルの指定が必要な操作。ホストがダイアログを出して処理する
    enum class Request { None, Load, ExportWave, ExportSong };

    SoundWidget() = default;
    ~SoundWidget() { cleanup(); }
    SoundWidget(const SoundWidget&) = delete;
    SoundWidget& operator=(const SoundWidget&) = delete;

    // Mix_OpenAudioDevice の後に呼ぶ。font はホスト所有(ここでは閉じない)
    bool init(SDL_Renderer* ren, SDL_Rect bounds, TTF_Font* font) {
        int rate = 0, ch = 0; Uint16 fmt = 0;
        if (!ren || !font || !Mix_QuerySpec(&rate, &fmt, &ch) || rate != kRate || fmt != AUDIO_S16SYS || ch != 2) {
            SDL_SetError("SoundWidget: renderer/font/audio (44100 S16 stereo) required");
            return false;
        }
        ren_ = ren; font_ = font; bounds_ = bounds;
        tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, kW, kH);
        if (!tex_) return false;
        makeSynth();
        return true;
    }
    // レンダラーや Mix_CloseAudio より先に呼ぶ
    void cleanup() {
        stop();
        for (auto* c : synth_) Mix_FreeChunk(c);
        synth_.clear(); tones_.clear();
        if (tex_) { SDL_DestroyTexture(tex_); tex_ = nullptr; }
    }
    void setBounds(const SDL_Rect& b) { bounds_ = b; }

    // SDL_DROPFILE はホスト側で処理すること
    void handleEvent(const SDL_Event& e) {
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
            SDL_Point p{ e.button.x, e.button.y };
            if (SDL_PointInRect(&p, &bounds_)) click(localX(p.x), localY(p.y));
        }
        else if (e.type == SDL_MOUSEMOTION && dragging_) selB_ = xToFrame(localX(e.motion.x));
        else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) dragging_ = false;
        else if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_SPACE) togglePlay();
    }
    Request takeRequest() { const Request r = request_; request_ = Request::None; return r; }
    bool pianoView() const { return piano_; }
    bool modified() const { return songDirty_ || waveDirty_; }
    void newSong() {
        stop(); std::memset(cell_, 0, sizeof(cell_));
        bpm_ = 120; piano_ = true; songDirty_ = false; status_ = "新しい曲";
    }
    bool saveWave(const std::string& path) {     // 波形全体を保存(範囲選択は無視)
        if (audio_.empty()) return fail("保存する波形がありません");
        if (!writeWav(path, audio_.data(), audio_.size())) return false;
        waveDirty_ = false;
        return true;
    }

    void stop() {
        if (preview_) {
            if (previewCh_ >= 0 && Mix_GetChunk(previewCh_) == preview_) Mix_HaltChannel(previewCh_);
            Mix_FreeChunk(preview_); preview_ = nullptr;
        }
        const int n = Mix_AllocateChannels(-1);     // 自分の音だけ止める
        for (int i = 0; i < n; ++i)
            if (Mix_Playing(i) && std::find(synth_.begin(), synth_.end(), Mix_GetChunk(i)) != synth_.end())
                Mix_HaltChannel(i);
        playing_ = false; step_ = -1;
    }

    bool loadWav(const std::string& path) {
        SDL_AudioSpec src{}; Uint8* raw = nullptr; Uint32 len = 0;
        if (!SDL_LoadWAV(path.c_str(), &src, &raw, &len)) return fail("WAVを開けません: " + std::string(SDL_GetError()));
        SDL_AudioStream* s = SDL_NewAudioStream(src.format, src.channels, src.freq, AUDIO_S16SYS, 2, kRate);
        const bool ok = s && SDL_AudioStreamPut(s, raw, (int)len) == 0 && SDL_AudioStreamFlush(s) == 0;
        SDL_FreeWAV(raw);
        std::vector<int16_t> data;
        if (ok) {
            data.resize(SDL_AudioStreamAvailable(s) / sizeof(int16_t));
            SDL_AudioStreamGet(s, data.data(), (int)(data.size() * sizeof(int16_t)));
        }
        if (s) SDL_FreeAudioStream(s);
        if (!ok || data.empty()) return fail("WAVの変換に失敗しました");
        stop(); audio_.swap(data); selA_ = 0; selB_ = frames(); piano_ = false; waveDirty_ = false;
        status_ = "読み込みました: " + path;
        return true;
    }
    bool exportSelection(const std::string& path) {
        if (audio_.empty()) return fail("書き出す波形がありません");
        auto [a, b] = selection();
        return writeWav(path, audio_.data() + a * 2, (size_t)(b - a) * 2);
    }
    bool exportSong(const std::string& path) {   // 試聴と同じ音色でミックス
        if (!hasNotes()) return fail("ノートがありません");
        const double stepFrames = kRate * 15.0 / bpm_;
        std::vector<int16_t> out((size_t)(kSteps * stepFrames) * 2, 0);
        for (int st = 0; st < kSteps; ++st)
            for (int p = 0; p < kPitches; ++p) {
                if (!cell_[st][p]) continue;
                const size_t at = (size_t)(st * stepFrames) * 2;
                for (size_t i = 0; i < tones_[p].size() && at + i < out.size(); ++i)
                    out[at + i] = (int16_t)std::clamp(out[at + i] + tones_[p][i], -32768, 32767);
            }
        return writeWav(path, out.data(), out.size());
    }
    // 曲データ(テキスト): 1行目 BPM、以降 "step pitch"
    bool saveSong(const std::string& path) {
        std::ofstream f(toPath(path));
        f << bpm_ << '\n';
        for (int st = 0; st < kSteps; ++st)
            for (int p = 0; p < kPitches; ++p) if (cell_[st][p]) f << st << ' ' << p << '\n';
        f.flush();
        if (!f) return fail("曲を保存できません");
        songDirty_ = false; status_ = "保存しました: " + path;
        return true;
    }
    bool loadSong(const std::string& path) {
        std::ifstream f(toPath(path));
        int bpm = 0;
        if (!(f >> bpm)) return fail("曲を開けません");
        stop(); std::memset(cell_, 0, sizeof(cell_)); bpm_ = std::clamp(bpm, 40, 240);
        for (int st, p; f >> st >> p;)
            if (st >= 0 && st < kSteps && p >= 0 && p < kPitches) cell_[st][p] = true;
        piano_ = true; songDirty_ = false; status_ = "読み込みました: " + path;
        return true;
    }

    // 毎フレーム呼ぶ(再生の進行もここで行う)
    void render() {
        if (!tex_) return;
        update();
        SDL_Texture* prev = SDL_GetRenderTarget(ren_);
        SDL_BlendMode blend; SDL_GetRenderDrawBlendMode(ren_, &blend);
        SDL_SetRenderTarget(ren_, tex_);
        SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);
        fill({ 0, 0, kW, kH }, { 17, 22, 33, 255 });
        const char* top[] = { playing_ ? "■ 停止" : "▶ 再生", "波形", "作曲", "BPM -", "BPM +" };
        for (int i = 0; i < 5; ++i) button(topRect(i), top[i], (i == 1 && !piano_) || (i == 2 && piano_));
        text(std::to_string(bpm_) + " BPM", 660, 22);
        if (piano_) drawPiano(); else drawWave();
        const char* wave[] = { "WAVを開く", "範囲をトリム", "WAVを書き出す" };
        const char* song[] = { "作曲をWAV出力", "ノートを消去" };
        for (int i = 0; i < (piano_ ? 2 : 3); ++i) button(bottomRect(i), piano_ ? song[i] : wave[i], false);
        text(status_, 20, kH - 30);
        SDL_SetRenderTarget(ren_, prev);
        SDL_SetRenderDrawBlendMode(ren_, blend);
        SDL_RenderCopy(ren_, tex_, nullptr, &bounds_);
    }

private:
    static constexpr int kW = 1080, kH = 660;    // 内部解像度(bounds に拡大縮小)
    static constexpr int kGX = 70, kGY = 80, kCW = 15, kCH = 19;
    static constexpr SDL_Rect kWave{ 30, 80, 1020, 440 };

    static SDL_Rect topRect(int i) { return { 20 + i * 126, 14, 116, 38 }; }
    static SDL_Rect bottomRect(int i) { return { 20 + i * 190, 570, 176, 38 }; }
    static bool hit(const SDL_Rect& r, int x, int y) { SDL_Point p{ x, y }; return SDL_PointInRect(&p, &r); }
    static std::filesystem::path toPath(const std::string& s) {
        return std::filesystem::path(std::u8string(s.begin(), s.end()));
    }
    int localX(int x) const { return (x - bounds_.x) * kW / std::max(1, bounds_.w); }
    int localY(int y) const { return (y - bounds_.y) * kH / std::max(1, bounds_.h); }
    int frames() const { return (int)(audio_.size() / 2); }
    int xToFrame(int x) const {
        return (int)((int64_t)std::clamp(x - kWave.x, 0, kWave.w) * frames() / kWave.w);
    }
    int frameToX(int f) const { return kWave.x + (int)((int64_t)f * kWave.w / std::max(1, frames())); }
    std::pair<int, int> selection() const {      // 狭すぎる選択は全体扱い
        int a = std::min(selA_, selB_), b = std::max(selA_, selB_);
        if (b - a < 64) return { 0, frames() };
        return { a, b };
    }
    bool hasNotes() const {
        for (auto& col : cell_) for (bool on : col) if (on) return true;
        return false;
    }
    bool fail(const std::string& m) { status_ = m; return false; }

    void makeSynth() {                           // C3〜B4、0.5秒の減衰音
        tones_.assign(kPitches, std::vector<int16_t>(kRate));
        for (int p = 0; p < kPitches; ++p) {
            const double w = 6.283185307179586 * 440.0 * std::pow(2.0, (48 + p - 69) / 12.0);
            for (int i = 0; i < kRate / 2; ++i) {
                const double t = (double)i / kRate;
                const double env = std::exp(-5.8 * t) * (1.0 - std::exp(-90 * t));
                const double v = std::sin(w * t) + 0.2 * std::sin(2 * w * t);
                tones_[p][i * 2] = tones_[p][i * 2 + 1] = (int16_t)(v * env * 9000.0);
            }
            synth_.push_back(Mix_QuickLoad_RAW((Uint8*)tones_[p].data(), (Uint32)(kRate * sizeof(int16_t))));
        }
    }
    void playStep() {
        for (int p = 0; p < kPitches; ++p) if (cell_[step_][p]) Mix_PlayChannel(-1, synth_[p], 0);
    }
    void togglePlay() {
        if (playing_) { stop(); return; }
        if (piano_) {
            if (!hasNotes()) { fail("ロールをクリックしてノートを置いてください"); return; }
            playing_ = true; step_ = 0; nextStep_ = SDL_GetTicks64() + 15000.0 / bpm_; playStep();
            return;
        }
        if (audio_.empty()) { fail("先にWAVを読み込んでください"); return; }
        auto [a, b] = selection();
        preview_ = Mix_QuickLoad_RAW((Uint8*)(audio_.data() + a * 2), (Uint32)((b - a) * 4));
        previewCh_ = preview_ ? Mix_PlayChannel(-1, preview_, 0) : -1;
        if (previewCh_ < 0) { stop(); fail("再生できません"); return; }
        playing_ = true;
    }
    void update() {
        if (!playing_) return;
        if (!piano_) { if (!Mix_Playing(previewCh_)) stop(); return; }
        const double now = (double)SDL_GetTicks64(), len = 15000.0 / bpm_;
        if (now < nextStep_) return;
        step_ = (step_ + 1) % kSteps;            // 4小節ループ
        nextStep_ = now - nextStep_ > len ? now + len : nextStep_ + len;
        playStep();
    }
    void click(int x, int y) {
        for (int i = 0; i < 5; ++i) {
            if (!hit(topRect(i), x, y)) continue;
            if (i == 0) togglePlay();
            else if (i <= 2) { stop(); piano_ = (i == 2); }
            else { bpm_ = std::clamp(bpm_ + (i == 3 ? -5 : 5), 40, 240); songDirty_ = true; }
            return;
        }
        for (int i = 0; i < (piano_ ? 2 : 3); ++i) {
            if (!hit(bottomRect(i), x, y)) continue;
            if (piano_) {
                if (i == 1) { stop(); std::memset(cell_, 0, sizeof(cell_)); songDirty_ = true; }
                else if (hasNotes()) request_ = Request::ExportSong;
                else fail("ノートがありません");
            }
            else if (i == 0) request_ = Request::Load;
            else if (i == 1) trim();
            else if (!audio_.empty()) request_ = Request::ExportWave;
            else fail("書き出す波形がありません");
            return;
        }
        if (!piano_ && !audio_.empty() && hit(kWave, x, y)) { stop(); selA_ = selB_ = xToFrame(x); dragging_ = true; }
        else if (piano_ && hit({ kGX, kGY, kSteps * kCW, kPitches * kCH }, x, y)) {
            bool& on = cell_[(x - kGX) / kCW][kPitches - 1 - (y - kGY) / kCH];
            on = !on; songDirty_ = true;
        }
    }
    void trim() {
        const int a = std::min(selA_, selB_), b = std::max(selA_, selB_);
        if (audio_.empty() || b - a < 64) { fail("波形をドラッグして範囲を選んでください"); return; }
        stop();
        audio_ = std::vector<int16_t>(audio_.begin() + a * 2, audio_.begin() + b * 2);
        selA_ = 0; selB_ = frames(); waveDirty_ = true; status_ = "トリムしました";
    }
    bool writeWav(const std::string& path, const int16_t* data, size_t count) {
        std::ofstream f(toPath(path), std::ios::binary);
        auto put = [&](uint32_t v, int n) { for (int i = 0; i < n; ++i) f.put((char)(v >> (8 * i))); };
        const uint32_t bytes = (uint32_t)(count * 2);
        f.write("RIFF", 4); put(36 + bytes, 4); f.write("WAVEfmt ", 8);
        put(16, 4); put(1, 2); put(2, 2); put(kRate, 4); put(kRate * 4, 4); put(4, 2); put(16, 2);
        f.write("data", 4); put(bytes, 4);
        for (size_t i = 0; i < count; ++i) put((uint16_t)data[i], 2);
        f.flush();
        if (!f) return fail("書き出しに失敗しました");
        status_ = "書き出しました: " + path;
        return true;
    }

    void fill(SDL_Rect r, SDL_Color c) {
        SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, c.a);
        SDL_RenderFillRect(ren_, &r);
    }
    void text(const std::string& s, int x, int y) {
        if (s.empty()) return;
        SDL_Surface* sf = TTF_RenderUTF8_Blended(font_, s.c_str(), { 225, 230, 242, 255 });
        if (!sf) return;
        SDL_Texture* t = SDL_CreateTextureFromSurface(ren_, sf);
        SDL_Rect d{ x, y, sf->w, sf->h };
        SDL_FreeSurface(sf);
        if (t) { SDL_RenderCopy(ren_, t, nullptr, &d); SDL_DestroyTexture(t); }
    }
    void button(SDL_Rect r, const char* label, bool on) {
        fill(r, on ? SDL_Color{ 102, 92, 255, 255 } : SDL_Color{ 45, 54, 76, 255 });
        text(label, r.x + 10, r.y + 8);
    }
    void drawWave() {
        fill(kWave, { 24, 31, 46, 255 });
        if (audio_.empty()) { text("ここに WAV ファイルをドロップ", 400, 290); return; }
        const int mid = kWave.y + kWave.h / 2;
        SDL_SetRenderDrawColor(ren_, 91, 211, 196, 255);
        for (int x = 0; x < kWave.w; ++x) {
            const int a = xToFrame(kWave.x + x), b = std::max(a + 1, xToFrame(kWave.x + x + 1));
            int lo = 0, hi = 0;
            for (int i = a; i < b && i < frames(); ++i) { lo = std::min<int>(lo, audio_[i * 2]); hi = std::max<int>(hi, audio_[i * 2]); }
            SDL_RenderDrawLine(ren_, kWave.x + x, mid - hi * 200 / 32768, kWave.x + x, mid - lo * 200 / 32768);
        }
        const int sa = frameToX(std::min(selA_, selB_)), sb = frameToX(std::max(selA_, selB_));
        fill({ sa, kWave.y, std::max(2, sb - sa), kWave.h }, { 110, 103, 255, 50 });
    }
    void drawPiano() {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        for (int p = 0; p < kPitches; ++p) {
            const int y = kGY + (kPitches - 1 - p) * kCH;
            if (p % 12 == 0) text(names[0] + std::to_string(3 + p / 12), 30, y - 3);
            for (int st = 0; st < kSteps; ++st) {
                SDL_Color c = st % 16 == 0 ? SDL_Color{ 48, 58, 80, 255 }
                            : st % 4 == 0 ? SDL_Color{ 36, 45, 63, 255 } : SDL_Color{ 26, 33, 48, 255 };
                if (cell_[st][p]) c = { 102, 92, 255, 255 };
                fill({ kGX + st * kCW, y, kCW - 1, kCH - 1 }, c);
            }
        }
        if (step_ >= 0) fill({ kGX + step_ * kCW, kGY, 3, kPitches * kCH }, { 255, 202, 107, 255 });
    }

    SDL_Renderer* ren_ = nullptr;
    TTF_Font* font_ = nullptr;
    SDL_Texture* tex_ = nullptr;
    SDL_Rect bounds_{};
    std::vector<int16_t> audio_;                 // ステレオ interleaved
    std::vector<std::vector<int16_t>> tones_;
    std::vector<Mix_Chunk*> synth_;
    Mix_Chunk* preview_ = nullptr;
    int previewCh_ = -1;
    bool cell_[kSteps][kPitches] = {};
    int bpm_ = 120, selA_ = 0, selB_ = 0, step_ = -1;
    double nextStep_ = 0;
    bool piano_ = false, playing_ = false, dragging_ = false, songDirty_ = false, waveDirty_ = false;
    Request request_ = Request::None;
    std::string status_ = "Space: 再生 / 停止";
};
