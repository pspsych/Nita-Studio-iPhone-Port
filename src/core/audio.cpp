#include "audio.h"
#include "platform.h"
#include "SnakyDecoderCore.h"
#include <algorithm>
#include <cstring>
#include <deque>
#include <mutex>
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#include "../third_party/miniaudio.h"

namespace audio {
static std::mutex mx; static std::vector<std::shared_ptr<Voice>> voices; static ma_device dev; static int st = 0;
static void mix(ma_device* d, void* out, const void*, ma_uint32 n) {
    float* o = (float*)out; std::lock_guard<std::mutex> l(mx);
    for (auto& v : voices) {
        if (!v->playing || v->pcm.frames() == 0) continue;
        double p = v->pos, step = (double)v->pcm.rate / d->sampleRate; size_t len = v->pcm.frames(); int ch = v->pcm.ch; float g = v->volume / 32768.0f; const int16_t* s = v->pcm.s.data();
        for (ma_uint32 i = 0; i < n; ++i) {
            if (p >= (double)len) { if (v->loop) p = 0; else { v->playing = false; v->ended = true; break; } }
            size_t a = (size_t)p, b = std::min(a + 1, len - 1); float f = (float)(p - (double)a);
            for (int c = 0; c < 2; ++c) { int k = ch == 1 ? 0 : c; o[i * 2 + c] += (s[a * ch + k] * (1 - f) + s[b * ch + k] * f) * g; }
            p += step;
        }
        v->pos = p;
    }
}
static void init() { if (st) return; ma_device_config c = ma_device_config_init(ma_device_type_playback); c.playback.format = ma_format_f32; c.playback.channels = 2; c.sampleRate = 48000; c.dataCallback = mix; 
#if defined(__APPLE__)
    static ma_context cx; ma_context_config cc = ma_context_config_init(); cc.coreaudio.sessionCategory = ma_ios_session_category_playback; cc.coreaudio.sessionCategoryOptions = ma_ios_session_category_option_mix_with_others; ma_context* use = ma_context_init(nullptr, 0, &cc, &cx) == MA_SUCCESS ? &cx : nullptr;
#else
    ma_context* use = nullptr;
#endif
    st = ma_device_init(use, &c, &dev) == MA_SUCCESS && ma_device_start(&dev) == MA_SUCCESS ? 1 : -1; }
bool available() { return st == 1; }
void start(std::shared_ptr<Voice> v) { init(); std::lock_guard<std::mutex> l(mx); if (std::find(voices.begin(), voices.end(), v) == voices.end()) voices.push_back(std::move(v)); }
void stop(const std::shared_ptr<Voice>& v) { std::lock_guard<std::mutex> l(mx); voices.erase(std::remove(voices.begin(), voices.end(), v), voices.end()); }
void pauseDevice(bool p) { if (st == 1) { if (p) ma_device_stop(&dev); else ma_device_start(&dev); } }
}

void AudioPlayer::open(const std::string& p, bool play) {
    close(); path = p; autoplay = play; loading = true; failed = false; ready = std::make_shared<Pcm>(); state = std::make_shared<std::atomic<int>>(0); auto r = ready; auto s = state;
    std::thread([p, r, s] { *s = loadAudio(p, *r) ? 1 : 2; }).detach();
}
void AudioPlayer::update() {
    if (loading && *state) { loading = false; if (*state == 2) { failed = true; return; } v = std::make_shared<audio::Voice>(); v->pcm = std::move(*ready); v->volume = volume; v->loop = loop; v->playing = autoplay; audio::start(v); }
    if (v) { v->volume = volume; v->loop = loop; }
}
void AudioPlayer::close() { if (v) { v->playing = false; audio::stop(v); } v.reset(); loading = failed = false; path.clear(); }
void AudioPlayer::toggle() { if (!v) return; if (v->ended || v->pos >= (double)v->pcm.frames()) v->seek(0); v->playing = !v->playing; }

