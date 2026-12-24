#pragma once
#include "../core/audio.h"
#include "../core/gfx.h"
#include "../core/platform.h"
#include "../core/util.h"
#include "../third_party/imgui/imgui.h"
#include "../third_party/imgui/imgui_internal.h"
#include "../third_party/imgui/imgui_stdlib.h"
#include <functional>
#include <map>
#include <mutex>
#include <set>

// ---- datos --------------------------------------------------------------------
struct Theme { float accent[3], secondary[3], panel[3], header[3], grid[3], text[3], icon[3], danger[3], title[3], border[3], inputBg[3], scrollbar[3]; };
struct ThemePreset { std::string name; Theme t; };
struct Settings {
    std::string bgPath; float bgOpacity = 0.45f; int bgFit = 0; bool blur = true; Theme theme; std::vector<ThemePreset> presets; float uiScale = 1;
    bool bgmOn = false, bgmAuto = true, bgmShuffle = false, tweenSlop = false; float bgmVolume = 0.5f; std::vector<std::string> playlist; bool backups = true, dpad = true;
};
struct Mod {
    std::string path, name, desc, source = "Local", icon; float color[3] = {0.5f, 0.5f, 0.5f}; bool global = false, base = false, missing = false; std::string emulator; std::vector<std::string> weeks, chars, stages;
};
struct CharAnim { std::string anim, name; int fps = 24; bool loop = false; float ox = 0, oy = 0; std::vector<int> idx; };
struct CharData {
    json raw = json::object(); std::vector<CharAnim> anims; std::string image, icon = "face"; bool flipX = false, noAA = false, isPlayer = false; float scale = 1, sing = 4; float pos[2] = {}, cam[2] = {}; int hb[3] = {255, 0, 0};
    bool load(const std::string& p); bool save(const std::string& p);
};
struct StageObj {
    json raw = json::object(); std::string type = "sprite", name, image, first; float x = 0, y = 0, sx = 1, sy = 1, scx = 1, scy = 1, alpha = 1, angle = 0, depth = 0; bool flipX = false, flipY = false, aa = true; int filters = 3, dance = 0; int color[3] = {255, 255, 255}; std::vector<CharAnim> anims;
    std::string cur; float t = 0; bool ghost = false; std::string ghostAnim; bool isChar() const { return type == "gf" || type == "dad" || type == "boyfriend"; }
};
struct StageData {
    json raw = json::object(); float zoom = 0.9f, speed = 1; bool pixel = false, hideGf = false, hideDad = false, hideBf = false; float bf[2] = {770, 100}, gf[2] = {400, 130}, dad[2] = {100, 100}, bfc[2] = {}, gfc[2] = {}, dadc[2] = {}; std::vector<StageObj> objs;
    bool load(const std::string& p); bool save(const std::string& p);
};
struct Song { std::string name, icon = "face", intro, outro, chr = "bf", album; int color[3] = {146, 113, 253}; int stars = 0; std::map<std::string, int> dstars; };
struct WeekData {
    json raw = json::object(); std::string weekName, storyName, background, difficulties, before = "tutorial", album; std::vector<Song> songs; bool startUnlocked = true, hideStory = false, hideFreeplay = false, hiddenUntil = false; int stars = 0; std::map<std::string, int> dstars; bool albumPerSong = false, starsPerSong = false, starsPerDiff = false;
    bool load(const std::string& p); bool save(const std::string& p);
};

enum Section { WEEKS, CHARACTERS, STAGES };
// ---- estado global --------------------------------------------------------------
struct App {
    Settings set; std::vector<Mod> mods; int cur = -1; Section sec = CHARACTERS; std::string item; bool dirty = false; WeekData week; CharData chr; StageData stage;
    bool showLeft = true, showRight = true, showAssets = false, focusCanvas = false; float leftW = 190, rightW = 240, assetsH = 190, inspW = 236;
    std::vector<std::string> assetSel; std::string assetDir; std::string status; double statusUntil = 0; bool statusErr = false; float dt = 0, S = 1; ImFont* font = nullptr; ImVec2 screen;
    int kbHeight = 0; bool exitAsk = false; int back = 0; AudioPlayer preview;
    Mod* mod() { return cur >= 0 && cur < (int)mods.size() ? &mods[(size_t)cur] : nullptr; }
};
extern App app;
inline float px(float v) { return v * app.S; }
inline ImVec2 px(float x, float y) { return ImVec2(x * app.S, y * app.S); }

// ---- proyecto -------------------------------------------------------------------
void loadSettings(); void saveSettings(); void applyTheme(); void resetTheme(Theme& t); const std::vector<ThemePreset>& builtinThemes();
void loadMods(); void saveMods(); void scanMods(); void inspectMod(Mod& m); bool addMod(const std::string& path, const char* source = "Local", bool base = false);
std::string configDir(); std::string vaultPath(const std::string& file); bool backupSource(const std::string& file); std::string findBackup(const std::string& file);
std::vector<std::string> assetRoots();                                   // mod actual y luego juegos base
std::string findImage(const std::string& key, bool modOnly = false);     // "characters/bf" -> archivo de imagen
std::shared_ptr<Sheet> sheetFor(const std::string& key); void invalidateSheets(); std::string studioAsset(const std::string& rel); Tex* studioTex(const std::string& rel);
std::string iconPath(const std::string& name); bool iconIsPair(const std::string& path);
void openMod(int i); void openItem(Section s, const std::string& name); bool saveItem(); std::string itemPath(); void guardDirty(std::function<void()> go);
std::vector<std::string>& sectionItems(Section s); void setStatus(const std::string& s, bool err = false); std::vector<std::string> referencesTo(const std::string& what);
void saveVec2(json& j, const char* k, const float* v); json animToJson(const CharAnim& a); CharAnim animFromJson(const json& j);

