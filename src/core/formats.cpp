#include "formats.h"
#include "platform.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <zlib.h>
#include "../third_party/rg_etc1.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "SnakyDecoderCore.h"

const char* const kT3xIds[14] = {"rgba8", "rgb8", "rgba5551", "rgb565", "rgba4", "la8", "hilo8", "l8", "a8", "la4", "l4", "a4", "etc1", "etc1a4"};
const char* const kT3xNames[14] = {"RGBA8888 (32-bit)", "RGB888 (24-bit)", "RGBA5551 (16-bit)", "RGB565 (16-bit)", "RGBA4444 (16-bit, Recommended)", "LA8 (16-bit)", "HILO8 (16-bit)", "L8 (8-bit Luminance)", "A8 (8-bit Alpha)", "LA4 (8-bit)", "L4 (4-bit)", "A4 (4-bit)", "ETC1 (Compressed, No Alpha)", "ETC1A4 (Compressed + Alpha)"};
const char* const kT3xInfo[14] = {"32-bit R8G8B8A8 (full color + smooth alpha).", "24-bit R8G8B8 (full color, no alpha).", "16-bit R5G5B5A1 (sharp color, 1-bit on/off alpha).", "16-bit R5G6B5 (high color, no alpha).", "16-bit R4G4B4A4 (balanced color + alpha).", "16-bit L8A8 (smooth grayscale + alpha).", "16-bit HILO8 (2-channel RG data only).", "8-bit L8 (grayscale only, no alpha).", "8-bit A8 (alpha mask only).", "8-bit L4A4 (compact grayscale + alpha).", "4-bit L4 (ultra-compact grayscale, no alpha).", "4-bit A4 (ultra-compact alpha mask).", "4-bit ETC1 4x4 hardware blocks (no alpha).", "8-bit ETC1 + 4-bit alpha hardware blocks."};
const int kT3xBpp[14] = {32, 24, 16, 16, 16, 16, 16, 8, 8, 8, 4, 4, 4, 8};

static bool in(const std::string& e, std::initializer_list<const char*> l) { for (auto x : l) if (e == x) return true; return false; }
bool isImageExt(const std::string& e) { return in(e, {".png", ".jpg", ".jpeg", ".bmp", ".t3x", ".rawtex", ".webp", ".gif", ".tga"}); }
bool isAudioExt(const std::string& e) { return in(e, {".ogg", ".wav", ".mp3", ".adp", ".m4a", ".flac", ".opus", ".aac", ".wma"}); }
bool isVideoExt(const std::string& e) { return in(e, {".mp4", ".mkv", ".mov", ".avi", ".webm", ".wmv", ".snaky", ".m4v", ".3gp", ".flv"}); }

