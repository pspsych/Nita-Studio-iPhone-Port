#pragma once
#include "formats.h"
#include "gfx.h"
#include <atomic>
#include <memory>
#include <thread>

namespace audio {
// Una voz que suena; el PCM vive en memoria.
struct Voice { Pcm pcm; std::atomic<double> pos{0}; std::atomic<float> volume{1}; std::atomic<bool> playing{false}, loop{false}, ended{false};
    double time() const { return pcm.rate ? pos.load() / pcm.rate : 0; } double duration() const { return pcm.rate ? (double)pcm.frames() / pcm.rate : 0; } void seek(double t) { pos = std::max(0.0, std::min(t * pcm.rate, (double)pcm.frames())); ended = false; } };
void start(std::shared_ptr<Voice> v);
void stop(const std::shared_ptr<Voice>& v);
void pauseDevice(bool p);          // app en segundo plano
bool available();
}
// Carga en otro hilo y reproduce.
struct AudioPlayer {
    std::string path; std::shared_ptr<audio::Voice> v; bool loading = false, failed = false; std::shared_ptr<std::atomic<int>> token = std::make_shared<std::atomic<int>>(0); std::shared_ptr<Pcm> ready; std::shared_ptr<std::atomic<int>> state; bool autoplay = true, loop = false; float volume = 1;
    void open(const std::string& p, bool play = true); void close(); void update(); bool playing() const { return v && v->playing; } void toggle(); ~AudioPlayer() { close(); }
};
// Video: .snaky con el decodificador propio; lo demás, por una tubería de ffmpeg.
struct VideoPlayer {
    std::string path; MediaInfo info; Tex tex; bool ok = false, playing = false, loop = false, ended = false, useAudio = true; int frame = 0, total = 0; double t = 0, last = 0; float volume = 1;
    bool open(const std::string& p, bool withAudio, int maxW = 854); void close(); void update(); void toggle(); void seek(double time); ~VideoPlayer() { close(); }
private:
    struct Impl; std::shared_ptr<Impl> d; AudioPlayer a; void restart(double at);
};