// ---- tareas en segundo plano -------------------------------------------------------
struct Job { std::string title, detail; std::atomic<float> progress{0}; std::atomic<bool> done{false}, cancel{false}; bool ok = false; std::string error; std::function<void(Job&)> finish; std::mutex mx; void say(const std::string& s) { std::lock_guard<std::mutex> l(mx); detail = s; } };
void startJob(const std::string& title, std::function<bool(Job&)> work, std::function<void(Job&)> finish = {}); bool jobRunning(); void drawJob();

// ---- widgets ----------------------------------------------------------------------
enum Btn { B_SEC, B_PRI, B_DNG };
bool button(const char* label, ImVec2 size = ImVec2(0, 0), Btn style = B_SEC, bool enabled = true, bool selected = false, const char* tip = nullptr);
bool inputText(const char* id, std::string& s, float w = 0, const char* hint = nullptr);
bool dragPair(const char* id, float* a, float* b, float speed = 1, const char* f = "%.0f", float extraRight = 0);
bool dragF(const char* id, float* v, float speed, float lo, float hi, const char* f, float w = 0, ImU32 stripe = 0);
bool sliderF(const char* id, float* v, float lo, float hi, const char* f, float w = 0); bool sliderI(const char* id, int* v, int lo, int hi, const char* f, float w = 0);
bool color3i(const char* id, int* c); bool combo(const char* id, int* v, const std::vector<const char*>& items, float w = 0); bool stepper(const char* id, int* v, int lo, int hi);
void label(const char* t); void heading(const char* t); void muted(const char* f, ...) IM_FMTARGS(1); void separator(); void panelHeader(const char* title); void sectionTitle(const char* t);
bool beginPanel(const char* id, ImVec2 size, bool pad = true, ImGuiWindowFlags f = 0); void endPanel();
bool splitter(const char* id, bool vertical, float* v, float lo, float hi, float sign);
bool beginModal(const char* title, bool* open, ImVec2 size, bool closable = true); void endModal();
bool tile(const char* id, ImVec2 size, bool selected, Tex* t, ImVec2 uv1, const std::string& text, ImVec2 uv0 = ImVec2(0, 0));
void fitImage(ImDrawList* dl, Tex* t, ImVec2 a, ImVec2 b, ImVec2 uv0 = ImVec2(0, 0), ImVec2 uv1 = ImVec2(1, 1), ImU32 col = IM_COL32_WHITE);
void checker(ImDrawList* dl, ImVec2 a, ImVec2 b); void drawFolder(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c); void tooltip(const char* t); void textFit(ImDrawList* dl, ImVec2 a, ImVec2 b, const std::string& s, ImU32 col); ImU32 col3(const float* c, float a = 1, float k = 1);
int reorderList(const char* id, int count, int* sel, const std::function<std::string(int)>& name, const std::function<bool(int)>& canDelete, const std::function<void(int, int)>& move, float h, const std::function<ImU32(int)>& tint = {});  // devuelve el índice a borrar o -1
bool confirmBox(const char* title, bool* open, const std::string& text, const char* yes, Btn st = B_DNG);

// ---- táctil ------------------------------------------------------------------------
struct Touch { int count = 0; ImVec2 pan; float pinch = 1; ImVec2 mid; bool longPress = false, scrolling = false; };
extern Touch touch; extern ImGuiID g_dragItem, g_slideItem;
void touchEvent(int action, int count, const float* xy);   // 0 abajo, 1 mover, 2 arriba, 3 cancelar
void touchFrame(); void wantDrag();                          // el último widget arrastra: no convertir en desplazamiento

// Lienzo común: desplazar, zoom y controles en pantalla.
struct Canvas { ImVec2 pan; float zoom = 0.35f; ImVec2 a, b, c; ImVec2 toScreen(float x, float y) const { return ImVec2(c.x + (x - pan.x) * zoom, c.y + (y - pan.y) * zoom); } ImVec2 toWorld(ImVec2 p) const { return ImVec2((p.x - c.x) / zoom + pan.x, (p.y - c.y) / zoom + pan.y); } };
bool beginCanvas(const char* id, Canvas& v, ImVec2 size, bool grid); void canvasNav(Canvas& v, bool emptyDrag);
struct Pad { int dx = 0, dy = 0; bool fast = false; }; Pad drawPad(const char* id, Canvas& v); bool overPad(); bool cornerButton(const char* id, ImVec2 pos, const char* text, bool on = false);

// ---- pantallas -----------------------------------------------------------------------
void uiInit(); void uiFrame(); void drawBackground(); void drawLauncher(); void drawWorkspace(); void drawExplorer(float h); void drawInspector(); bool inspectorActive(); void explorerGo(const std::string& dir); void explorerRefresh();
void drawWeekEditor(); void drawWeekProps(); void drawCharEditor(); void drawCharProps(); void drawStageEditor(); void drawStageProps(); void stageOpened(); void charOpened();
void drawModals(); void openModal(const char* name); void drawViewers(); void openViewer(const std::string& path); void closeViewers(); void updateBgm(); void bgmPlay(int i); void drawBgmTab();
enum PickKind { PICK_IMAGE, PICK_VIDEO, PICK_AUDIO, PICK_FOLDER, PICK_ANY };
void browse(PickKind k, const char* title, std::function<void(std::string)> done);                                  // explorador del dispositivo
void pickAsset(const std::string& dir, const char* title, std::function<void(std::string)> done, bool allowBrowse = true); // imagen dentro de images/
void convertAllScan(); void drawPickers(); void importFiles(const std::vector<std::string>& files, const std::string& dir); void shutdownUi();
