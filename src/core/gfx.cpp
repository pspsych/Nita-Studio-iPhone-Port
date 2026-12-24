#include "gfx.h"
#include "platform.h"
#include "gl.h"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

static int maxTexture() { static GLint m = 0; if (!m) { glGetIntegerv(GL_MAX_TEXTURE_SIZE, &m); if (m < 1024) m = 2048; } return m; }
void uploadTex(Tex& t, const Image& src, int maxSize) {
    if (!src.ok()) { t.failed = true; return; }
    int lim = maxSize ? std::min(maxSize, maxTexture()) : maxTexture(); const Image* im = &src; Image small;
    if (src.w > lim || src.h > lim) { float k = std::min((float)lim / src.w, (float)lim / src.h); small = resizeImage(src, std::max(1, (int)(src.w * k)), std::max(1, (int)(src.h * k))); im = &small; }
    if (!t.id) glGenTextures(1, &t.id);
    GLint last = 0; glGetIntegerv(GL_TEXTURE_BINDING_2D, &last); glBindTexture(GL_TEXTURE_2D, t.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im->w, im->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, im->rgba.data()); glBindTexture(GL_TEXTURE_2D, (GLuint)last);
    t.w = src.w; t.h = src.h; t.format = src.format; t.failed = false; t.bytes = (size_t)im->w * im->h * 4;
}
void updateTex(Tex& t, const uint8_t* p, int w, int h) {
    GLint last = 0; glGetIntegerv(GL_TEXTURE_BINDING_2D, &last);
    if (!t.id || t.w != w || t.h != h) { Image m; m.w = w; m.h = h; m.rgba.assign(p, p + (size_t)w * h * 4); uploadTex(t, m); return; }
    glBindTexture(GL_TEXTURE_2D, t.id); glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p); glBindTexture(GL_TEXTURE_2D, (GLuint)last);
}
void freeTex(Tex& t) { if (t.id) glDeleteTextures(1, &t.id); t = Tex(); }

namespace texcache {
struct Job { std::string key, path; bool thumb; };
struct Done { std::string key; Image img; int w, h; };
static std::map<std::string, std::unique_ptr<Tex>> map_;
static std::deque<Job> jobs_; static std::deque<Done> done_; static std::set<std::string> pending_;
static std::mutex mx_; static std::condition_variable cv_; static int frame_ = 0, running_ = 0;
static void worker() {
    for (;;) {
        Job j; { std::unique_lock<std::mutex> l(mx_); cv_.wait(l, [] { return !jobs_.empty(); }); j = jobs_.back(); jobs_.pop_back(); running_++; }   // lo último pedido, primero
        Done d; d.key = j.key; loadImage(j.path, d.img); d.w = d.img.w; d.h = d.img.h;
        if (j.thumb && d.img.ok() && std::max(d.w, d.h) > 256) { float k = 256.0f / std::max(d.w, d.h); d.img = resizeImage(d.img, std::max(1, (int)(d.w * k)), std::max(1, (int)(d.h * k))); }
        std::lock_guard<std::mutex> l(mx_); done_.push_back(std::move(d)); running_--;
    }
}
Tex* get(const std::string& path, bool thumb) {
    static bool started = [] { for (int i = 0; i < 2; ++i) std::thread(worker).detach(); return true; }(); (void)started;
    std::string key = thumb ? "t:" + path : path; auto& p = map_[key];
    if (!p) { p.reset(new Tex); p->stamp = mtime(path); std::lock_guard<std::mutex> l(mx_); if (pending_.insert(key).second) { jobs_.push_back({key, path, thumb}); cv_.notify_one(); } }
    else if ((frame_ + (int)(path.size() * 7)) % 90 == 0 && (p->ok() || p->failed)) { int64_t m = mtime(path); if (m != p->stamp) { p->stamp = m; std::lock_guard<std::mutex> l(mx_); if (pending_.insert(key).second) { jobs_.push_back({key, path, thumb}); cv_.notify_one(); } } }
    p->lastUsed = frame_; return p.get();
}
Tex* getNow(const std::string& path) { auto& p = map_[path]; if (!p) p.reset(new Tex); if (!p->ok() && !p->failed) { Image m; loadImage(path, m); uploadTex(*p, m); p->stamp = mtime(path); } p->lastUsed = frame_; return p.get(); }
void drop(const std::string& path) { for (auto k : {path, "t:" + path}) { auto i = map_.find(k); if (i != map_.end()) i->second->stamp = -1; } for (auto k : {path, "t:" + path}) { auto i = map_.find(k); if (i == map_.end()) continue; std::lock_guard<std::mutex> l(mx_); if (pending_.insert(k).second) { jobs_.push_back({k, path, k != path}); cv_.notify_one(); } i->second->stamp = mtime(path); } }
void clear() { for (auto& p : map_) if (p.second->id) glDeleteTextures(1, &p.second->id); map_.clear(); std::lock_guard<std::mutex> l(mx_); jobs_.clear(); pending_.clear(); }
void contextLost() { for (auto& p : map_) p.second->id = 0; map_.clear(); std::lock_guard<std::mutex> l(mx_); jobs_.clear(); pending_.clear(); }
void update() {
    frame_++; double t0 = now();
    while (now() - t0 < 0.006) {
        Done d; { std::lock_guard<std::mutex> l(mx_); if (done_.empty()) break; d = std::move(done_.front()); done_.pop_front(); pending_.erase(d.key); }
        auto i = map_.find(d.key); if (i == map_.end()) continue;
        uploadTex(*i->second, d.img); if (d.img.ok()) { i->second->w = d.w; i->second->h = d.h; }
    }
    if (frame_ % 120 == 0) {   // tope de memoria: suelta lo que lleva más tiempo sin verse
        size_t total = 0; std::vector<std::pair<int, std::string>> v; for (auto& p : map_) { total += p.second->bytes; v.push_back({p.second->lastUsed, p.first}); }
        std::sort(v.begin(), v.end()); for (auto& p : v) { if (total < (size_t)192 << 20 || frame_ - p.first < 240) break; auto i = map_.find(p.second); total -= i->second->bytes; freeTex(*i->second); map_.erase(i); }
    }
}
bool busy() { std::lock_guard<std::mutex> l(mx_); return !jobs_.empty() || !done_.empty() || running_ > 0; }
}

