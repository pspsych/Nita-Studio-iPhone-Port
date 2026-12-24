#include "shell.h"
#include "../ui/app.h"
#include "../third_party/imgui/imgui_impl_opengl3.h"
#include "gl.h"
using namespace ImGui;
void tweenSlop(ImDrawData* d);
static float g_density = 1, g_kb = 0, g_shift = 0; static int g_w = 1, g_h = 1, g_fullH = 1, g_fullW = 1; static const char* g_glsl; static bool g_backend = false; static std::string f1, f2, f3;
static float wanted() { float s = g_density * 0.92f; s = std::min(s, (float)g_fullH / 425.0f); s = std::min(s, (float)g_w / 780.0f); return std::max(0.6f, s) * app.set.uiScale; }
static void fonts() {
    ImGuiIO& io = GetIO(); ImFontConfig c; c.FontDataOwnedByAtlas = false; plat::readAsset("fonts/DejaVuSans.ttf", f1); app.font = io.Fonts->AddFontFromMemoryTTF(f1.data(), (int)f1.size(), 15, &c); c.MergeMode = true; plat::readAsset("fonts/OpenSans-Regular.ttf", f2); if (!f2.empty()) io.Fonts->AddFontFromMemoryTTF(f2.data(), (int)f2.size(), 15, &c);
}
void shellInit(int w, int h, float density, const char* glsl) {
    g_w = g_fullW = w; g_h = g_fullH = h; g_density = density; g_glsl = glsl; IMGUI_CHECKVERSION(); CreateContext(); ImGuiIO& io = GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr; io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; io.ConfigInputTrickleEventQueue = true; io.ConfigWindowsMoveFromTitleBarOnly = true; io.ConfigDragClickToInputText = true; io.MouseDragThreshold = 9 * density; io.MouseDoubleClickMaxDist = 24 * density; io.MouseDoubleClickTime = 0.4f; io.DisplaySize = ImVec2((float)w, (float)h);
    auto& p = GetPlatformIO(); p.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* t) { plat::setClipboard(t); }; p.Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* { static std::string s; s = plat::getClipboard(); return s.c_str(); }; loadSettings(); app.screen = io.DisplaySize; app.S = wanted(); fonts(); ImGui_ImplOpenGL3_Init(glsl); g_backend = true; uiInit();
}
void shellContextLost() { if (!GetCurrentContext()) return; for (ImTextureData* t : GetPlatformIO().Textures) if (t->Status == ImTextureStatus_OK) { t->SetTexID(ImTextureID_Invalid); t->SetStatus(ImTextureStatus_WantCreate); t->BackendUserData = nullptr; } ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplOpenGL3_Init(g_glsl); texcache::contextLost(); }
void shellResize(int w, int h) { g_w = std::max(1, w); g_h = std::max(1, h); if (g_w != g_fullW) { g_fullW = g_w; g_fullH = g_h; } else g_fullH = std::max(g_fullH, g_h); }   // si el teclado encoge la ventana, el tamaño de la letra no cambia
void shellKeyboard(int h) { g_kb = (float)h; app.kbHeight = h; }
void shellEndEdit() { if (GetCurrentContext()) ClearActiveID(); }
float shellOffset() { return g_shift; }
void shellShutdown() { if (!GetCurrentContext()) return; shutdownUi(); }
void shellFrame(double dt) {
    ImGuiIO& io = GetIO(); io.DisplaySize = ImVec2((float)g_w, (float)g_h); io.DeltaTime = (float)std::max(dt, 0.0005); float s = wanted(); if (std::fabs(s - app.S) > 0.001f) { app.S = s; applyTheme(); } io.MouseDragThreshold = px(9); static bool kb = false;
    ImGui_ImplOpenGL3_NewFrame(); NewFrame(); touchFrame(); uiFrame(); bool want = io.WantTextInput && (kb || touch.count == 0);   // el teclado sale al soltar: así se puede deslizar encima de un texto
    if (want != kb) { kb = want; plat::showKeyboard(kb); } else if (want && g_kb <= 0 && io.MouseReleased[0]) plat::showKeyboard(true);   // lo cerraron y vuelven a tocar el texto
    // Con el teclado abierto se sube toda la pantalla lo justo para que se vea lo que se escribe.
    float target = 0; ImGuiContext& g = *GetCurrentContext(); if (g_kb > 0 && want) { float y = g.PlatformImeData.WantVisible ? g.PlatformImeData.InputPos.y + g.PlatformImeData.InputLineHeight : io.DisplaySize.y / 2; target = std::max(0.0f, std::min(g_kb, y + px(26) - (io.DisplaySize.y - g_kb))); } g_shift += (target - g_shift) * std::min(1.0f, (float)dt * 14); if (std::fabs(target - g_shift) < 1) g_shift = target; app.kbHeight = (int)g_shift;
    Render(); ImDrawData* d = GetDrawData(); tweenSlop(d); if (g_shift > 0) d->DisplayPos.y += g_shift; auto& b = app.set.theme.panel; glViewport(0, 0, g_w, g_h); glClearColor(b[0] * 0.6f, b[1] * 0.6f, b[2] * 0.6f, 1); glClear(GL_COLOR_BUFFER_BIT); ImGui_ImplOpenGL3_RenderDrawData(d);
}
