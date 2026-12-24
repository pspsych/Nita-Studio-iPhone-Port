#include "app.h"
#include <algorithm>
#include <atomic>
#include <sys/stat.h>
#include <thread>

// ---- ajustes --------------------------------------------------------------------
const std::vector<ThemePreset>& builtinThemes() { static const std::vector<ThemePreset> t = {
#include "themes.inc"
    }; return t; }
void resetTheme(Theme& t) { t = builtinThemes()[0].t; }
std::string configDir() { return join(plat::paths.root, ".nitastudio"); }
static std::string settingsPath() { return configDir() + "/nitas_studio_settings.json"; }
static std::string projectsPath() { return configDir() + "/nitas_studio_projects.json"; }
struct ThemeKey { const char* key; float (Theme::*m)[3]; };
static const ThemeKey kTheme[12] = {{"accent", &Theme::accent}, {"secondary", &Theme::secondary}, {"danger", &Theme::danger}, {"panel", &Theme::panel}, {"header", &Theme::header}, {"title", &Theme::title}, {"border", &Theme::border}, {"inputBg", &Theme::inputBg}, {"scrollbar", &Theme::scrollbar}, {"grid", &Theme::grid}, {"text", &Theme::text}, {"icon", &Theme::icon}};
static float num(const json& j, float d) { return j.is_number() ? j.get<float>() : d; }
static float num(const json& j, const char* k, float d) { return j.is_object() && j.contains(k) ? num(j[k], d) : d; }
static bool boo(const json& j, const char* k, bool d) { return j.is_object() && j.contains(k) && j[k].is_boolean() ? j[k].get<bool>() : d; }
static std::string str(const json& j, const char* k, const std::string& d = "") { return j.is_object() && j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : d; }
static void rgb(const json& j, float* c) { if (j.is_array() && j.size() >= 3) for (size_t i = 0; i < 3; ++i) c[i] = std::clamp(num(j[i], c[i]), 0.0f, 1.0f); }
static std::string capKey(const char* k) { std::string s = std::string("ideTheme") + k; s[8] = (char)toupper(s[8]); return s; }
void loadSettings() {
    Settings& s = app.set; s = Settings(); resetTheme(s.theme); json j; if (!loadJson(settingsPath(), j)) return;
    s.bgPath = unpackPath(str(j, "ideBgImagePath")); s.bgOpacity = num(j, "ideBgOpacity", 0.45f); s.bgFit = (int)num(j, "ideBgFitMode", 0); s.blur = boo(j, "ideEnableBlur", true); s.uiScale = std::clamp(num(j, "ideUiScale", 1), 0.6f, 2.0f); for (auto& k : kTheme) if (j.contains(capKey(k.key))) rgb(j[capKey(k.key)], s.theme.*k.m);
    if (j.contains("ideThemePresets") && j["ideThemePresets"].is_array()) for (auto& p : j["ideThemePresets"]) { ThemePreset t; resetTheme(t.t); t.name = str(p, "name", "Preset"); for (auto& k : kTheme) if (p.contains(k.key)) rgb(p[k.key], t.t.*k.m); s.presets.push_back(t); }
    s.bgmOn = boo(j, "ideBgmEnabled", false); s.bgmAuto = boo(j, "ideBgmAutoPlay", true); s.bgmVolume = num(j, "ideBgmVolume", 0.5f); s.bgmShuffle = boo(j, "ideBgmShuffle", false); if (j.contains("ideBgmPlaylist") && j["ideBgmPlaylist"].is_array()) for (auto& p : j["ideBgmPlaylist"]) if (p.is_string()) s.playlist.push_back(unpackPath(p.get<std::string>())); s.backups = boo(j, "keepOriginalBackups", true); s.dpad = boo(j, "touchPad", true);
}
void saveSettings() {
    Settings& s = app.set; std::vector<std::string> pl; for (auto& p : s.playlist) pl.push_back(packPath(p)); json j = {{"ideBgImagePath", packPath(s.bgPath)}, {"ideBgOpacity", s.bgOpacity}, {"ideBgFitMode", s.bgFit}, {"ideEnableBlur", s.blur}, {"ideUiScale", s.uiScale}, {"ideBgmEnabled", s.bgmOn}, {"ideBgmAutoPlay", s.bgmAuto}, {"ideBgmVolume", s.bgmVolume}, {"ideBgmShuffle", s.bgmShuffle}, {"ideBgmPlaylist", pl}, {"keepOriginalBackups", s.backups}, {"touchPad", s.dpad}};
    auto a = [](const float* c) { return json::array({c[0], c[1], c[2]}); }; for (auto& k : kTheme) j[capKey(k.key)] = a(s.theme.*k.m); j["ideThemePresets"] = json::array(); for (auto& p : s.presets) { json t = {{"name", p.name}}; for (auto& k : kTheme) t[k.key] = a(p.t.*k.m); j["ideThemePresets"].push_back(t); }
    mkdirs(configDir()); saveJson(settingsPath(), j);
}
void setStatus(const std::string& s, bool err) { app.status = s; app.statusErr = err; app.statusUntil = now() + (err ? 6 : 3); }