template <class T> static T rd(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
template <class T> static void put(Bytes& b, T v) { const uint8_t* p = (const uint8_t*)&v; b.insert(b.end(), p, p + sizeof v); }
static int pot(int v) { int p = 8; while (p < v) p *= 2; return p; }
static inline size_t morton(int x, int y) { return (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3; }

// ---- imágenes ---------------------------------------------------------------
Image resizeImage(const Image& s, int w, int h) {
    if (!s.ok() || (w == s.w && h == s.h) || w < 1 || h < 1) return s;
    // Media por área al reducir y bilineal al ampliar, con alfa premultiplicado.
    Image d; d.w = w; d.h = h; d.format = s.format; d.rgba.resize((size_t)w * h * 4);
    struct Span { int a; std::vector<float> k; };
    auto spans = [](int from, int to) {
        std::vector<Span> v((size_t)to); float r = (float)from / to, sup = std::max(r, 1.0f);
        for (int i = 0; i < to; ++i) {
            float c = (i + 0.5f) * r - 0.5f; int a = (int)std::ceil(c - sup), b = (int)std::floor(c + sup); a = std::max(a, 0); b = std::min(b, from - 1);
            Span& s = v[(size_t)i]; s.a = a; float t = 0; for (int j = a; j <= b; ++j) { float k = std::max(0.0f, 1 - std::fabs(j - c) / sup); s.k.push_back(k); t += k; }
            if (t <= 0) { s.k.assign(1, 1.0f); s.a = std::clamp((int)std::lround(c), 0, from - 1); t = 1; }
            for (float& k : s.k) k /= t;
        }
        return v;
    };
    auto sx = spans(s.w, w), sy = spans(s.h, h);
    std::vector<float> t((size_t)w * s.h * 4);
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < w; ++x) {
        float o[4] = {}; const Span& p = sx[(size_t)x];
        for (size_t k = 0; k < p.k.size(); ++k) { const uint8_t* q = &s.rgba[((size_t)y * s.w + p.a + k) * 4]; float a = q[3] * p.k[k]; o[0] += q[0] * a; o[1] += q[1] * a; o[2] += q[2] * a; o[3] += a; }
        memcpy(&t[((size_t)y * w + x) * 4], o, sizeof o);
    }
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        float o[4] = {}; const Span& p = sy[(size_t)y];
        for (size_t k = 0; k < p.k.size(); ++k) { const float* q = &t[((p.a + k) * w + x) * 4]; for (int c = 0; c < 4; ++c) o[c] += q[c] * p.k[k]; }
        uint8_t* q = &d.rgba[((size_t)y * w + x) * 4];
        for (int c = 0; c < 3; ++c) q[c] = o[3] > 0 ? (uint8_t)std::clamp(o[c] / o[3] + 0.5f, 0.0f, 255.0f) : 0;
        q[3] = (uint8_t)std::clamp(o[3] + 0.5f, 0.0f, 255.0f);
    }
    return d;
}
Image cropImage(const Image& s, int x, int y, int w, int h) {
    Image d; d.w = std::max(w, 1); d.h = std::max(h, 1); d.format = s.format; d.rgba.assign((size_t)d.w * d.h * 4, 0);
    for (int j = 0; j < d.h; ++j) for (int i = 0; i < d.w; ++i) { int a = x + i, b = y + j; if (a >= 0 && b >= 0 && a < s.w && b < s.h) memcpy(&d.rgba[((size_t)j * d.w + i) * 4], &s.rgba[((size_t)b * s.w + a) * 4], 4); }
    return d;
}
bool savePng(const std::string& path, const Image& m) {
    if (!m.ok()) return false;
    Bytes raw; raw.reserve((size_t)(m.w * 4 + 1) * m.h);
    for (int y = 0; y < m.h; ++y) {   // filtro Up: buen tamaño y rápido
        raw.push_back(2); const uint8_t* r = &m.rgba[(size_t)y * m.w * 4];
        for (int i = 0; i < m.w * 4; ++i) raw.push_back((uint8_t)(r[i] - (y ? r[i - m.w * 4] : 0)));
    }
    uLongf n = compressBound((uLong)raw.size()); Bytes z(n); if (compress2(z.data(), &n, raw.data(), (uLong)raw.size(), 7) != Z_OK) return false; z.resize(n);
    Bytes o = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    auto be = [](Bytes& b, uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back((uint8_t)(v >> (i * 8))); };
    auto chunk = [&](const char* t, const Bytes& d) { be(o, (uint32_t)d.size()); size_t a = o.size(); o.insert(o.end(), t, t + 4); o.insert(o.end(), d.begin(), d.end()); be(o, (uint32_t)crc32(0, &o[a], (uInt)(o.size() - a))); };
    Bytes h; be(h, (uint32_t)m.w); be(h, (uint32_t)m.h); h.insert(h.end(), {8, 6, 0, 0, 0}); chunk("IHDR", h); chunk("IDAT", z); chunk("IEND", {});
    return writeFile(path, o.data(), o.size());
}
static int luminance(const uint8_t* p, int bits) {
    auto inv = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    double v = 0.212655 * inv(p[0] / 255.0) + 0.715158 * inv(p[1] / 255.0) + 0.072187 * inv(p[2] / 255.0);
    v = v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
    return (int)((uint32_t)(std::clamp(v, 0.0, 1.0) * 65535) * (1u << bits) / 65536);
}
Bytes encodeT3x(const Image& m, int f) {
    Bytes o; if (!m.ok() || m.w > 1024 || m.h > 1024 || f < 0 || f > 13) return o;
    int W = pot(m.w), H = pot(m.h);
    size_t size = (size_t)W * H * kT3xBpp[f] / 8; o.reserve(size + 21);
    auto lg = [](int v) { int n = 0; while ((8 << n) < v) n++; return n; };
    put<uint16_t>(o, 1); o.push_back((uint8_t)(lg(W) | lg(H) << 3)); o.push_back((uint8_t)f); o.push_back(0);
    put<uint16_t>(o, (uint16_t)m.w); put<uint16_t>(o, (uint16_t)m.h); put<uint16_t>(o, 0); put<uint16_t>(o, 1024);
    put<uint16_t>(o, (uint16_t)(m.w * 1024 / W)); put<uint16_t>(o, (uint16_t)(1024 - m.h * 1024 / H));
    if (size < 0x1000000) put<uint32_t>(o, (uint32_t)size << 8); else { put<uint32_t>(o, 0x80u | (uint32_t)size << 8); put<uint32_t>(o, (uint32_t)(size >> 24)); }
    static const uint8_t zero[4] = {};
    auto px = [&](int x, int y) { return x < m.w && y < m.h ? &m.rgba[((size_t)y * m.w + x) * 4] : zero; };
    if (f == 12 || f == 13) {
        static bool init = [] { rg_etc1::pack_etc1_block_init(); return true; }(); (void)init;
        rg_etc1::etc1_pack_params pp; pp.clear(); pp.m_quality = rg_etc1::cMediumQuality;
        for (int ty = 0; ty < H; ty += 8) for (int tx = 0; tx < W; tx += 8) for (int b = 0; b < 4; ++b) {
            int bx = tx + (b & 1) * 4, by = ty + (b >> 1) * 4; uint8_t src[64], out[8], al[8] = {};
            for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) { const uint8_t* p = px(bx + x, by + y); uint8_t* q = &src[y * 16 + x * 4]; q[0] = p[0]; q[1] = p[1]; q[2] = p[2]; q[3] = 255; al[2 * x + y / 2] |= (uint8_t)((p[3] >> 4) << (y & 1 ? 4 : 0)); }
            rg_etc1::pack_etc1_block(out, (unsigned*)src, pp);
            if (f == 13) o.insert(o.end(), al, al + 8);
            for (int i = 7; i >= 0; --i) o.push_back(out[i]);
        }
        return o;
    }
    for (int ty = 0; ty < H; ty += 8) for (int tx = 0; tx < W; tx += 8) {
        const uint8_t* t[64]; for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) t[morton(x, y)] = px(tx + x, ty + y);
        for (int i = 0; i < 64; ++i) {
            const uint8_t* p = t[i];
            switch (f) {
                case 0: o.insert(o.end(), {p[3], p[2], p[1], p[0]}); break;
                case 1: o.insert(o.end(), {p[2], p[1], p[0]}); break;
                case 2: put<uint16_t>(o, (uint16_t)((p[0] >> 3) << 11 | (p[1] >> 3) << 6 | (p[2] >> 3) << 1 | p[3] >> 7)); break;
                case 3: put<uint16_t>(o, (uint16_t)((p[0] >> 3) << 11 | (p[1] >> 2) << 5 | p[2] >> 3)); break;
                case 4: put<uint16_t>(o, (uint16_t)((p[0] >> 4) << 12 | (p[1] >> 4) << 8 | (p[2] & 0xF0) | p[3] >> 4)); break;
                case 5: o.push_back(p[3]); o.push_back((uint8_t)luminance(p, 8)); break;
                case 6: o.push_back(p[1]); o.push_back(p[0]); break;
                case 7: o.push_back((uint8_t)luminance(p, 8)); break;
                case 8: o.push_back(p[3]); break;
                case 9: o.push_back((uint8_t)(luminance(p, 4) << 4 | p[3] >> 4)); break;
                case 10: case 11: { int v = f == 10 ? luminance(p, 4) : p[3] >> 4; if (i & 1) o.back() |= (uint8_t)(v << 4); else o.push_back((uint8_t)v); break; }
            }
        }
    }
    return o;
}
static Bytes unpack(const uint8_t* d, size_t n) {   // cabecera de compresión de tex3ds: 0 ninguna, 0x11 LZ11, 0x10 LZ10
    Bytes o; if (n < 4) return o;
    uint8_t type = d[0]; size_t size = d[1] | d[2] << 8 | (size_t)d[3] << 16; size_t p = 4;
    if (type & 0x80) { if (n < 8) return o; size |= (size_t)d[4] << 24; p = 8; type &= 0x7F; }
    if (size > 64u << 20) return o;
    if (type == 0) { o.assign(d + p, d + std::min(n, p + size)); o.resize(size); return o; }
    if (type != 0x11 && type != 0x10) return o;
    o.reserve(size);
    while (o.size() < size && p < n) {
        uint8_t fl = d[p++];
        for (int i = 0; i < 8 && o.size() < size && p < n; ++i, fl <<= 1) {
            if (!(fl & 0x80)) { o.push_back(d[p++]); continue; }
            if (p + 1 >= n) return o;
            size_t len, disp; uint8_t a = d[p];
            if (type == 0x10) { len = (a >> 4) + 3; disp = (size_t)((a & 15) << 8 | d[p + 1]) + 1; p += 2; }
            else if (a >> 4 == 0) { if (p + 2 >= n) return o; len = (size_t)(a << 4 | d[p + 1] >> 4) + 0x11; disp = (size_t)((d[p + 1] & 15) << 8 | d[p + 2]) + 1; p += 3; }
            else if (a >> 4 == 1) { if (p + 3 >= n) return o; len = (size_t)((a & 15) << 12 | d[p + 1] << 4 | d[p + 2] >> 4) + 0x111; disp = (size_t)((d[p + 2] & 15) << 8 | d[p + 3]) + 1; p += 4; }
            else { len = (a >> 4) + 1; disp = (size_t)((a & 15) << 8 | d[p + 1]) + 1; p += 2; }
            while (len-- && o.size() < size) o.push_back(disp <= o.size() ? o[o.size() - disp] : 0);
        }
    }
    return o;
}
bool decodeT3x(const Bytes& d, Image& m) {
    m = Image(); if (d.size() < 9) return false;
    int n = rd<uint16_t>(&d[0]), f = d[3] & 15, W = 8 << (d[2] & 7), H = 8 << (d[2] >> 3 & 7);
    if (f > 13 || W > 1024 || H > 1024) return false;
    size_t p = 5; int w = W, h = H, x0 = 0, y0 = 0; bool rot = false;
    if (n > 0) {
        if (d.size() < 21) return false;
        w = rd<uint16_t>(&d[5]); h = rd<uint16_t>(&d[7]); int l = rd<uint16_t>(&d[9]), t = rd<uint16_t>(&d[11]), b = rd<uint16_t>(&d[15]);
        rot = t < b; x0 = l * W / 1024; y0 = H - t * H / 1024; p += (size_t)n * 12;
    }
    if (n > 1) { w = W; h = H; x0 = y0 = 0; rot = false; }   // atlas: se muestra entero
    if (p + 4 > d.size() || w < 1 || h < 1 || w > 1024 || h > 1024) return false;
    Bytes t = unpack(&d[p], d.size() - p); size_t need = (size_t)W * H * kT3xBpp[f] / 8; if (t.size() < need) return false;
    Bytes full((size_t)W * H * 4);
    if (f >= 12) {
        size_t q = 0;
        for (int ty = 0; ty < H; ty += 8) for (int tx = 0; tx < W; tx += 8) for (int b = 0; b < 4; ++b) {
            uint8_t al[8]; memset(al, 255, 8); if (f == 13) { memcpy(al, &t[q], 8); q += 8; }
            uint8_t bl[8], px[64]; for (int i = 0; i < 8; ++i) bl[i] = t[q + 7 - i];
            q += 8;
            rg_etc1::unpack_etc1_block(bl, (unsigned*)px);
            for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) { uint8_t* o = &full[((size_t)(ty + (b >> 1) * 4 + y) * W + tx + (b & 1) * 4 + x) * 4]; memcpy(o, &px[y * 16 + x * 4], 3); int a = al[2 * x + y / 2] >> (y & 1 ? 4 : 0) & 15; o[3] = (uint8_t)(a * 17); }
        }
    } else for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        size_t i = (size_t)(y / 8 * (W / 8) + x / 8) * 64 + morton(x & 7, y & 7); uint8_t* o = &full[((size_t)y * W + x) * 4]; const uint8_t* s = &t[i * kT3xBpp[f] / 8];
        auto e5 = [](int v) { return (uint8_t)(v * 255 / 31); };
        switch (f) {
            case 0: o[0] = s[3]; o[1] = s[2]; o[2] = s[1]; o[3] = s[0]; break;
            case 1: o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = 255; break;
            case 2: { int v = rd<uint16_t>(s); o[0] = e5(v >> 11); o[1] = e5(v >> 6 & 31); o[2] = e5(v >> 1 & 31); o[3] = v & 1 ? 255 : 0; break; }
            case 3: { int v = rd<uint16_t>(s); o[0] = e5(v >> 11); o[1] = (uint8_t)((v >> 5 & 63) * 255 / 63); o[2] = e5(v & 31); o[3] = 255; break; }
            case 4: { int v = rd<uint16_t>(s); o[0] = (uint8_t)((v >> 12) * 17); o[1] = (uint8_t)((v >> 8 & 15) * 17); o[2] = (uint8_t)((v >> 4 & 15) * 17); o[3] = (uint8_t)((v & 15) * 17); break; }
            case 5: o[0] = o[1] = o[2] = s[1]; o[3] = s[0]; break;
            case 6: o[0] = s[1]; o[1] = s[0]; o[2] = 0; o[3] = 255; break;
            case 7: o[0] = o[1] = o[2] = s[0]; o[3] = 255; break;
            case 8: o[0] = o[1] = o[2] = 255; o[3] = s[0]; break;
            case 9: o[0] = o[1] = o[2] = (uint8_t)((s[0] >> 4) * 17); o[3] = (uint8_t)((s[0] & 15) * 17); break;
            default: { uint8_t v = (uint8_t)((t[i / 2] >> (i & 1 ? 4 : 0) & 15) * 17); if (f == 10) { o[0] = o[1] = o[2] = v; o[3] = 255; } else { o[0] = o[1] = o[2] = 255; o[3] = v; } }
        }
    }
    m.w = w; m.h = h; m.texW = W; m.texH = H; m.format = std::string("T3X ") + kT3xIds[f]; m.rgba.assign((size_t)w * h * 4, 0);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        int a = rot ? x0 + y : x0 + x, b = rot ? y0 + (w - 1 - x) : y0 + y;
        if (a >= 0 && b >= 0 && a < W && b < H) memcpy(&m.rgba[((size_t)y * w + x) * 4], &full[((size_t)b * W + a) * 4], 4);
    }
    return true;
}
Bytes encodeRawTex(const Image& m, int kind) {
    Bytes o; if (!m.ok() || m.w > 8192 || m.h > 8192) return o;
    int W = pot(m.w), H = pot(m.h), bpp = kind == 0 ? 4 : 2; const char* mg = kind == 0 ? "RWTX" : kind == 1 ? "RWT5" : "RWT4";
    o.insert(o.end(), mg, mg + 4); put<uint16_t>(o, (uint16_t)W); put<uint16_t>(o, (uint16_t)H); put<uint16_t>(o, (uint16_t)m.w); put<uint16_t>(o, (uint16_t)m.h);
    size_t base = o.size(); o.resize(base + (size_t)W * H * bpp);
    for (int y = 0; y < m.h; ++y) for (int x = 0; x < m.w; ++x) {
        const uint8_t* p = &m.rgba[((size_t)y * m.w + x) * 4]; uint8_t* q = &o[base + ((size_t)(y / 8 * (W / 8) + x / 8) * 64 + morton(x & 7, y & 7)) * bpp];
        if (kind == 0) { q[0] = p[3]; q[1] = p[2]; q[2] = p[1]; q[3] = p[0]; }
        else { int v = kind == 1 ? (p[0] >> 3) << 11 | (p[1] >> 2) << 5 | p[2] >> 3 : (p[0] >> 4) << 12 | (p[1] >> 4) << 8 | (p[2] & 0xF0) | p[3] >> 4; q[0] = (uint8_t)v; q[1] = (uint8_t)(v >> 8); }
    }
    return o;
}
bool decodeRawTex(const Bytes& d, Image& m) {
    m = Image(); if (d.size() < 12 || memcmp(d.data(), "RWT", 3) != 0) return false;
    char k = (char)d[3]; if (k != 'X' && k != '4' && k != '5') return false;
    int W = rd<uint16_t>(&d[4]), H = rd<uint16_t>(&d[6]), w = rd<uint16_t>(&d[8]), h = rd<uint16_t>(&d[10]), bpp = k == 'X' ? 4 : 2;
    if (!w || !h || w > W || h > H || (W & 7) || (H & 7) || W > 8192 || H > 8192) return false;
    m.w = w; m.h = h; m.texW = W; m.texH = H; m.format = std::string("RawTex RWT") + k; m.rgba.assign((size_t)w * h * 4, 0);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        size_t i = 12 + ((size_t)(y / 8 * (W / 8) + x / 8) * 64 + morton(x & 7, y & 7)) * bpp; if (i + bpp > d.size()) continue;
        const uint8_t* s = &d[i]; uint8_t* o = &m.rgba[((size_t)y * w + x) * 4];
        if (k == 'X') { o[0] = s[3]; o[1] = s[2]; o[2] = s[1]; o[3] = s[0]; }
        else { int v = s[0] | s[1] << 8; if (k == '4') { o[0] = (uint8_t)((v >> 12) * 17); o[1] = (uint8_t)((v >> 8 & 15) * 17); o[2] = (uint8_t)((v >> 4 & 15) * 17); o[3] = (uint8_t)((v & 15) * 17); } else { o[0] = (uint8_t)((v >> 11) * 255 / 31); o[1] = (uint8_t)((v >> 5 & 63) * 255 / 63); o[2] = (uint8_t)((v & 31) * 255 / 31); o[3] = 255; } }
    }
    return true;
}
static bool stbLoad(const Bytes& b, Image& m) {
    int c = 0; uint8_t* p = stbi_load_from_memory(b.data(), (int)b.size(), &m.w, &m.h, &c, 4); if (!p) { m = Image(); return false; }
    m.rgba.assign(p, p + (size_t)m.w * m.h * 4); m.texW = m.w; m.texH = m.h; stbi_image_free(p); return true;
}
bool loadImage(const std::string& path, Image& m) {
    m = Image(); std::string e = ext(path); Bytes b;
    if (e == ".t3x") return readFile(path, b) && decodeT3x(b, m);
    if (e == ".rawtex") return readFile(path, b) && decodeRawTex(b, m);
    if (e == ".snaky") {
        FILE* f = fopen(path.c_str(), "rb"); if (!f) return false;
        SnakyDecoderCore d; uint8_t h[32]; bool ok = false;
        if (fread(h, 1, 32, f) == 32 && d.parseHeader(h, 32) && d.header.width <= 4096 && d.header.height <= 4096) {
            uint8_t c[7];
            while (fread(c, 1, 4, f) == 4) {
                uint32_t n = c[1] | c[2] << 8 | c[3] << 16, raw = n;
                if (c[0] == 1 || c[0] == 2) {
                    if (d.header.isZlib) { if (fread(c + 4, 1, 3, f) != 3) break; raw = c[4] | c[5] << 8 | c[6] << 16; }
                    Bytes t(n + 4); if (fread(t.data(), 1, n, f) != n) break; ok = d.decodeVideoChunk(c[0], t.data(), n, raw); break;
                }
                if (fseek(f, (long)n, SEEK_CUR) != 0) break;
            }
        }
        fclose(f); if (!ok) return false;
        m.w = m.texW = d.header.width; m.h = m.texH = d.header.height; m.rgba = d.bgraBuffer; m.format = "SNAKY"; for (size_t i = 0; i < m.rgba.size(); i += 4) std::swap(m.rgba[i], m.rgba[i + 2]);
        return true;
    }
    if (!isVideoExt(e) && e != ".webp" && readFile(path, b) && stbLoad(b, m)) { m.format = e == ".png" ? "PNG" : e.empty() ? "" : e.substr(1); for (char& c : m.format) c = (char)toupper(c); return true; }
    if (!isImageExt(e) && !isVideoExt(e)) return false;
    Bytes out; std::vector<std::string> a = {plat::paths.ffmpeg, "-v", "error"};   // lo que stb no conoce
    if (isVideoExt(e)) a.insert(a.end(), {"-ss", "1"});
    a.insert(a.end(), {"-i", path, "-frames:v", "1", "-f", "image2pipe", "-c:v", "png", "-"});
    runProc(a, nullptr, &out);
    if (out.empty() && isVideoExt(e)) { a.erase(a.begin() + 3, a.begin() + 5); runProc(a, nullptr, &out); }
    if (out.empty() || !stbLoad(out, m)) return false;
    m.format = e.substr(1); return true;
}