Affine mul(const Affine& p, const Affine& c) { Affine r; r.a = c.a * p.a + c.b * p.c; r.b = c.a * p.b + c.b * p.d; r.c = c.c * p.a + c.d * p.c; r.d = c.c * p.b + c.d * p.d; r.tx = c.tx * p.a + c.ty * p.c + p.tx; r.ty = c.tx * p.b + c.ty * p.d + p.ty; return r; }

Tex* Sheet::tex() const { static Tex none; return imagePath.empty() ? &none : texcache::get(imagePath); }
static bool prefixMatch(const std::string& n, const std::string& p) {   // misma regla que el motor
    if (n.compare(0, p.size(), p) != 0) return false;
    if (n.size() == p.size()) return true;
    size_t i = n.find_first_not_of(" \t", p.size()); return i != std::string::npos && (isdigit((unsigned char)n[i]) || n.compare(i, 9, "instancia") == 0);
}
std::vector<int> Sheet::frames(const std::string& prefix, const std::vector<int>& idx) const {
    std::vector<int> all, o;
    if (isSpritemap) {
        int start = 0, n = 0; for (auto& a : sm.animations) if (a.name == prefix) { start = a.startFrame; n = a.duration; if (!a.symbolName.empty() && sm.symbols.count(a.symbolName)) { start = 0; n = sm.symbols.at(a.symbolName).duration(); if (a.duration > 0 && a.symbolName == sm.rootSymbolName) { start = a.startFrame; n = a.duration; } } break; }
        if (!n) { auto it = sm.symbols.find(prefix); if (it != sm.symbols.end()) n = it->second.duration(); }
        for (int i = 0; i < n; ++i) all.push_back(start + i);
    } else for (size_t i = 0; i < atlas.frames.size(); ++i) if (prefixMatch(atlas.frames[i].name, prefix)) all.push_back((int)i);
    if (idx.empty()) return all;
    for (int i : idx) if (i >= 0 && i < (int)all.size()) o.push_back(all[(size_t)i]);
    return o;
}
ImVec2 Sheet::frameSize(const std::string& prefix, int f) const {
    if (isSpritemap) return sm.hasVisualBounds ? ImVec2(sm.maxX - sm.minX, sm.maxY - sm.minY) : ImVec2(sm.canvasW, sm.canvasH);
    if (!hasAtlas || atlas.frames.empty()) { Tex* t = tex(); return ImVec2((float)t->w, (float)t->h); }
    const XmlFrame& x = atlas.frames[(size_t)std::clamp(f, 0, (int)atlas.frames.size() - 1)]; float w = (float)(x.rotated ? x.h : x.w), h = (float)(x.rotated ? x.w : x.h);
    return ImVec2(x.fw ? (float)x.fw : w, x.fh ? (float)x.fh : h);
}
static void quad(ImDrawList* dl, Tex* t, const Affine& m, float x, float y, float w, float h, float u0, float v0, float u1, float v1, bool rot, ImU32 col) {
    ImVec2 p[4] = {m.map(x, y), m.map(x + w, y), m.map(x + w, y + h), m.map(x, y + h)};
    if (!rot) dl->AddImageQuad(t->ref(), p[0], p[1], p[2], p[3], ImVec2(u0, v0), ImVec2(u1, v0), ImVec2(u1, v1), ImVec2(u0, v1), col);
    else dl->AddImageQuad(t->ref(), p[0], p[1], p[2], p[3], ImVec2(u1, v0), ImVec2(u1, v1), ImVec2(u0, v1), ImVec2(u0, v0), col);   // guardado girado 90° a la derecha
}
static ImU32 fade(ImU32 c, float a) { int k = (int)((c >> IM_COL32_A_SHIFT & 255) * std::clamp(a, 0.0f, 1.0f)); return (c & ~IM_COL32_A_MASK) | (ImU32)k << IM_COL32_A_SHIFT; }
static void drawSymbol(const Sheet& s, ImDrawList* dl, Tex* t, const std::string& name, int lf, const Affine& m, ImU32 col, float alpha, int depth) {
    if (depth > 8 || alpha < 0.002f) return; auto it = s.sm.symbols.find(name); if (it == s.sm.symbols.end()) return; const SpritemapSymbol& sym = it->second; int dur = sym.duration(); if (dur <= 0) return; int fr = lf % dur;
    for (int li = (int)sym.layers.size() - 1; li >= 0; --li) {
        if (sym.layers[(size_t)li].layerType == "Clp") continue;
        const SpritemapKeyframe* kf = sym.getKeyframe(li, fr); if (!kf) continue;
        for (auto& e : kf->elements) {
            if (e.isAtlasSprite) {
                auto p = s.sm.atlas.find(e.asi.pieceName); if (p == s.sm.atlas.end()) continue; const SpritemapPiece& q = p->second; Affine k; k.a = e.asi.mx.a; k.b = e.asi.mx.b; k.c = e.asi.mx.c; k.d = e.asi.mx.d; k.tx = e.asi.mx.tx; k.ty = e.asi.mx.ty;
                float W = (float)std::max(t->w, 1), H = (float)std::max(t->h, 1); quad(dl, t, mul(m, k), 0, 0, (float)(q.rotated ? q.h : q.w), (float)(q.rotated ? q.w : q.h), q.x / W, q.y / H, (q.x + q.w) / W, (q.y + q.h) / H, q.rotated, fade(col, alpha * e.asi.alpha));
            } else {
                auto c = s.sm.symbols.find(e.si.symbolName); if (c == s.sm.symbols.end()) continue; int n = c->second.duration(); if (n <= 0) continue; int el = std::max(0, lf - kf->index), cf = e.si.loopType == "SF" ? e.si.firstFrame : e.si.loopType == "PO" ? std::min(e.si.firstFrame + el, n - 1) : (e.si.firstFrame + el) % n;
                Affine k; k.a = e.si.mx.a; k.b = e.si.mx.b; k.c = e.si.mx.c; k.d = e.si.mx.d; k.tx = e.si.mx.tx; k.ty = e.si.mx.ty; drawSymbol(s, dl, t, e.si.symbolName, cf, mul(m, k), col, alpha * e.si.alpha, depth + 1);
            }
        }
    }
}
void Sheet::draw(ImDrawList* dl, const std::string& prefix, const std::vector<int>& fr, int i, const Affine& m, ImU32 col, bool smooth) const {
    Tex* t = tex(); if (!t->ok()) return;
    auto& pio = ImGui::GetPlatformIO(); if (!smooth) dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
    if (isSpritemap) {
        std::string sym = prefix; for (auto& a : sm.animations) if (a.name == prefix) { sym = a.symbolName.empty() ? sm.rootSymbolName : a.symbolName; break; }
        Affine o; if (sm.hasVisualBounds) { o.tx = -sm.minX; o.ty = -sm.minY; } drawSymbol(*this, dl, t, sym, fr.empty() ? 0 : fr[(size_t)i % fr.size()], mul(m, o), col, 1, 0);
    } else if (!hasAtlas) quad(dl, t, m, 0, 0, (float)t->w, (float)t->h, 0, 0, 1, 1, false, col);
    else if (!fr.empty()) {
        const XmlFrame& f = atlas.frames[(size_t)fr[(size_t)i % fr.size()]]; float W = (float)std::max(atlas.w ? atlas.w : t->w, 1), H = (float)std::max(atlas.h ? atlas.h : t->h, 1);
        quad(dl, t, m, (float)-f.fx, (float)-f.fy, (float)(f.rotated ? f.h : f.w), (float)(f.rotated ? f.w : f.h), f.x / W, f.y / H, (f.x + f.w) / W, (f.y + f.h) / H, f.rotated, col);
    }
    if (!smooth) dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
}
static std::string symbolOf(const SpritemapData& sm, const std::string& p) { for (auto& a : sm.animations) if (a.name == p) return a.symbolName.empty() ? sm.rootSymbolName : a.symbolName; return p; }
void Sheet::drawActor(ImDrawList* dl, const std::string& prefix, const std::vector<int>& fr, int i, ImVec2 pos, float z, bool flip, float sx, float sy, ImVec2 off, ImU32 col, bool smooth) const {
    Tex* t = tex(); if (!t->ok()) return; auto& pio = ImGui::GetPlatformIO(); if (!smooth) dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
    if (isSpritemap) {
        float k = std::min(sm.canvasW > 0 ? 400 / sm.canvasW : 1.0f, sm.canvasH > 0 ? 240 / sm.canvasH : 1.0f), X = sx * k * z * (flip ? -1 : 1), Y = sy * k * z;
        Affine m; m.a = X; m.d = Y; m.tx = -sm.canvasW * 0.5f * X + pos.x + (flip ? off.x : -off.x) * sx * z; m.ty = -sm.canvasH * 0.5f * Y + pos.y - off.y * sy * z;
        drawSymbol(*this, dl, t, symbolOf(sm, prefix), fr.empty() ? 0 : fr[(size_t)i % fr.size()], m, col, 1, 0);
    } else {
        ImVec2 fs = frameSize(prefix, fr.empty() ? 0 : fr[(size_t)i % fr.size()]); Affine m; m.a = sx * z * (flip ? -1 : 1); m.d = sy * z;
        m.tx = pos.x + fs.x * 0.5f * (1 - sx) * z - off.x * z + (flip ? fs.x * sx * z : 0); m.ty = pos.y + fs.y * 0.5f * (1 - sy) * z - off.y * z; draw(dl, prefix, fr, i, m, col, true);
    }
    if (!smooth) dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
}
bool Sheet::actorBounds(const std::string& prefix, const std::vector<int>& fr, int i, ImVec2 pos, float z, bool, float sx, float sy, ImVec2 off, ImVec2& a, ImVec2& b) const {
    if (isSpritemap) { if (!sm.hasVisualBounds) return false; float k = std::min(400 / std::max(sm.canvasW, 1.0f), 240 / std::max(sm.canvasH, 1.0f)) * z, w = (sm.maxX - sm.minX) * k * sx * 0.5f, h = (sm.maxY - sm.minY) * k * sy * 0.5f; ImVec2 c(pos.x - off.x * sx * z, pos.y - off.y * sy * z); a = ImVec2(c.x - w, c.y - h); b = ImVec2(c.x + w, c.y + h); return true; }
    ImVec2 fs = frameSize(prefix, fr.empty() ? 0 : fr[(size_t)i % fr.size()]); a = ImVec2(pos.x + fs.x * 0.5f * (1 - sx) * z - off.x * z, pos.y + fs.y * 0.5f * (1 - sy) * z - off.y * z); b = ImVec2(a.x + fs.x * sx * z, a.y + fs.y * sy * z); return fs.x > 0;
}
std::shared_ptr<Sheet> loadSheet(const std::string& image, const std::string& xml, const std::string& folder) {
    auto s = std::make_shared<Sheet>(); s->imagePath = image; s->xmlPath = xml; s->folder = folder; s->stamp = mtime(xml.empty() ? folder + "/Animation.json" : xml);
    if (!folder.empty()) { s->isSpritemap = SpritemapParser::parse(folder + "/spritemap1.json", folder + "/Animation.json", s->sm); std::set<std::string> seen; for (auto& a : s->sm.animations) if (seen.insert(a.name).second) s->prefixes.push_back(a.name); if (s->prefixes.empty()) for (auto& a : s->sm.symbols) s->prefixes.push_back(a.first); }
    else if (!xml.empty() && loadAtlas(xml, s->atlas)) { s->hasAtlas = !s->atlas.frames.empty(); s->prefixes = atlasPrefixes(s->atlas); }
    return s;
}