// ---- mods ------------------------------------------------------------------------
static std::vector<std::string> subRoots(const std::string& p) { std::vector<std::string> o = {p}; for (auto s : {"/assets/preload", "/assets/shared", "/preload", "/shared", "/assets", "/romfs/preload", "/romfs/shared"}) if (isDir(p + s)) o.push_back(p + s); return o; }
static void listJson(const std::string& mod, const char* dir, std::vector<std::string>& out) {
    out.clear(); std::set<std::string> seen; std::error_code e;
    for (auto& r : subRoots(mod)) for (auto& f : fs::directory_iterator(r + "/" + dir, e)) { std::string n = f.path().filename().string(); if (endsWith(n, ".json") && seen.insert(stem(n)).second) out.push_back(stem(n)); }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return lower(a) < lower(b); });
}
void inspectMod(Mod& m) {
    m.missing = !isDir(m.path); m.weeks.clear(); m.chars.clear(); m.stages.clear(); m.icon.clear(); if (m.missing) { m.name = "[Folder Not Found]"; m.desc = "The specified folder does not exist."; return; }
    json j; bool pack = loadJson(m.path + "/pack.json", j) || loadJson(m.path + "/Pack.json", j); m.name = str(j, "name", m.base ? "SnakeEngine (Base Game Assets)" : fname(m.path)); m.desc = str(j, "description", m.base ? "Snake Engine Source Files" : pack ? "No description provided." : "No description."); m.global = boo(j, "runsGlobally", false);
    if (pack && j.contains("color") && j["color"].is_array() && j["color"].size() >= 3) for (size_t i = 0; i < 3; ++i) m.color[i] = num(j["color"][i], 128) / 255;
    for (auto n : {"/pack.png", "/pack.t3x", "/pack.rawtex", "/pack.jpg", "/art/iconHD.png", "/../art/iconHD.png", "/../../art/iconHD.png", "/art/icon.png"}) if (exists(m.path + n)) { m.icon = m.path + n; break; }
    listJson(m.path, "weeks", m.weeks); listJson(m.path, "characters", m.chars); listJson(m.path, "stages", m.stages);
    std::string order; if (readText(m.path + "/weeks/weekList.txt", order)) { std::vector<std::string> o; size_t p = 0; while (p < order.size()) { size_t e = order.find('\n', p); std::string l = trim(order.substr(p, e == std::string::npos ? e : e - p)); auto it = std::find(m.weeks.begin(), m.weeks.end(), l); if (it != m.weeks.end()) { o.push_back(l); m.weeks.erase(it); } if (e == std::string::npos) break; p = e + 1; } o.insert(o.end(), m.weeks.begin(), m.weeks.end()); m.weeks = o; }
}
static std::string canon(const std::string& p) { std::error_code e; auto c = fs::weakly_canonical(p, e); std::string s = e ? p : c.string(); while (s.size() > 1 && s.back() == '/') s.pop_back(); return s; }
bool addMod(const std::string& path, const char* src, bool base) { std::string c = canon(path); for (auto& m : app.mods) if (canon(m.path) == c) { inspectMod(m); return false; } Mod m; m.path = c; m.base = base; m.source = src; inspectMod(m); app.mods.push_back(m); return true; }
void saveMods() { json p = json::array(); for (auto& m : app.mods) p.push_back({{"path", packPath(m.path)}, {"isBaseGame", m.base}, {"preferredEmulator", m.emulator}, {"source", m.source}}); mkdirs(configDir()); saveJson(projectsPath(), {{"projects", p}}); }
void scanMods() { std::error_code e; for (auto& d : fs::directory_iterator(plat::paths.root, e)) { std::string n = d.path().filename().string(); if (d.is_directory(e) && n[0] != '.') addMod(d.path().string()); } }
void loadMods() {
    app.mods.clear(); json j; if (loadJson(projectsPath(), j) && j.contains("projects") && j["projects"].is_array()) for (auto& p : j["projects"]) { std::string s = unpackPath(str(p, "path")); if (s.empty() || (!isDir(s) && s.compare(0, plat::paths.root.size(), plat::paths.root) == 0)) continue; std::string src = str(p, "source", "Local"); addMod(s, src.c_str(), boo(p, "isBaseGame", false)); app.mods.back().source = src; app.mods.back().emulator = str(p, "preferredEmulator"); }
    scanMods();
}