// ---- audio --------------------------------------------------------------------
static const int kIdx[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
static const int kStep[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
struct Ima {
    int pred = 0, idx = 0;
    int16_t dec(int n) { int s = kStep[idx], d = s >> 3; if (n & 4) d += s; if (n & 2) d += s >> 1; if (n & 1) d += s >> 2; pred = std::clamp(n & 8 ? pred - d : pred + d, -32768, 32767); idx = std::clamp(idx + kIdx[n & 7], 0, 88); return (int16_t)pred; }
    int enc(int v) { int d = v - pred, s = kStep[idx], n = 0; if (d < 0) { n = 8; d = -d; } for (int m = 4; m; m >>= 1, s >>= 1) if (d >= s) { n |= m; d -= s; } dec(n); return n; }
};
static void imaEncode(const int16_t* s, size_t frames, int ch, Ima* st, Bytes& o) {   // pares de muestras; estéreo: byte L, byte R
    for (size_t i = 0; i + 1 < frames; i += 2) for (int c = 0; c < ch; ++c) { int a = st[c].enc(s[i * ch + c]), b = st[c].enc(s[(i + 1) * ch + c]); o.push_back((uint8_t)(a | b << 4)); }
}
Bytes encodeAdp(const Pcm& p) {
    Bytes o; o.insert(o.end(), {'S', 'A', 'D', 'P'}); put<uint32_t>(o, (uint32_t)p.rate); put<uint32_t>(o, (uint32_t)p.frames()); o.push_back((uint8_t)p.ch); o.resize(20);
    Ima st[2]; size_t n = p.frames(); imaEncode(p.s.data(), n, p.ch, st, o);
    if (n & 1) for (int c = 0; c < p.ch; ++c) o.push_back((uint8_t)st[c].enc(p.s[(n - 1) * p.ch + c]));
    return o;
}
bool decodeAdp(const Bytes& d, Pcm& o) {
    o = Pcm(); if (d.size() <= 20 || memcmp(d.data(), "SADP", 4) != 0) return false;
    o.rate = rd<int32_t>(&d[4]); o.ch = d[12]; if (o.rate <= 0 || o.ch < 1 || o.ch > 2) return false;
    Ima st[2]; size_t n = d.size() - 20; o.s.resize(n / o.ch * o.ch * 2);
    for (size_t i = 0; i + o.ch <= n; i += o.ch) for (int c = 0; c < o.ch; ++c) { uint8_t b = d[20 + i + c]; o.s[i * 2 + c] = st[c].dec(b & 15); o.s[i * 2 + o.ch + c] = st[c].dec(b >> 4); }
    return true;
}
bool loadAudio(const std::string& path, Pcm& o, int rate, int ch) {
    if (ext(path) == ".adp") { Bytes b; if (!readFile(path, b) || !decodeAdp(b, o)) return false; if ((rate && rate != o.rate) || (ch && ch != o.ch)) {
            std::string t = tempPath(".raw"); writeFile(t, o.s.data(), o.s.size() * 2); Bytes r; runProc({plat::paths.ffmpeg, "-v", "error", "-f", "s16le", "-ar", std::to_string(o.rate), "-ac", std::to_string(o.ch), "-i", t, "-ar", std::to_string(rate ? rate : o.rate), "-ac", std::to_string(ch ? ch : o.ch), "-f", "s16le", "-"}, nullptr, &r); remove(t.c_str());
            if (rate) o.rate = rate; if (ch) o.ch = ch; o.s.resize(r.size() / 2); memcpy(o.s.data(), r.data(), o.s.size() * 2); } return !o.s.empty(); }
    o.rate = rate ? rate : 44100; o.ch = ch ? ch : 2; Bytes r;
    if (runProc({plat::paths.ffmpeg, "-v", "error", "-i", path, "-vn", "-ar", std::to_string(o.rate), "-ac", std::to_string(o.ch), "-f", "s16le", "-"}, nullptr, &r) != 0 && r.empty()) return false;
    o.s.resize(r.size() / 2); memcpy(o.s.data(), r.data(), o.s.size() * 2); return !o.s.empty();
}

// ---- video --------------------------------------------------------------------
std::string scaleFilter(int w, int h, int mode, int fps) {
    std::string s = fmt("fps=%d,scale=%d:%d", fps, w, h);
    if (mode == 0) s += fmt(":force_original_aspect_ratio=decrease,pad=%d:%d:(ow-iw)/2:(oh-ih)/2", w, h);
    else if (mode == 1) s += fmt(":force_original_aspect_ratio=increase,crop=%d:%d", w, h);
    return s + ",setsar=1";
}
bool probe(const std::string& path, MediaInfo& o) {
    o = MediaInfo();
    if (ext(path) == ".snaky") { Bytes b(32); FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; bool ok = fread(b.data(), 1, 32, f) == 32 && !memcmp(b.data(), "SNKY", 4); fclose(f); if (!ok) return false;
        o.w = rd<uint16_t>(&b[6]); o.h = rd<uint16_t>(&b[8]); o.fps = b[10] ? b[10] : 24; o.duration = rd<uint32_t>(&b[12]) / o.fps; o.hasVideo = true; o.hasAudio = b[19] != 0; return true; }
    std::string log; Proc p; if (!p.start({plat::paths.ffmpeg, "-hide_banner", "-i", path}, false)) return false; p.wait(); log = p.tail;
    for (size_t i = 0; i < log.size();) {
        size_t e = log.find('\n', i); std::string l = log.substr(i, e == std::string::npos ? e : e - i); i = e == std::string::npos ? log.size() : e + 1; int h = 0, m = 0; double sec = 0; size_t d = l.find("Duration: ");
        if (d != std::string::npos && sscanf(l.c_str() + d, "Duration: %d:%d:%lf", &h, &m, &sec) == 3) o.duration = h * 3600 + m * 60 + sec;
        if (l.find("Stream #") == std::string::npos) continue; if (l.find("Audio:") != std::string::npos) o.hasAudio = true; size_t v = l.find("Video:"); if (v == std::string::npos || o.hasVideo) continue;
        for (size_t k = v; (k = l.find(", ", k)) != std::string::npos; k += 2) { int w = 0, y = 0; double f = 0; if (!o.w && sscanf(l.c_str() + k + 2, "%dx%d", &w, &y) == 2 && w > 0 && y > 0) { o.w = w; o.h = y; } size_t n = l.find(',', k + 2); std::string t = l.substr(k + 2, n == std::string::npos ? n : n - k - 2); if (sscanf(t.c_str(), "%lf", &f) == 1 && t.find(" fps") != std::string::npos) o.fps = f; }
        o.hasVideo = o.w > 0;
    }
    return o.hasVideo || o.hasAudio;
}
// Diferencias entre dos cuadros como tiras "saltar n / copiar n"; los huecos de menos de `gap` se copian.
static void rleDelta(const uint8_t* prev, const uint8_t* cur, size_t n, size_t unit, size_t gap, bool pack444, Bytes& o) {
    auto same = [&](size_t i) { return prev ? !memcmp(prev + i * unit, cur + i * unit, unit) : [&] { for (size_t k = 0; k < unit; ++k) if (cur[i * unit + k]) return false; return true; }(); };
    size_t i = 0;
    auto put16 = [&](uint8_t op, size_t c) { o.push_back(op); o.push_back((uint8_t)c); o.push_back((uint8_t)(c >> 8)); };
    while (i < n) {
        size_t a = i; while (i < n && same(i)) i++;
        for (size_t c = i - a; c;) { size_t k = std::min<size_t>(c, 65535); put16(1, k); c -= k; }
        if (i >= n) break;
        size_t b = i, end = i;
        while (i < n) { if (!same(i)) { end = ++i; continue; } size_t g = i; while (i < n && same(i) && i - g < gap) i++; if (i - g >= gap || i >= n) break; }
        i = end;
        while (b < end) {
            size_t k = std::min<size_t>(end - b, pack444 ? 65534 : 65535); put16(2, k);
            if (!pack444) o.insert(o.end(), cur + b * unit, cur + (b + k) * unit);
            else for (size_t q = 0; q < k; q += 2) {
                int p = rd<uint16_t>(cur + (b + q) * 2);
                if (q + 1 < k) { int r = rd<uint16_t>(cur + (b + q + 1) * 2); o.insert(o.end(), {(uint8_t)(p >> 4), (uint8_t)((p & 15) << 4 | r >> 8), (uint8_t)r}); }
                else o.insert(o.end(), {(uint8_t)(p >> 4), (uint8_t)((p & 15) << 4)});
            }
            b += k;
        }
    }
}
bool convertToSnaky(const std::string& in, const std::string& out, const SnakyOpts& op, std::string& err, const Progress& prog) {
    MediaInfo mi; probe(in, mi);
    if (!mi.hasVideo) { err = "No video track found."; return false; }
    int ch = 2; Pcm a; bool audio = op.audio && mi.hasAudio && loadAudio(in, a, op.audioRate, ch);
    int W = op.w & ~1, H = op.h & ~1, F = std::clamp(op.fps, 1, 60);
    Proc p; std::string pf = op.format == 3 ? "yuvj420p" : "rgb24";
    if (!p.start({plat::paths.ffmpeg, "-v", "error", "-i", in, "-an", "-sn", "-vf", scaleFilter(W, H, op.scale, F), "-pix_fmt", pf, "-f", "rawvideo", "-"}, true)) { err = "Could not start ffmpeg."; return false; }
    std::string tmp = out + ".tmp~"; FILE* f = fopen(tmp.c_str(), "wb"); if (!f) { err = "Could not write the output file."; return false; }
    size_t px = (size_t)W * H, raw = op.format == 3 ? px * 3 / 2 : px * 3, unit = op.format == 3 ? 1 : op.format == 2 ? 3 : 2, n = op.format == 3 ? raw : px;
    Bytes h; h.insert(h.end(), {'S', 'N', 'K', 'Y'}); put<uint16_t>(h, 0x100); put<uint16_t>(h, (uint16_t)W); put<uint16_t>(h, (uint16_t)H); h.push_back((uint8_t)F); h.push_back((uint8_t)op.format); put<uint32_t>(h, 0); put<uint16_t>(h, (uint16_t)(audio ? op.audioRate : 0)); h.push_back((uint8_t)(audio ? ch : 0)); h.push_back(audio ? 2 : 0); h.resize(32);
    bool ok = fwrite(h.data(), 1, 32, f) == 32; Ima st[2]; uint32_t frame = 0; size_t apos = 0; Bytes buf(raw), cur(n * unit), prev, o; bool cancel = false;
    auto chunk = [&](uint8_t t, const Bytes& b) { uint8_t c[4] = {t, (uint8_t)b.size(), (uint8_t)(b.size() >> 8), (uint8_t)(b.size() >> 16)}; ok = ok && fwrite(c, 1, 4, f) == 4 && fwrite(b.data(), 1, b.size(), f) == b.size(); };
    while (ok && p.read(buf.data(), raw) == (long)raw) {
        if (audio) {
            size_t end = std::min(a.frames(), (size_t)((uint64_t)(frame + 1) * op.audioRate / F)) & ~(size_t)1;
            if (end > apos) { o.clear(); imaEncode(&a.s[apos * ch], end - apos, ch, st, o); apos = end; chunk(3, o); }
        }
        if (op.format == 3) cur.swap(buf); else for (size_t i = 0; i < px; ++i) { const uint8_t* s = &buf[i * 3]; if (op.format == 2) { cur[i * 3] = s[2]; cur[i * 3 + 1] = s[1]; cur[i * 3 + 2] = s[0]; } else { int v = op.format == 1 ? (s[0] >> 4) << 8 | (s[1] >> 4) << 4 | s[2] >> 4 : (s[0] >> 3) << 11 | (s[1] >> 2) << 5 | s[2] >> 3; cur[i * 2] = (uint8_t)v; cur[i * 2 + 1] = (uint8_t)(v >> 8); } }
        bool key = frame % 30 == 0; o.clear();
        // En YUV, una diferencia de hasta 3 no se nota y ahorra mucho: el original también la ignora.
        if (!key && op.format == 3) for (size_t i = 0; i < n; ++i) if (std::abs((int)prev[i] - (int)cur[i]) <= 3) cur[i] = prev[i];
        rleDelta(key ? nullptr : prev.data(), cur.data(), n, unit, op.format == 3 ? 4 : 2, op.format == 1, o);
        o.push_back(0); chunk(key ? 1 : 2, o); prev = cur; frame++; if (op.format == 3) buf.resize(raw);
        if (prog && frame % 8 == 0 && !prog(mi.duration > 0 ? (float)std::min(1.0, frame / (mi.duration * F)) : 0)) { cancel = true; break; }
    }
    if (cancel) p.kill();
    int rc = cancel ? -1 : p.wait();
    if (ok) { fseek(f, 12, SEEK_SET); ok = fwrite(&frame, 4, 1, f) == 1; }
    ok = fclose(f) == 0 && ok && frame > 0 && !cancel && rc == 0;
    if (!ok) { err = cancel ? "Cancelled." : p.tail.empty() ? "Conversion failed." : p.tail; remove(tmp.c_str()); return false; }
    return rename(tmp.c_str(), out.c_str()) == 0;
}
bool convertToMp4(const std::string& in, const std::string& out, const SnakyOpts& o, std::string& err) {
    std::string t = dirOf(out) + "/.tmp_" + fname(out);
    std::vector<std::string> a = {plat::paths.ffmpeg, "-y", "-v", "error", "-i", in, "-vf", scaleFilter(o.w, o.h, o.scale, o.fps)};
    if (o.audio) a.insert(a.end(), {"-c:a", "libvorbis", "-ar", std::to_string(o.audioRate), "-ac", "2", "-q:a", "3"}); else a.push_back("-an");
    a.insert(a.end(), {"-c:v", "mjpeg", "-q:v", "5", "-pix_fmt", "yuvj420p", "-strict", "-2", "-movflags", "+faststart", t});
    if (runProc(a, &err) != 0 || fileSize(t) == 0) { remove(t.c_str()); if (err.empty()) err = "ffmpeg failed."; return false; }
    return rename(t.c_str(), out.c_str()) == 0;
}
bool snakyToMp4(const std::string& in, const std::string& out, std::string& err) {
    Bytes b; SnakyDecoderCore d; if (!readFile(in, b) || !d.parseHeader(b.data(), b.size())) { err = "Not a valid .snaky file."; return false; }
    std::string v = tempPath(".rgb"), w = tempPath(".pcm"), t = dirOf(out) + "/.tmp_" + fname(out); FILE* fv = fopen(v.c_str(), "wb"); FILE* fw = fopen(w.c_str(), "wb"); bool any = false; std::vector<int16_t> pcm; bool ok = fv && fw;
    for (size_t p = 32; ok && p + 4 <= b.size();) {
        uint8_t ty = b[p]; uint32_t n = b[p + 1] | b[p + 2] << 8 | b[p + 3] << 16, raw = n; p += 4; if ((ty == 1 || ty == 2) && d.header.isZlib) { if (p + 3 > b.size()) break; raw = b[p] | b[p + 1] << 8 | b[p + 2] << 16; p += 3; }
        if (p + n > b.size()) break;
        if (ty == 1 || ty == 2) { d.decodeVideoChunk(ty, &b[p], n, raw); ok = fwrite(d.bgraBuffer.data(), 1, d.bgraBuffer.size(), fv) == d.bgraBuffer.size(); }
        else if (ty == 3 && n > 1 && d.decodeAudioChunk(&b[p], n & ~1u, pcm)) { fwrite(pcm.data(), 2, pcm.size(), fw); any = true; }
        p += n;
    }
    if (fv) fclose(fv); if (fw) fclose(fw);
    std::vector<std::string> a = {plat::paths.ffmpeg, "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "bgra", "-s", fmt("%dx%d", d.header.width, d.header.height), "-r", std::to_string(d.header.fps), "-i", v};
    if (any) a.insert(a.end(), {"-f", "s16le", "-ar", std::to_string(d.header.audioRate), "-ac", std::to_string(d.header.channels), "-i", w});
    a.insert(a.end(), {"-c:v", "libx264", "-profile:v", "baseline", "-level", "3.1", "-vf", "format=yuv420p", "-pix_fmt", "yuv420p", "-crf", "18"}); if (any) a.insert(a.end(), {"-c:a", "aac", "-b:a", "128k"}); a.push_back(t);
    ok = ok && runProc(a, &err) == 0; remove(v.c_str()); remove(w.c_str()); if (!ok) { remove(t.c_str()); if (err.empty()) err = "ffmpeg failed."; return false; }
    return rename(t.c_str(), out.c_str()) == 0;
}

// ---- atlas de Sparrow ------------------------------------------------------------
static std::string xmlUn(std::string s) { static const char* t[][2] = {{"&quot;", "\""}, {"&lt;", "<"}, {"&gt;", ">"}, {"&apos;", "'"}, {"&amp;", "&"}}; for (auto& r : t) for (size_t p = 0; (p = s.find(r[0], p)) != std::string::npos; ++p) s.replace(p, strlen(r[0]), r[1]); return s; }
static std::string xmlEsc(const std::string& s) { std::string o; for (char c : s) o += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : c == '"' ? "&quot;" : std::string(1, c); return o; }
bool loadAtlas(const std::string& path, Atlas& o) {
    o = Atlas(); std::string s; if (!readText(path, s)) return false;
    for (size_t p = 0; (p = s.find('<', p)) != std::string::npos;) {
        size_t e = s.find('>', p); if (e == std::string::npos) break;
        std::string t = s.substr(p, e - p); p = e + 1; bool root = t.compare(0, 13, "<TextureAtlas") == 0; if (!root && t.compare(0, 11, "<SubTexture") != 0) continue;
        std::map<std::string, std::string> a;
        for (size_t i = t.find_first_of(" \t\r\n"); i != std::string::npos && i < t.size();) { size_t k = t.find_first_not_of(" \t\r\n", i), q = k == std::string::npos ? k : t.find('=', k); if (q == std::string::npos) break; size_t v = t.find_first_of("\"'", q); if (v == std::string::npos) break; size_t z = t.find(t[v], v + 1); if (z == std::string::npos) break; a[trim(t.substr(k, q - k))] = xmlUn(t.substr(v + 1, z - v - 1)); i = z + 1; }
        auto I = [&](const char* k) { auto it = a.find(k); return it == a.end() ? 0 : (int)std::lround(atof(it->second.c_str())); };
        if (root) { o.image = a["imagePath"]; o.w = I("width"); o.h = I("height"); continue; }
        XmlFrame f; f.name = a["name"]; f.x = I("x"); f.y = I("y"); f.w = I("width"); f.h = I("height"); f.fx = I("frameX"); f.fy = I("frameY"); f.fw = I("frameWidth"); f.fh = I("frameHeight"); f.rotated = a["rotated"] == "true" || a["rotated"] == "1"; f.trim = a.count("frameWidth") || a.count("frameX");
        o.frames.push_back(f);
    }
    return !o.frames.empty() || !o.image.empty();
}
bool saveAtlas(const std::string& path, const Atlas& a) {
    std::string s = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<TextureAtlas imagePath=\"" + xmlEsc(a.image) + "\"" + (a.w ? fmt(" width=\"%d\" height=\"%d\"", a.w, a.h) : "") + ">\n";
    for (auto& f : a.frames) { s += "\t<SubTexture name=\"" + xmlEsc(f.name) + "\"" + fmt(" x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\"", f.x, f.y, f.w, f.h); if (f.trim) s += fmt(" frameX=\"%d\" frameY=\"%d\" frameWidth=\"%d\" frameHeight=\"%d\"", f.fx, f.fy, f.fw, f.fh); if (f.rotated) s += " rotated=\"true\""; s += "/>\n"; }
    return writeText(path, s + "</TextureAtlas>\n");
}
std::string animPrefix(const std::string& n) { size_t e = n.size(); while (e > 0 && isdigit((unsigned char)n[e - 1])) e--; if (n.size() - e > 4) e = n.size() - 4; std::string p = n.substr(0, e); size_t i = p.find(" instancia "); if (i != std::string::npos) p = p.substr(0, i); while (!p.empty() && p.back() == ' ') p.pop_back(); return p.empty() ? n : p; }
std::vector<std::string> atlasPrefixes(const Atlas& a) { std::vector<std::string> o; std::set<std::string> seen; for (auto& f : a.frames) { std::string p = animPrefix(f.name); if (seen.insert(p).second) o.push_back(p); } return o; }
