#pragma once
#include "util.h"

struct Image {
    int w = 0, h = 0, texW = 0, texH = 0;
    Bytes rgba;
    std::string format;
    bool ok() const { return w > 0 && h > 0 && rgba.size() == (size_t)w * h * 4; }
};

extern const char* const kT3xIds[14];      // nombres que usan los .t3s y tex3ds
extern const char* const kT3xNames[14];
extern const char* const kT3xInfo[14];
extern const int kT3xBpp[14];

bool isImageExt(const std::string& e);
bool isAudioExt(const std::string& e);
bool isVideoExt(const std::string& e);

bool loadImage(const std::string& path, Image& out);           // png/jpg/bmp/gif/webp, .t3x, .rawtex, .snaky y video (primer cuadro)
bool savePng(const std::string& path, const Image& img);
Image resizeImage(const Image& img, int w, int h);
Image cropImage(const Image& img, int x, int y, int w, int h);
Bytes encodeT3x(const Image& img, int fmtId);                  // igual que: tex3ds -f <fmt> -z none
bool decodeT3x(const Bytes& data, Image& out);
Bytes encodeRawTex(const Image& img, int kind);                // 0 RGBA8, 1 RGB565, 2 RGBA4
bool decodeRawTex(const Bytes& data, Image& out);

struct Pcm { std::vector<int16_t> s; int rate = 0, ch = 0; size_t frames() const { return ch ? s.size() / ch : 0; } };
Bytes encodeAdp(const Pcm& pcm);
bool decodeAdp(const Bytes& data, Pcm& out);
bool loadAudio(const std::string& path, Pcm& out, int rate = 0, int ch = 0);  // .adp propio; lo demás, ffmpeg

struct SnakyOpts { int w = 400, h = 240, fps = 24, format = 3, scale = 0, audioRate = 32000; bool audio = true; };  // formato: 0 565, 1 444, 2 888, 3 YUV
using Progress = std::function<bool(float)>;                   // false = cancelar
bool convertToSnaky(const std::string& in, const std::string& out, const SnakyOpts& o, std::string& err, const Progress& p = {});
bool convertToMp4(const std::string& in, const std::string& out, const SnakyOpts& o, std::string& err);
bool snakyToMp4(const std::string& in, const std::string& out, std::string& err);
std::string scaleFilter(int w, int h, int mode, int fps);
struct MediaInfo { double duration = 0, fps = 0; int w = 0, h = 0; bool hasVideo = false, hasAudio = false; };
bool probe(const std::string& path, MediaInfo& out);

struct XmlFrame { std::string name; int x = 0, y = 0, w = 0, h = 0, fx = 0, fy = 0, fw = 0, fh = 0; bool rotated = false, trim = false; };
struct Atlas { std::string image; int w = 0, h = 0; std::vector<XmlFrame> frames; };
bool loadAtlas(const std::string& path, Atlas& out);
bool saveAtlas(const std::string& path, const Atlas& a);
std::string animPrefix(const std::string& frameName);          // "heroe idle0003" -> "heroe idle"
std::vector<std::string> atlasPrefixes(const Atlas& a);