// ---- bóveda de originales -------------------------------------------------------
std::string vaultPath(const std::string& f) {
    Mod* m = app.mod(); if (!m || f.compare(0, m->path.size(), m->path) != 0) return ""; uint32_t h = 2166136261u; for (char c : packPath(m->path)) h = (h ^ (uint8_t)c) * 16777619u;
    return configDir() + "/SourceAssets/" + fname(m->path) + "_" + fmt("%08x", h) + f.substr(m->path.size());
}
bool backupSource(const std::string& f) { std::string v = vaultPath(f); if (v.empty() || !exists(f)) return false; if (exists(v)) return true; bool ok = copyAny(f, v); std::string x = dirOf(f) + "/" + stem(f) + ".xml"; if (ok && isImageExt(ext(f)) && exists(x) && !exists(vaultPath(x))) copyAny(x, vaultPath(x)); return ok; }
std::string findBackup(const std::string& f) { std::string v = vaultPath(f); if (v.empty()) return ""; std::string b = dirOf(v) + "/" + stem(v); for (auto e : {".png", ".jpg", ".jpeg", ".bmp", ".webp", ".ogg", ".wav", ".mp3", ".mp4", ".mkv", ".mov", ".avi", ".webm"}) if (exists(b + e)) { std::string k = ext(f); bool img = isImageExt(k), a = isAudioExt(k), x = isVideoExt(k); if ((img && isImageExt(e)) || (a && isAudioExt(e)) || (x && isVideoExt(e))) return b + e; } return ""; }