struct VideoPlayer::Impl {
    // .snaky
    FILE* f = nullptr; SnakyDecoderCore dec; struct Ix { long off; uint32_t n, raw; uint8_t type; }; std::vector<Ix> ix; int cur = -1; Bytes rgba, buf;
    // ffmpeg
    std::thread th; std::mutex mx; std::deque<Bytes> q; std::atomic<bool> stop{false}, eof{false}; int w = 0, h = 0; double fps = 24, base = 0; int popped = 0; std::string path;
    ~Impl() { stop = true; if (th.joinable()) th.join(); if (f) fclose(f); }
    void run(double at) {
        stop = true; if (th.joinable()) th.join();
        q.clear(); stop = false; eof = false; base = at; popped = 0;
        th = std::thread([this, at] {
            Proc p; std::vector<std::string> a = {plat::paths.ffmpeg, "-v", "error"}; if (at > 0) a.insert(a.end(), {"-ss", fmt("%.3f", at)});
            a.insert(a.end(), {"-i", path, "-an", "-vf", fmt("fps=%g,scale=%d:%d", fps, w, h), "-pix_fmt", "rgba", "-f", "rawvideo", "-"});
            if (p.start(a, true)) while (!stop) {
                { std::unique_lock<std::mutex> l(mx); if (q.size() >= 8) { l.unlock(); std::this_thread::sleep_for(std::chrono::milliseconds(4)); continue; } }
                Bytes b((size_t)w * h * 4); if (p.read(b.data(), b.size()) != (long)b.size()) break; std::lock_guard<std::mutex> l(mx); q.push_back(std::move(b));
            }
            p.kill(); eof = true;
        });
    }
    bool show(int i, Tex& t) {
        if (i < 0 || i >= (int)ix.size()) return false;
        int a = i; if (cur >= 0 && cur < i && i - cur <= 12) a = cur + 1; else while (a > 0 && ix[(size_t)a].type != 1) a--;
        for (; a <= i; ++a) { Ix& x = ix[(size_t)a]; buf.resize(x.n); fseek(f, x.off, SEEK_SET); if (fread(buf.data(), 1, x.n, f) != x.n) return false; dec.decodeVideoChunk(x.type, buf.data(), x.n, x.raw); }
        cur = i; rgba = dec.bgraBuffer; for (size_t k = 0; k < rgba.size(); k += 4) std::swap(rgba[k], rgba[k + 2]); updateTex(t, rgba.data(), dec.header.width, dec.header.height); return true;
    }
};
bool VideoPlayer::open(const std::string& p, bool withAudio, int maxW) {
    close(); path = p; useAudio = withAudio; if (!probe(p, info) || !info.hasVideo) return false; d = std::make_shared<Impl>(); d->path = p;
    if (ext(p) == ".snaky") {
        d->f = fopen(p.c_str(), "rb"); uint8_t h[32]; if (!d->f || fread(h, 1, 32, d->f) != 32 || !d->dec.parseHeader(h, 32) || d->dec.header.width > 4096 || d->dec.header.height > 4096) { d.reset(); return false; }
        auto& hd = d->dec.header; std::vector<int16_t> s; auto v = std::make_shared<audio::Voice>(); v->pcm.rate = hd.audioRate; v->pcm.ch = hd.channels ? hd.channels : 1; uint8_t c[4];
        while (fread(c, 1, 4, d->f) == 4) {
            uint32_t n = c[1] | c[2] << 8 | c[3] << 16, raw = n; uint8_t r[3]; if ((c[0] == 1 || c[0] == 2) && hd.isZlib) { if (fread(r, 1, 3, d->f) != 3) break; raw = r[0] | r[1] << 8 | r[2] << 16; }
            if (c[0] == 1 || c[0] == 2) { d->ix.push_back({ftell(d->f), n, raw, c[0]}); fseek(d->f, (long)n, SEEK_CUR); }
            else if (c[0] == 3 && withAudio && n > 1) { Bytes b(n); if (fread(b.data(), 1, n, d->f) != n) break; if (d->dec.decodeAudioChunk(b.data(), n & ~1u, s)) v->pcm.s.insert(v->pcm.s.end(), s.begin(), s.end()); }
            else fseek(d->f, (long)n, SEEK_CUR);
        }
        if (d->ix.empty()) { d.reset(); return false; }
        total = (int)d->ix.size(); info.duration = total / info.fps; if (withAudio && !v->pcm.s.empty() && v->pcm.rate > 0) { a.v = v; audio::start(v); } d->show(0, tex);
    } else {
        double k = std::min(1.0, (double)maxW / std::max(info.w, 1)); d->w = std::max(2, (int)(info.w * k) & ~1); d->h = std::max(2, (int)(info.h * k) & ~1); d->fps = std::clamp(info.fps > 0 ? info.fps : 24.0, 1.0, 30.0); total = std::max(1, (int)(info.duration * d->fps)); d->run(0); if (withAudio && info.hasAudio) a.open(p, false);
    }
    ok = playing = true; ended = false; t = 0; last = now(); frame = 0; return true;
}
void VideoPlayer::close() { a.close(); d.reset(); freeTex(tex); ok = playing = false; path.clear(); }
void VideoPlayer::seek(double x) { if (!ok) return; x = std::clamp(x, 0.0, info.duration); t = x; ended = false; if (a.v) a.v->seek(x); if (d->f) { frame = std::min((int)(x * info.fps), total - 1); d->show(frame, tex); } else d->run(x); last = now(); }
void VideoPlayer::toggle() { if (!ok) return; if (ended) seek(0); playing = !playing; last = now(); }
void VideoPlayer::update() {
    if (!ok) return; a.volume = volume; a.update(); double n = now(), dt = std::min(n - last, 0.25); last = n;
    bool wait = !d->f && a.loading; if (a.v) { if (a.v->playing != (playing && !wait) && !a.v->ended) { if (std::fabs(a.v->time() - t) > 0.15) a.v->seek(t); a.v->playing = playing && !wait; } }
    if (playing && !wait) { t += dt; if (a.v && a.v->playing && audio::available()) { double x = a.v->time(); if (std::fabs(x - t) > 0.08) t = x; } }
    if (d->f) { int f = (int)(t * info.fps); if (f >= total) { if (loop) { seek(0); return; } f = total - 1; if (playing) { playing = false; ended = true; if (a.v) a.v->playing = false; } } if (f != d->cur) d->show(f, tex); frame = f; return; }
    int want = (int)((t - d->base) * d->fps) + 1; Bytes b; bool got = false; { std::lock_guard<std::mutex> l(d->mx); while (!d->q.empty() && (d->popped < want || !tex.ok())) { b = std::move(d->q.front()); d->q.pop_front(); d->popped++; got = true; } if (d->q.empty() && d->eof && playing && d->popped < want) { ended = true; } }
    if (got) updateTex(tex, b.data(), d->w, d->h); frame = std::min((int)(t * d->fps), total - 1);
    if (ended && playing) { if (loop) seek(0); else { playing = false; if (a.v) a.v->playing = false; } }
}