// ---- búsqueda de recursos ----------------------------------------------------------
std::string studioAsset(const std::string& rel) { return join(plat::paths.res, "studio/" + rel); }
Tex* studioTex(const std::string& rel) { static Tex none; std::string p = studioAsset(rel); static std::map<std::string, bool> ok; auto i = ok.find(p); if (i == ok.end() || !i->second) i = ok.insert_or_assign(p, exists(p)).first; return i->second ? texcache::get(p) : &none; }
std::vector<std::string> assetRoots() {
    static std::vector<std::string> v; static double t = -10; static int c = -2; if (now() - t < 2 && c == app.cur) return v; t = now(); c = app.cur; v.clear(); if (Mod* m = app.mod()) v = subRoots(m->path);
    for (auto& m : app.mods) if (m.base && &m != app.mod()) for (auto& s : subRoots(m.path)) v.push_back(s); std::string rc = studioAsset("ref_chars"); if (isDir(rc)) v.push_back(rc); return v;
}
static std::string anyImage(const std::string& b) { for (auto e : {".png", ".t3x", ".rawtex", ".jpg", ".jpeg", ".bmp", ".webp"}) if (exists(b + e)) return b + e; return ""; }
std::string findImage(const std::string& key, bool modOnly) { if (key.empty()) return ""; for (auto& r : assetRoots()) { if (modOnly && app.mod() && r.compare(0, app.mod()->path.size(), app.mod()->path) != 0) break; std::string p = anyImage(r + "/images/" + key); if (!p.empty()) return p; p = r + "/images/" + key; if (exists(p + "/Animation.json")) { p = anyImage(p + "/spritemap1"); if (!p.empty()) return p; } } return ""; }
static std::map<std::string, std::shared_ptr<Sheet>> g_sheets;
void invalidateSheets() { g_sheets.clear(); }
std::shared_ptr<Sheet> sheetFor(const std::string& key) {
    static auto none = std::make_shared<Sheet>(); if (key.empty()) return none; auto& s = g_sheets[key]; if (s) return s;
    for (auto& r : assetRoots()) { std::string b = r + "/images/" + key; if (exists(b + "/Animation.json")) { std::string i = anyImage(b + "/spritemap1"); if (!i.empty()) { s = loadSheet(i, "", b); s->key = key; return s; } } std::string i = anyImage(b); if (!i.empty()) { std::string x = b + ".xml"; for (auto& q : assetRoots()) if (!exists(x)) x = q + "/images/" + key + ".xml"; s = loadSheet(i, exists(x) ? x : "", ""); s->key = key; return s; } }
    return s = none;
}
std::string iconPath(const std::string& n) { for (auto k : {"icons/icon-" + n, "icons/" + n, "icons/" + n + "-icon", "freeplayIcons/" + n, "freeplay/icons/" + n}) { std::string p = findImage(k); if (!p.empty()) return p; } std::string p = studioAsset("icon-" + n + ".png"); return exists(p) ? p : studioAsset("icon-face.png"); }
std::vector<std::string>& sectionItems(Section s) { static std::vector<std::string> none; Mod* m = app.mod(); return !m ? none : s == WEEKS ? m->weeks : s == CHARACTERS ? m->chars : m->stages; }
static const char* secDir(Section s) { return s == WEEKS ? "weeks" : s == CHARACTERS ? "characters" : "stages"; }
std::string itemPath() { Mod* m = app.mod(); if (!m || app.item.empty()) return ""; for (auto& r : subRoots(m->path)) { std::string p = r + "/" + secDir(app.sec) + "/" + app.item + ".json"; if (exists(p)) return p; } return m->path + "/" + secDir(app.sec) + "/" + app.item + ".json"; }
void openMod(int i) { app.cur = i; app.item.clear(); app.dirty = false; invalidateSheets(); app.assetSel.clear(); if (app.mod()) { inspectMod(*app.mod()); app.assetDir = app.mod()->path; explorerGo(app.assetDir); } plat::keepAwake(i >= 0); }
void openItem(Section s, const std::string& n) {
    app.sec = s; app.item = n; app.dirty = false; app.assetSel.clear(); if (n.empty()) return; std::string p = itemPath(); bool ok = s == WEEKS ? app.week.load(p) : s == CHARACTERS ? app.chr.load(p) : app.stage.load(p);
    if (!ok) { setStatus("Could not load valid JSON for this item.", true); app.item.clear(); return; } if (s == CHARACTERS) charOpened(); if (s == STAGES) stageOpened();
}
bool saveItem() { if (app.item.empty()) return true; std::string p = itemPath(); mkdirs(dirOf(p)); bool ok = app.sec == WEEKS ? app.week.save(p) : app.sec == CHARACTERS ? app.chr.save(p) : app.stage.save(p); if (ok) { app.dirty = false; setStatus("Saved successfully!"); } else setStatus("Could not write JSON file.", true); return ok; }
std::vector<std::string> referencesTo(const std::string& w) {   // archivos .json/.lua del mod que nombran el recurso
    std::vector<std::string> o; Mod* m = app.mod(); if (!m || w.size() < 2) return o; std::error_code e; int seen = 0; for (auto it = fs::recursive_directory_iterator(m->path, e); it != fs::recursive_directory_iterator(); it.increment(e)) { if (e || ++seen > 20000) break; std::string p = it->path().string(), x = ext(p), t; if ((x != ".json" && x != ".lua") || fileSize(p) > 600000 || contains(p, "Animation.json") || !readText(p, t)) continue; if (t.find("\"" + w + "\"") != std::string::npos || t.find("'" + w + "'") != std::string::npos) o.push_back(p.substr(m->path.size() + 1)); if (o.size() > 20) break; } return o;
}

// ---- JSON ------------------------------------------------------------------------
static json I(float v) { return std::fabs(v - std::round(v)) < 1e-4f ? json((int)std::lround(v)) : json(std::round(v * 100) / 100.0); }   // entero si lo es, sin perder decimales
static json F(float v) { return std::round((double)v * 10000) / 10000; }
void saveVec2(json& j, const char* k, const float* v) { j[k] = json::array({I(v[0]), I(v[1])}); }
static bool vec2(const json& j, const char* k, float* v) { if (!j.contains(k) || !j[k].is_array() || j[k].size() < 2) return false; v[0] = num(j[k][0], 0); v[1] = num(j[k][1], 0); return true; }
CharAnim animFromJson(const json& j) { CharAnim a; a.anim = str(j, "anim"); a.name = str(j, "name"); a.fps = (int)num(j, "fps", 24); a.loop = boo(j, "loop", false); float o[2] = {}; vec2(j, "offsets", o); a.ox = o[0]; a.oy = o[1]; if (j.contains("indices") && j["indices"].is_array()) for (auto& i : j["indices"]) if (i.is_number()) a.idx.push_back(i.get<int>()); return a; }
json animToJson(const CharAnim& a) { return {{"anim", a.anim}, {"name", a.name}, {"fps", a.fps}, {"loop", a.loop}, {"offsets", json::array({I(a.ox), I(a.oy)})}, {"indices", a.idx}}; }
bool CharData::load(const std::string& p) {
    *this = CharData(); if (!loadJson(p, raw) || !raw.is_object()) return false; image = str(raw, "image"); icon = str(raw, "healthicon", "face"); flipX = boo(raw, "flip_x", false); noAA = boo(raw, "no_antialiasing", false); isPlayer = boo(raw, "_editor_isPlayer", boo(raw, "isPlayer", false)); scale = num(raw, "scale", 1); sing = num(raw, "sing_duration", 4); vec2(raw, "position", pos); vec2(raw, "camera_position", cam); if (raw.contains("healthbar_colors") && raw["healthbar_colors"].is_array() && raw["healthbar_colors"].size() >= 3) for (size_t i = 0; i < 3; ++i) hb[i] = (int)num(raw["healthbar_colors"][i], 0);
    if (raw.contains("animations") && raw["animations"].is_array()) for (auto& a : raw["animations"]) anims.push_back(animFromJson(a)); return true;
}
bool CharData::save(const std::string& p) {
    json a = json::array(); for (auto& x : anims) a.push_back(animToJson(x)); raw["animations"] = a; raw["image"] = image; raw["healthicon"] = icon; raw["flip_x"] = flipX; raw["no_antialiasing"] = noAA; raw["scale"] = F(scale); raw["sing_duration"] = F(sing); saveVec2(raw, "position", pos); saveVec2(raw, "camera_position", cam); raw["healthbar_colors"] = json::array({hb[0], hb[1], hb[2]}); if (isPlayer || raw.contains("_editor_isPlayer")) raw["_editor_isPlayer"] = isPlayer; return saveJson(p, raw);
}
static void pair(const json& o, const char* k, const char* kx, const char* ky, float& x, float& y) { if (o.contains(k)) { if (o[k].is_array() && o[k].size() >= 2) { x = num(o[k][0], x); y = num(o[k][1], y); } else if (o[k].is_number()) x = y = num(o[k], 1); } x = num(o, kx, x); y = num(o, ky, y); }
static StageObj objFrom(const json& j, bool legacy) {
    StageObj o; o.raw = j; o.type = str(j, "type", "sprite"); o.image = str(j, "image"); o.name = str(j, "name", o.isChar() ? "" : o.image); o.x = num(j, "x", 0); o.y = num(j, "y", 0); float p[2]; if (vec2(j, "position", p)) { o.x = p[0]; o.y = p[1]; } pair(j, "scale", "scaleX", "scaleY", o.sx, o.sy); pair(j, "scroll", "scrollX", "scrollY", o.scx, o.scy); o.alpha = num(j, "alpha", 1); o.angle = num(j, "angle", 0); o.depth = num(j, "depth3D", 0); o.flipX = boo(j, "flipX", false); o.flipY = boo(j, "flipY", false); o.aa = boo(j, "antialiasing", true); o.filters = (int)num(j, "filters", 3); o.dance = (int)num(j, "danceEvery", 0); o.first = str(j, "firstAnimation");
    std::string c = str(j, "color", "FFFFFF"); if (!c.empty() && c[0] == '#') c = c.substr(1); if (c.size() >= 6) { unsigned v = (unsigned)strtoul(c.substr(c.size() - 6).c_str(), nullptr, 16); o.color[0] = (int)(v >> 16 & 255); o.color[1] = (int)(v >> 8 & 255); o.color[2] = (int)(v & 255); }
    if (j.contains("animations") && j["animations"].is_array()) for (auto& a : j["animations"]) o.anims.push_back(animFromJson(a)); if (legacy && !o.anims.empty()) o.type = "animatedSprite"; o.cur = o.first.empty() && !o.anims.empty() ? o.anims[0].anim : o.first; return o;
}
static json objTo(const StageObj& o) {
    if (o.isChar()) { json j = o.raw.is_object() ? o.raw : json::object(); j["type"] = o.type; return j; } json j = o.raw.is_object() ? o.raw : json::object(); for (auto k : {"position", "scaleX", "scaleY", "scrollX", "scrollY", "front"}) j.erase(k);
    char c[8]; snprintf(c, sizeof c, "%02X%02X%02X", o.color[0] & 255, o.color[1] & 255, o.color[2] & 255); j["type"] = o.type; j["name"] = o.name; j["x"] = F(o.x); j["y"] = F(o.y); j["scale"] = json::array({F(o.sx), F(o.sy)}); j["scroll"] = json::array({F(o.scx), F(o.scy)}); j["alpha"] = F(o.alpha); j["angle"] = F(o.angle); j["color"] = c; j["filters"] = o.filters; if (o.depth != 0) j["depth3D"] = F(o.depth); else j.erase("depth3D");
    if (o.type != "square") { j["image"] = o.image; j["flipX"] = o.flipX; j["flipY"] = o.flipY; j["antialiasing"] = o.aa; } if (o.type == "animatedSprite") { json a = json::array(); for (auto& x : o.anims) a.push_back(animToJson(x)); j["animations"] = a; j["firstAnimation"] = o.first; j["danceEvery"] = o.dance; } else for (auto k : {"animations", "firstAnimation", "danceEvery"}) j.erase(k); return j;
}
bool StageData::load(const std::string& p) {
    *this = StageData(); if (!loadJson(p, raw) || !raw.is_object()) return false; zoom = num(raw, "defaultZoom", 0.9f); speed = num(raw, "camera_speed", 1); pixel = boo(raw, "isPixelStage", false); hideGf = boo(raw, "hide_girlfriend", false); hideDad = boo(raw, "hide_opponent", false); hideBf = boo(raw, "hide_boyfriend", false); vec2(raw, "boyfriend", bf); vec2(raw, "girlfriend", gf); vec2(raw, "opponent", dad); vec2(raw, "camera_boyfriend", bfc) || vec2(raw, "boyfriend_camera", bfc); vec2(raw, "camera_girlfriend", gfc) || vec2(raw, "girlfriend_camera", gfc); vec2(raw, "camera_opponent", dadc) || vec2(raw, "opponent_camera", dadc);
    std::vector<StageObj> front; bool g = false, d = false, b = false; if (raw.contains("objects") && raw["objects"].is_array()) for (auto& j : raw["objects"]) { StageObj o = objFrom(j, false); g |= o.type == "gf"; d |= o.type == "dad"; b |= o.type == "boyfriend"; objs.push_back(o); } else if (raw.contains("sprites") && raw["sprites"].is_array()) for (auto& j : raw["sprites"]) (boo(j, "front", false) ? front : objs).push_back(objFrom(j, true));
    for (auto k : {std::make_pair(g, "gf"), std::make_pair(d, "dad"), std::make_pair(b, "boyfriend")}) if (!k.first) { StageObj o; o.type = k.second; objs.push_back(o); } objs.insert(objs.end(), front.begin(), front.end()); return true;
}
bool StageData::save(const std::string& p) { raw["defaultZoom"] = F(zoom); raw["camera_speed"] = F(speed); raw["isPixelStage"] = pixel; raw["hide_girlfriend"] = hideGf; raw["hide_opponent"] = hideDad; raw["hide_boyfriend"] = hideBf; saveVec2(raw, "boyfriend", bf); saveVec2(raw, "girlfriend", gf); saveVec2(raw, "opponent", dad); saveVec2(raw, "camera_boyfriend", bfc); saveVec2(raw, "camera_girlfriend", gfc); saveVec2(raw, "camera_opponent", dadc); json o = json::array(); for (auto& x : objs) o.push_back(objTo(x)); raw["objects"] = o; raw.erase("sprites"); return saveJson(p, raw); }
static void starMap(const json& j, std::map<std::string, int>& m, int& s) { if (j.is_number()) s = std::clamp((int)num(j, 0), 0, 30); else if (j.is_object()) { for (auto& k : j.items()) if (k.key() != "album" && k.value().is_number()) m[lower(k.key())] = std::clamp((int)num(k.value(), 0), 0, 30); } }
bool WeekData::load(const std::string& p) {
    *this = WeekData(); if (!loadJson(p, raw) || !raw.is_object()) return false; weekName = str(raw, "weekName"); storyName = str(raw, "storyName"); background = str(raw, "weekBackground"); difficulties = str(raw, "difficulties"); before = str(raw, "weekBefore"); album = str(raw, "album"); startUnlocked = boo(raw, "startUnlocked", true); hideStory = boo(raw, "hideStoryMode", false); hideFreeplay = boo(raw, "hideFreeplay", false); hiddenUntil = boo(raw, "hiddenUntilUnlocked", false); if (raw.contains("stars")) starMap(raw["stars"], dstars, stars); starsPerDiff = !dstars.empty();
    if (raw.contains("songs") && raw["songs"].is_array()) for (auto& j : raw["songs"]) { if (!j.is_array() || j.empty()) continue; Song s; auto S = [&](size_t i, const std::string& d) { return j.size() > i && j[i].is_string() ? j[i].get<std::string>() : d; }; s.name = S(0, ""); s.icon = S(1, "face"); if (j.size() > 2 && j[2].is_array() && j[2].size() >= 3) for (size_t i = 0; i < 3; ++i) s.color[i] = (int)num(j[2][i], 100); s.intro = S(3, ""); s.outro = S(4, ""); s.chr = S(5, "bf"); for (size_t i = 3; i < j.size(); ++i) if (j[i].is_number() || j[i].is_object()) { starMap(j[i], s.dstars, s.stars); if (j[i].is_object()) s.album = str(j[i], "album"); starsPerSong = starsPerSong || j[i].is_number() || !s.dstars.empty(); break; } if (!s.dstars.empty()) starsPerDiff = true; if (!s.album.empty()) albumPerSong = true; songs.push_back(s); }
    if (raw.contains("songAlbum") && raw["songAlbum"].is_object()) { for (auto& s : songs) for (auto& k : raw["songAlbum"].items()) if (lower(k.key()) == lower(s.name) && k.value().is_string()) { s.album = k.value(); albumPerSong = true; } } return true;
}
bool WeekData::save(const std::string& p) {
    raw["weekName"] = weekName; raw["storyName"] = storyName; raw["weekBackground"] = background; raw["difficulties"] = difficulties; raw["weekBefore"] = before; raw["album"] = albumPerSong ? "" : album; raw["startUnlocked"] = startUnlocked; raw["hideStoryMode"] = hideStory; raw["hideFreeplay"] = hideFreeplay; raw["hiddenUntilUnlocked"] = hiddenUntil; if (starsPerDiff && !starsPerSong) raw["stars"] = dstars; else raw["stars"] = starsPerSong ? 0 : stars; json a = json::array(), al = json::object();
    for (auto& s : songs) { json j = json::array({s.name, s.icon, json::array({s.color[0], s.color[1], s.color[2]}), s.intro, s.outro, s.chr}); if (starsPerSong) { if (starsPerDiff) j.push_back(s.dstars); else j.push_back(s.stars); } if (albumPerSong && !s.album.empty()) al[s.name] = s.album; a.push_back(j); } raw["songs"] = a; if (!al.empty()) raw["songAlbum"] = al; else raw.erase("songAlbum"); return saveJson(p, raw);
}
// ---- tareas -----------------------------------------------------------------------
static std::shared_ptr<Job> g_job; bool jobRunning() { return !!g_job; }
void startJob(const std::string& t, std::function<bool(Job&)> w, std::function<void(Job&)> f) { if (g_job) { setStatus("Hay otra tarea en marcha.", true); return; } g_job = std::make_shared<Job>(); g_job->title = t; g_job->finish = std::move(f); auto j = g_job; std::thread([j, w] { j->ok = w(*j); j->done = true; }).detach(); }
void drawJob() {
    if (!g_job) return; auto j = g_job; bool open = true; if (beginModal("##Job", &open, ImVec2(400, 0), false)) { ImGui::TextWrapped("%s", j->title.c_str()); { std::lock_guard<std::mutex> l(j->mx); muted("%s", j->detail.empty() ? "..." : j->detail.c_str()); } ImGui::ProgressBar(j->progress > 0 ? (float)j->progress : -(float)ImGui::GetTime(), ImVec2(-FLT_MIN, px(20)), j->progress > 0 ? nullptr : ""); if (button(j->cancel ? "..." : "Cancel", px(120, 32))) j->cancel = true; if (j->done) ImGui::CloseCurrentPopup(); endModal(); }
    if (j->done) { g_job.reset(); if (j->finish) j->finish(*j); }
}
