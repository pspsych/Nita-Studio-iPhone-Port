#include "app.h"
#include <cstdarg>
using namespace ImGui;

App app; Touch touch; ImGuiID g_dragItem = 0, g_slideItem = 0;
ImU32 col3(const float* c, float a, float k) { return ColorConvertFloat4ToU32(ImVec4(std::min(1.0f, c[0] * k), std::min(1.0f, c[1] * k), std::min(1.0f, c[2] * k), a)); }
static float lum(const float* c) { return c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f; }

void applyTheme() {
    ImGuiStyle& s = GetStyle(); ImGuiStyle d; d.FontSizeBase = 16; s = d; Theme& t = app.set.theme; auto V = [](const float* c, float k = 1, float a = 1) { return ImVec4(std::min(1.0f, c[0] * k), std::min(1.0f, c[1] * k), std::min(1.0f, c[2] * k), a); };
    s.WindowRounding = 5; s.ChildRounding = s.FrameRounding = s.PopupRounding = s.GrabRounding = 4; s.ChildBorderSize = s.FrameBorderSize = s.PopupBorderSize = s.WindowBorderSize = 1; s.WindowPadding = ImVec2(8, 8); s.FramePadding = ImVec2(8, 6); s.ItemSpacing = ImVec2(8, 6); s.ItemInnerSpacing = ImVec2(6, 4); s.ScrollbarSize = 11; s.ScrollbarRounding = 6; s.GrabMinSize = 14; s.IndentSpacing = 16; s.TouchExtraPadding = ImVec2(3, 3); s.DisabledAlpha = 0.45f;
    ImVec4* c = s.Colors; c[ImGuiCol_Text] = V(t.text); c[ImGuiCol_TextDisabled] = V(t.text, 0.58f); c[ImGuiCol_WindowBg] = V(t.panel); c[ImGuiCol_ChildBg] = V(t.panel, 1, 0); c[ImGuiCol_PopupBg] = V(t.panel, 1.3f, 0.99f); c[ImGuiCol_Border] = V(t.border, 1, 0.85f); c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = V(t.inputBg); c[ImGuiCol_FrameBgHovered] = V(t.inputBg, 1.5f); c[ImGuiCol_FrameBgActive] = V(t.inputBg, 2); c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = c[ImGuiCol_TitleBgCollapsed] = V(t.header, 0.8f); c[ImGuiCol_MenuBarBg] = V(t.title); c[ImGuiCol_ScrollbarBg] = V(t.inputBg, 1, 0.35f); c[ImGuiCol_ScrollbarGrab] = V(t.scrollbar); c[ImGuiCol_ScrollbarGrabHovered] = V(t.scrollbar, 1.3f); c[ImGuiCol_ScrollbarGrabActive] = V(t.accent, 1.2f);
    c[ImGuiCol_CheckMark] = V(t.accent, 1.55f); c[ImGuiCol_SliderGrab] = V(t.accent, 1.15f); c[ImGuiCol_SliderGrabActive] = V(t.accent, 1.5f); c[ImGuiCol_Button] = V(t.secondary); c[ImGuiCol_ButtonHovered] = V(t.secondary, 1.3f); c[ImGuiCol_ButtonActive] = V(t.secondary, 0.8f); c[ImGuiCol_Header] = V(t.secondary, 1.25f); c[ImGuiCol_HeaderHovered] = V(t.secondary, 1.5f); c[ImGuiCol_HeaderActive] = V(t.accent); c[ImGuiCol_Separator] = V(t.border, 1, 0.8f); c[ImGuiCol_ResizeGrip] = V(t.border); c[ImGuiCol_Tab] = V(t.secondary); c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.45f); c[ImGuiCol_TextSelectedBg] = V(t.accent, 1, 0.6f); c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0); c[ImGuiCol_TableBorderLight] = V(t.border, 0.7f); c[ImGuiCol_TableHeaderBg] = V(t.header); c[ImGuiCol_DragDropTarget] = V(t.accent, 1.6f);
    s.ScaleAllSizes(app.S); s.FontScaleMain = app.S;
}

void textFit(ImDrawList* dl, ImVec2 a, ImVec2 b, const std::string& str, ImU32 col) {   // centrado; encoge un poco y luego recorta con "..."
    float fs = GetFontSize(), w = b.x - a.x; std::string s = str; ImVec2 z = CalcTextSize(s.c_str()); if (z.x > w) { float k = std::max(0.72f, w / z.x); fs *= k; z.x *= k; z.y *= k; }
    if (z.x > w + 1) { float k = fs / GetFontSize(), dots = CalcTextSize("...").x * k; while (!s.empty() && CalcTextSize(s.c_str()).x * k + dots > w) { do s.pop_back(); while (!s.empty() && ((uint8_t)s.back() & 0xC0) == 0x80); } s += "..."; z.x = CalcTextSize(s.c_str()).x * k; }
    dl->AddText(GetFont(), fs, ImVec2(ImFloor(a.x + (w - z.x) * 0.5f), ImFloor(a.y + (b.y - a.y - z.y) * 0.5f)), col, s.c_str());
}
void tooltip(const char* t) { if (IsItemHovered(ImGuiHoveredFlags_DelayNormal) && touch.count == 0) SetTooltip("%s", t); }
bool button(const char* label, ImVec2 size, Btn st, bool en, bool sel, const char* tip) {
    Theme& t = app.set.theme; ImGuiStyle& s = GetStyle(); const char* end = FindRenderedTextEnd(label); std::string txt(label, end); ImVec2 ts = CalcTextSize(txt.c_str());
    if (size.x == 0) size.x = ts.x + s.FramePadding.x * 2 + px(4); else if (size.x < 0) size.x = std::max(px(20), GetContentRegionAvail().x + size.x + (size.x == -FLT_MIN ? 0 : 0));
    if (size.y == 0) size.y = GetFrameHeight();
    ImVec2 p = GetCursorScreenPos(); if (!en) BeginDisabled(); PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f); bool r = InvisibleButton(label, size, ImGuiButtonFlags_AllowOverlap); PopStyleVar(); bool h = IsItemHovered() && touch.count <= 1, a = IsItemActive();
    const float* c = st == B_PRI || sel ? t.accent : st == B_DNG ? t.danger : t.secondary; float k = a ? 0.8f : h ? 1.18f : 1, al = en ? 1 : 0.4f; ImDrawList* dl = GetWindowDrawList(); ImVec2 q(p.x + size.x, p.y + size.y); float rd = s.FrameRounding;
    ImU32 top = col3(c, al, k * (st == B_SEC && !sel ? 0.98f : 1.0f)), bot = col3(c, al, k * (st == B_SEC && !sel ? 0.68f : 0.72f));
    int v0 = dl->VtxBuffer.Size; dl->AddRectFilled(p, q, IM_COL32_WHITE, rd); ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, ImVec2(p.x, q.y), top, bot); if (al < 1) for (int i = v0; i < dl->VtxBuffer.Size; ++i) dl->VtxBuffer[i].col = (dl->VtxBuffer[i].col & ~IM_COL32_A_MASK) | (ImU32)((dl->VtxBuffer[i].col >> IM_COL32_A_SHIFT) * al) << IM_COL32_A_SHIFT;
    dl->AddRect(p, q, st == B_SEC && !sel ? col3(t.border, al, 1.15f) : col3(c, al, 1.45f), rd);
    static const float white[3] = {1, 1, 1}; const float* tc = lum(c) < 0.5f && lum(t.text) < 0.5f ? white : t.text; textFit(dl, ImVec2(p.x + px(3), p.y), ImVec2(q.x - px(3), q.y), txt, col3(tc, al)); if (!en) EndDisabled(); if (tip) tooltip(tip); return r && en;
}
void label(const char* t) { TextUnformatted(t); }
void heading(const char* t) { PushStyleColor(ImGuiCol_Text, col3(app.set.theme.accent, 1, 1.75f)); TextUnformatted(t); PopStyleColor(); }
void sectionTitle(const char* t) { PushFont(nullptr, 19); TextUnformatted(t); PopFont(); }
void muted(const char* f, ...) { va_list a; va_start(a, f); PushStyleColor(ImGuiCol_Text, GetStyleColorVec4(ImGuiCol_TextDisabled)); PushTextWrapPos(0); TextV(f, a); PopTextWrapPos(); PopStyleColor(); va_end(a); }
void separator() { Dummy(ImVec2(0, px(1))); Separator(); Dummy(ImVec2(0, px(1))); }
bool beginPanel(const char* id, ImVec2 size, bool pad, ImGuiWindowFlags f) {
    Theme& t = app.set.theme; PushStyleColor(ImGuiCol_ChildBg, col3(t.panel, app.set.bgPath.empty() ? 0.86f : 0.8f)); PushStyleVar(ImGuiStyleVar_WindowPadding, pad ? px(9, 8) : ImVec2(0, 0)); bool r = BeginChild(id, size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, f); PopStyleVar(); PopStyleColor(); return r;
}
void endPanel() { EndChild(); }
void panelHeader(const char* title) {   // banda degradada con el título, como en el original
    ImGuiWindow* w = GetCurrentWindow(); ImVec2 a = w->Pos, b(w->Pos.x + w->Size.x, w->Pos.y + px(40)); float sy = GetScrollY(); a.y -= sy; b.y -= sy; Theme& t = app.set.theme;
    w->DrawList->AddRectFilledMultiColor(a, b, col3(t.header, 0.95f, 1.1f), col3(t.header, 0.95f, 1.1f), col3(t.header, 0.25f, 0.7f), col3(t.header, 0.25f, 0.7f)); PushFont(nullptr, 18.5f); AlignTextToFramePadding(); TextUnformatted(title); PopFont();
}
bool inputText(const char* id, std::string& s, float w, const char* hint) { SetNextItemWidth(w == 0 ? -FLT_MIN : w); return hint ? InputTextWithHint(id, hint, &s) : InputText(id, &s); }
void wantDrag() { if (IsItemActive()) g_dragItem = GetItemID(); }
static void slide() { if (IsItemActive()) g_slideItem = GetItemID(); }
static void stripe(ImU32 c) { if (!c) return; ImVec2 a = GetItemRectMin(), b = GetItemRectMax(); GetWindowDrawList()->AddRectFilled(ImVec2(a.x + 1, a.y + 1), ImVec2(a.x + px(3), b.y - 1), c, px(2)); }
bool dragF(const char* id, float* v, float speed, float lo, float hi, const char* f, float w, ImU32 st) { SetNextItemWidth(w == 0 ? -FLT_MIN : w); bool r = DragFloat(id, v, speed, lo, hi, f, lo < hi ? ImGuiSliderFlags_AlwaysClamp : 0); slide(); stripe(st); return r; }
// Deslizador que no salta si el dedo solo pasaba por encima al desplazar la lista.
bool sliderF(const char* id, float* v, float lo, float hi, const char* f, float w) {
    if (w == 0) w = GetContentRegionAvail().x; ImVec2 p = GetCursorScreenPos(), z(w, GetFrameHeight()); InvisibleButton(id, z); slide(); bool r = false; ImGuiIO& io = GetIO(); float g = px(14);
    if ((IsItemActive() && (std::fabs(GetMouseDragDelta(0, 0).x) > px(4) || touch.count == 0)) || IsItemDeactivated()) { if (!touch.scrolling && io.MousePos.x > -1e6f) { float n = lo + std::clamp((io.MousePos.x - p.x - g / 2) / std::max(1.0f, w - g), 0.0f, 1.0f) * (hi - lo); if (n != *v) { *v = n; r = true; } } }
    ImDrawList* dl = GetWindowDrawList(); Theme& t = app.set.theme; ImVec2 q(p.x + z.x, p.y + z.y); dl->AddRectFilled(p, q, GetColorU32(IsItemHovered() ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), px(4)); dl->AddRect(p, q, GetColorU32(ImGuiCol_Border), px(4)); float x = p.x + px(2) + (w - g - px(4)) * std::clamp((*v - lo) / std::max(hi - lo, 1e-6f), 0.0f, 1.0f); dl->AddRectFilled(ImVec2(x, p.y + px(2)), ImVec2(x + g, q.y - px(2)), col3(t.accent, 1, 1.25f), px(4)); textFit(dl, p, q, fmt(f, *v), GetColorU32(ImGuiCol_Text)); return r;
}
bool sliderI(const char* id, int* v, int lo, int hi, const char* f, float w) { float x = (float)*v; bool r = sliderF(id, &x, (float)lo, (float)hi, "", w); int n = (int)std::lround(x); r = r && n != *v; if (r) *v = n; textFit(GetWindowDrawList(), GetItemRectMin(), GetItemRectMax(), fmt(f, *v), GetColorU32(ImGuiCol_Text)); return r; }
bool dragPair(const char* id, float* a, float* b, float speed, const char* f, float right) {
    PushID(id); float w = (GetContentRegionAvail().x - px(6) - right) / 2; bool r = dragF("##x", a, speed, 0, 0, f, w, IM_COL32(200, 30, 30, 255)); SameLine(0, px(6)); r |= dragF("##y", b, speed, 0, 0, f, w, IM_COL32(30, 170, 40, 255)); PopID(); return r;
}
bool color3i(const char* id, int* c) {
    PushID(id); float h = GetFrameHeight(), w = (GetContentRegionAvail().x - h - px(5) * 3) / 3; bool r = false; ImU32 st[3] = {IM_COL32(200, 30, 30, 255), IM_COL32(30, 170, 40, 255), IM_COL32(40, 40, 230, 255)};
    for (int i = 0; i < 3; ++i) { PushID(i); SetNextItemWidth(w); r |= DragInt("##c", &c[i], 1, 0, 255, "%d", ImGuiSliderFlags_AlwaysClamp); slide(); stripe(st[i]); PopID(); SameLine(0, px(5)); }
    float f[3] = {c[0] / 255.f, c[1] / 255.f, c[2] / 255.f}; if (ColorButton("##b", ImVec4(f[0], f[1], f[2], 1), ImGuiColorEditFlags_NoTooltip, ImVec2(h, h))) OpenPopup("pick");
    if (BeginPopup("pick")) { SetNextItemWidth(px(220)); if (ColorPicker3("##p", f, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_DisplayRGB)) { for (int i = 0; i < 3; ++i) c[i] = (int)(f[i] * 255 + 0.5f); r = true; } EndPopup(); }
    PopID(); return r;
}
bool combo(const char* id, int* v, const std::vector<const char*>& it, float w) {
    SetNextItemWidth(w == 0 ? -FLT_MIN : w); bool r = false; if (BeginCombo(id, *v >= 0 && *v < (int)it.size() ? it[(size_t)*v] : "", ImGuiComboFlags_HeightLarge)) { for (int i = 0; i < (int)it.size(); ++i) if (Selectable(it[(size_t)i], i == *v, 0, ImVec2(0, px(26)))) { *v = i; r = true; } EndCombo(); } return r;
}
bool stepper(const char* id, int* v, int lo, int hi) {
    PushID(id); int o = *v; float h = GetFrameHeight(); PushItemFlag(ImGuiItemFlags_ButtonRepeat, true); if (button("-", ImVec2(h, 0))) --*v; SameLine(0, px(4)); PopItemFlag(); SetNextItemWidth(px(44)); InputInt("##v", v, 0, 0); SameLine(0, px(4)); PushItemFlag(ImGuiItemFlags_ButtonRepeat, true); if (button("+", ImVec2(h, 0))) ++*v; PopItemFlag(); *v = std::clamp(*v, lo, hi); PopID(); return *v != o;
}
bool splitter(const char* id, bool vert, float* v, float lo, float hi, float sign) {
    ImVec2 a = GetContentRegionAvail(), sz = vert ? ImVec2(px(8), a.y) : ImVec2(a.x, px(8)); ImVec2 p = GetCursorScreenPos(); InvisibleButton(id, sz); wantDrag(); bool ac = IsItemActive(); if (ac) { ImVec2 d = GetIO().MouseDelta; *v = std::clamp(*v + (vert ? d.x : d.y) * sign / app.S, lo, std::max(lo, hi)); }
    ImDrawList* dl = GetWindowDrawList(); Theme& t = app.set.theme; ImU32 c = ac ? col3(t.accent, 1, 1.4f) : col3(t.border, 1, 1.1f); ImVec2 m(p.x + sz.x / 2, p.y + sz.y / 2); if (vert) dl->AddRectFilled(ImVec2(m.x - px(2), p.y), ImVec2(m.x + px(2), p.y + sz.y), c); else dl->AddRectFilled(ImVec2(p.x, m.y - px(2)), ImVec2(p.x + sz.x, m.y + px(2)), c);
    for (int i = -1; i <= 1; ++i) dl->AddCircleFilled(vert ? ImVec2(m.x, m.y + i * px(8)) : ImVec2(m.x + i * px(8), m.y), px(1.6f), col3(t.text, 0.8f)); return ac;
}
bool beginModal(const char* title, bool* open, ImVec2 size, bool closable) {
    if (!*open) return false; if (!IsPopupOpen(title)) OpenPopup(title);
    ImVec2 mx(app.screen.x - px(16), app.screen.y - px(12) - app.kbHeight * 0); ImVec2 z(std::min(px(size.x), mx.x), size.y ? std::min(px(size.y), mx.y) : 0); SetNextWindowSize(z, ImGuiCond_Always); if (!size.y) SetNextWindowSizeConstraints(ImVec2(z.x, 0), ImVec2(z.x, mx.y)); SetNextWindowPos(ImVec2(app.screen.x / 2, app.screen.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    PushStyleColor(ImGuiCol_PopupBg, col3(app.set.theme.panel, 0.97f, 1.25f)); PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::floor(px(14)), std::floor(px(12)))); bool r = BeginPopupModal(title, closable ? open : nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | (size.y ? 0 : ImGuiWindowFlags_AlwaysAutoResize)); PopStyleVar(); PopStyleColor(); if (r && app.back > 0 && GetCurrentContext()->OpenPopupStack.back().Window == GetCurrentWindow()) { app.back = 0; if (closable) *open = false; }
    if (r && !*open) CloseCurrentPopup(); return r;
}
void endModal() { EndPopup(); }
bool confirmBox(const char* title, bool* open, const std::string& text, const char* yes, Btn st) { bool r = false; if (beginModal(title, open, ImVec2(430, 0), false)) { TextWrapped("%s", text.c_str()); separator(); if (button(yes, px(150, 34), st)) { r = true; *open = false; } SameLine(); if (button("Cancel", px(110, 34))) *open = false; if (!*open) CloseCurrentPopup(); endModal(); } return r; }
void fitImage(ImDrawList* dl, Tex* t, ImVec2 a, ImVec2 b, ImVec2 u0, ImVec2 u1, ImU32 col) {
    if (!t || !t->ok()) return; float iw = t->w * (u1.x - u0.x), ih = t->h * (u1.y - u0.y); if (iw <= 0 || ih <= 0) return; float k = std::min((b.x - a.x) / iw, (b.y - a.y) / ih); ImVec2 z(iw * k, ih * k), p(a.x + (b.x - a.x - z.x) / 2, a.y + (b.y - a.y - z.y) / 2); dl->AddImage(t->ref(), p, ImVec2(p.x + z.x, p.y + z.y), u0, u1, col);
}
void checker(ImDrawList* dl, ImVec2 a, ImVec2 b) { dl->PushClipRect(a, b, true); dl->AddRectFilled(a, b, IM_COL32(38, 42, 50, 255)); float c = px(10); int j = 0; for (float y = a.y; y < b.y; y += c, ++j) for (float x = a.x + (j & 1) * c; x < b.x; x += c * 2) dl->AddRectFilled(ImVec2(x, y), ImVec2(x + c, y + c), IM_COL32(54, 59, 70, 255)); dl->PopClipRect(); }
void drawFolder(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c) { float w = b.x - a.x, h = b.y - a.y; dl->AddRectFilled(a, ImVec2(a.x + w * 0.42f, a.y + h * 0.4f), c, h * 0.08f); dl->AddRectFilled(ImVec2(a.x, a.y + h * 0.2f), b, c, h * 0.08f); }
bool tile(const char* id, ImVec2 size, bool sel, Tex* t, ImVec2 u1, const std::string& text, ImVec2 u0) {
    ImVec2 p = GetCursorScreenPos(), q(p.x + size.x, p.y + size.y); bool r = InvisibleButton(id, size, ImGuiButtonFlags_AllowOverlap), h = IsItemHovered(); ImDrawList* dl = GetWindowDrawList(); Theme& th = app.set.theme; if (sel || h) { dl->AddRectFilled(p, q, sel ? col3(th.accent, 0.42f) : col3(th.secondary, 0.5f), px(4)); } dl->AddRect(p, q, sel ? col3(th.accent, 1, 1.5f) : col3(th.border, 0.75f), px(4));
    float th2 = GetFontSize() + px(8); if (t) fitImage(dl, t, ImVec2(p.x + px(6), p.y + px(5)), ImVec2(q.x - px(6), q.y - th2), u0, u1); textFit(dl, ImVec2(p.x + px(4), q.y - th2), ImVec2(q.x - px(4), q.y - px(2)), text, GetColorU32(ImGuiCol_Text)); return r;
}
int reorderList(const char* id, int n, int* sel, const std::function<std::string(int)>& name, const std::function<bool(int)>& canDel, const std::function<void(int, int)>& move, float h, const std::function<ImU32(int)>& tint) {
    int del = -1; PushID(id); BeginChild("list", ImVec2(0, h), ImGuiChildFlags_Borders); float rh = px(27), x = GetFrameHeight() * 0.86f; static ImGuiID dragId = 0; static int dragI = -1; ImGuiID me = GetID("list"); ImVec2 top = GetCursorScreenPos();
    for (int i = 0; i < n; ++i) {
        PushID(i); ImVec2 p = GetCursorScreenPos(); float w = GetContentRegionAvail().x - (canDel(i) ? x + px(4) : 0); ImDrawList* dl = GetWindowDrawList(); bool grip = false;
        SetNextItemAllowOverlap(); if (InvisibleButton("row", ImVec2(w, rh), ImGuiButtonFlags_AllowOverlap)) *sel = i; bool hov = IsItemHovered(); if (IsItemActivated() && GetIO().MousePos.x < p.x + px(26)) { dragId = me; dragI = i; } if (dragId == me && dragI == i && IsItemActive()) { wantDrag(); grip = true; }
        Theme& t = app.set.theme; bool s = *sel == i; dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rh), s ? col3(t.accent) : col3(t.inputBg, 1, hov ? 1.6f : 1.15f), px(3)); dl->AddRect(p, ImVec2(p.x + w, p.y + rh), s || grip ? col3(t.accent, 1, 1.45f) : col3(t.border, 0.8f), px(3)); for (int k = 0; k < 6; ++k) dl->AddCircleFilled(ImVec2(p.x + px(8) + (k & 1) * px(5), p.y + rh / 2 + (k / 2 - 1) * px(5)), px(1.3f), GetColorU32(ImGuiCol_TextDisabled)); textFit(dl, ImVec2(p.x + px(22), p.y), ImVec2(p.x + w - px(6), p.y + rh), name(i), tint ? tint(i) : GetColorU32(ImGuiCol_Text));
        if (canDel(i)) { SameLine(0, px(4)); if (button("X", ImVec2(x, rh), B_DNG)) del = i; } PopID();
    }
    if (dragId == me && dragI >= 0) { if (!IsMouseDown(0)) dragI = -1; else { int j = std::clamp((int)((GetIO().MousePos.y - top.y) / (rh + GetStyle().ItemSpacing.y)), 0, n - 1); if (j != dragI && n > 0) { move(dragI, j); if (*sel == dragI) *sel = j; else if (*sel == j) *sel = dragI; SetActiveID(GetIDWithSeed("row", nullptr, GetIDWithSeed(j, GetCurrentWindow()->ID)), GetCurrentWindow()); dragI = j; } } }
    EndChild(); PopID(); return del;
}

// ---- táctil ------------------------------------------------------------------------
static struct { ImVec2 start, last, vel, p0, p1; double t0 = 0, tl = 0; bool down = false, moved = false, lp = false, two = false, up = false; ImGuiWindow* scroll = nullptr; ImVec2 inertia; ImGuiWindow* iw = nullptr; ImGuiID pre = 0; float dist = 0; ImVec2 accPan; float accPinch = 1; ImVec2 pendingScroll; } T;
void touchEvent(int act, int n, const float* xy) {
    ImGuiIO& io = GetIO(); io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen); ImVec2 p(xy[0], xy[1]); double t = now();
    if (act == 0 && n == 1) { T.pre = GetCurrentContext()->ActiveId; T.start = T.last = p; T.t0 = T.tl = t; T.down = true; T.moved = T.lp = T.two = false; T.scroll = nullptr; T.inertia = T.vel = ImVec2(0, 0); g_dragItem = 0; touch.count = 1; io.AddMousePosEvent(p.x, p.y); io.AddMouseButtonEvent(0, true); return; }
    if (n >= 2) {
        ImVec2 q(xy[2], xy[3]), m((p.x + q.x) / 2, (p.y + q.y) / 2); float d = std::max(1.0f, std::hypot(p.x - q.x, p.y - q.y));
        if (!T.two) { T.two = true; T.moved = true; if (GetIO().MouseDown[0]) { ClearActiveID(); io.AddMouseButtonEvent(0, false); } } else if (act == 1) { T.accPan.x += m.x - T.last.x; T.accPan.y += m.y - T.last.y; T.accPinch *= d / T.dist; }
        T.last = m; T.dist = d; touch.count = 2; touch.mid = m; if (act != 2) return;
    }
    if (act == 1 && !T.two) { float dt = (float)std::max(0.001, t - T.tl); ImVec2 d(p.x - T.last.x, p.y - T.last.y); T.vel = ImVec2(T.vel.x * 0.6f + d.x / dt * 0.4f, T.vel.y * 0.6f + d.y / dt * 0.4f); if (std::hypot(p.x - T.start.x, p.y - T.start.y) > px(9)) T.moved = true; if (touch.scrolling) { T.pendingScroll.x += d.x; T.pendingScroll.y += d.y; } T.last = p; T.tl = t; io.AddMousePosEvent(p.x, p.y); }
    if ((act == 2 || act == 3) && (n <= 1 || act == 3)) { if (T.down && !T.two) { if (act == 3) ClearActiveID(); io.AddMouseButtonEvent(0, false); } if (T.lp) io.AddMouseButtonEvent(1, false); if (touch.scrolling && t - T.tl < 0.06) { T.inertia = T.vel; T.iw = T.scroll; } T.down = false; T.up = true; touch.count = 0; touch.scrolling = false; T.scroll = nullptr; }
}
static ImGuiWindow* scrollable(ImGuiWindow* w, bool vert) { while (w) { if (vert ? w->ScrollMax.y > 0 : w->ScrollMax.x > 0) if (!(w->Flags & ImGuiWindowFlags_NoScrollWithMouse)) return w; if (!(w->Flags & ImGuiWindowFlags_ChildWindow)) return nullptr; w = w->ParentWindow; } return nullptr; }
void touchFrame() {   // después de NewFrame
    ImGuiContext& g = *GetCurrentContext(); touch.pan = T.accPan; touch.pinch = T.accPinch; T.accPan = ImVec2(0, 0); T.accPinch = 1; touch.longPress = false;
    if (T.up) { static int f = 0; if (++f > 2) { GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX); T.up = false; f = 0; } }
    ImGuiID act = g.ActiveId; bool blocked = act && act == g_dragItem;
    if (T.down && !T.two && T.moved && !touch.scrolling && !blocked && !T.lp && !g.DragDropActive) {
        ImVec2 d(T.last.x - T.start.x, T.last.y - T.start.y); bool vert = std::fabs(d.y) >= std::fabs(d.x); bool scroller = act && g.ActiveIdWindow && (act == GetWindowScrollbarID(g.ActiveIdWindow, ImGuiAxis_Y) || act == GetWindowScrollbarID(g.ActiveIdWindow, ImGuiAxis_X));
        bool edit = act && g.InputTextState.ID == act && T.pre == act, slide = act && !vert && act == g_slideItem;
        if (!scroller && !edit && !slide) { ImGuiWindow* w = scrollable(g.HoveredWindow ? g.HoveredWindow : g.ActiveIdWindow, vert); if (w) { ClearActiveID(); touch.scrolling = true; T.scroll = w; T.pendingScroll = d; } }
    }
    if (touch.scrolling && T.scroll) { SetScrollX(T.scroll, T.scroll->Scroll.x - T.pendingScroll.x); ImGuiWindow* y = scrollable(T.scroll, true); if (y) SetScrollY(y, y->Scroll.y - T.pendingScroll.y); T.pendingScroll = ImVec2(0, 0); }
    if (touch.count == 2 && g.HoveredWindow && (touch.pan.x || touch.pan.y)) { ImGuiWindow* y = scrollable(g.HoveredWindow, true); if (y) SetScrollY(y, y->Scroll.y - touch.pan.y); }
    if (T.iw && (std::fabs(T.inertia.x) > 20 || std::fabs(T.inertia.y) > 20)) { float dt = g.IO.DeltaTime; bool alive = false; for (ImGuiWindow* w : g.Windows) if (w == T.iw && w->WasActive) alive = true; if (alive) { SetScrollX(T.iw, T.iw->Scroll.x - T.inertia.x * dt); ImGuiWindow* y = scrollable(T.iw, true); if (y) SetScrollY(y, y->Scroll.y - T.inertia.y * dt); } float k = std::exp(-3.2f * dt); T.inertia.x *= k; T.inertia.y *= k; if (!alive) T.iw = nullptr; } else T.iw = nullptr;
    if (T.down && !T.two && !T.moved && !T.lp && now() - T.t0 > 0.45 && !blocked && !(act && g.InputTextState.ID == act)) { T.lp = true; touch.longPress = true; ClearActiveID(); GetIO().AddMouseButtonEvent(0, false); GetIO().AddMouseButtonEvent(1, true); }
}

// ---- lienzo -------------------------------------------------------------------------
static ImRect g_pad; bool overPad() { return g_pad.Contains(GetIO().MousePos); }
bool beginCanvas(const char* id, Canvas& v, ImVec2 size, bool grid) {
    v.a = GetCursorScreenPos(); v.b = ImVec2(v.a.x + size.x, v.a.y + size.y); v.c = ImVec2((v.a.x + v.b.x) / 2, (v.a.y + v.b.y) / 2); ImDrawList* dl = GetWindowDrawList(); Theme& t = app.set.theme; dl->AddRectFilled(v.a, v.b, col3(t.inputBg, 1, 0.75f), px(4)); SetNextItemAllowOverlap(); InvisibleButton(id, size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_AllowOverlap); wantDrag();
    dl->PushClipRect(v.a, v.b, true); if (grid) { float st = 100; while (st * v.zoom < px(22)) st *= 2; ImVec2 w0 = v.toWorld(v.a), w1 = v.toWorld(v.b); for (float x = std::floor(w0.x / st) * st; x < w1.x; x += st) { float s = v.toScreen(x, 0).x; dl->AddLine(ImVec2(s, v.a.y), ImVec2(s, v.b.y), x == 0 ? col3(t.accent, 0.9f) : col3(t.grid, 0.8f, 1.6f)); } for (float y = std::floor(w0.y / st) * st; y < w1.y; y += st) { float s = v.toScreen(0, y).y; dl->AddLine(ImVec2(v.a.x, s), ImVec2(v.b.x, s), y == 0 ? col3(t.accent, 0.9f) : col3(t.grid, 0.8f, 1.6f)); } }
    g_pad = ImRect(0, 0, 0, 0); return true;
}
void canvasNav(Canvas& v, bool emptyDrag) {
    ImGuiIO& io = GetIO(); bool over = ImRect(v.a, v.b).Contains(touch.count == 2 ? touch.mid : io.MousePos) && IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem | ImGuiHoveredFlags_ChildWindows);
    auto zoomAt = [&](ImVec2 p, float k) { ImVec2 w = v.toWorld(p); v.zoom = std::clamp(v.zoom * k, px(0.04f), px(8)); ImVec2 n = v.toWorld(p); v.pan.x += w.x - n.x; v.pan.y += w.y - n.y; };
    if (over && touch.count == 2) { v.pan.x -= touch.pan.x / v.zoom; v.pan.y -= touch.pan.y / v.zoom; if (touch.pinch != 1) zoomAt(touch.mid, touch.pinch); return; }
    if (over && io.MouseWheel != 0) zoomAt(io.MousePos, std::pow(1.12f, io.MouseWheel)); if (IsItemActive() && (emptyDrag || IsMouseDown(1) || IsMouseDown(2))) { v.pan.x -= io.MouseDelta.x / v.zoom; v.pan.y -= io.MouseDelta.y / v.zoom; }
    if (over && !io.WantTextInput) { float s = 600 * app.dt / std::max(v.zoom / app.S, 0.05f) * 0.5f; if (IsKeyDown(ImGuiKey_A)) v.pan.x -= s; if (IsKeyDown(ImGuiKey_D) && !io.KeyCtrl) v.pan.x += s; if (IsKeyDown(ImGuiKey_W)) v.pan.y -= s; if (IsKeyDown(ImGuiKey_S) && !io.KeyCtrl) v.pan.y += s; if (IsKeyDown(ImGuiKey_Q)) zoomAt(v.c, 1 - app.dt); if (IsKeyDown(ImGuiKey_E)) zoomAt(v.c, 1 + app.dt); }
}
bool cornerButton(const char* id, ImVec2 p, const char* text, bool on) {
    ImVec2 keep = GetCursorScreenPos(); SetCursorScreenPos(p); float s = px(38); PushItemFlag(ImGuiItemFlags_ButtonRepeat, id[0] == 'r'); InvisibleButton(id, ImVec2(s, s)); PopItemFlag(); bool r = IsItemActivated() || (id[0] == 'r' && IsItemActive() && IsMouseClicked(0, ImGuiInputFlags_Repeat)); if (id[0] != 'r') r = IsItemDeactivated() && IsItemHovered(); if (IsItemActive()) g_dragItem = GetItemID();
    ImDrawList* dl = GetWindowDrawList(); Theme& t = app.set.theme; bool a = IsItemActive(); dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s), on || a ? col3(t.accent, 0.92f) : col3(t.secondary, 0.72f), px(6)); dl->AddRect(p, ImVec2(p.x + s, p.y + s), col3(t.border, 0.9f, 1.4f), px(6)); ImVec2 c(p.x + s / 2, p.y + s / 2); float k = px(7); ImU32 w = GetColorU32(ImGuiCol_Text);
    if (!strcmp(text, "<")) dl->AddTriangleFilled(ImVec2(c.x - k, c.y), ImVec2(c.x + k * 0.7f, c.y - k), ImVec2(c.x + k * 0.7f, c.y + k), w); else if (!strcmp(text, ">")) dl->AddTriangleFilled(ImVec2(c.x + k, c.y), ImVec2(c.x - k * 0.7f, c.y + k), ImVec2(c.x - k * 0.7f, c.y - k), w); else if (!strcmp(text, "^")) dl->AddTriangleFilled(ImVec2(c.x, c.y - k), ImVec2(c.x + k, c.y + k * 0.7f), ImVec2(c.x - k, c.y + k * 0.7f), w); else if (!strcmp(text, "v")) dl->AddTriangleFilled(ImVec2(c.x, c.y + k), ImVec2(c.x - k, c.y - k * 0.7f), ImVec2(c.x + k, c.y - k * 0.7f), w);
    else if (!strcmp(text, "[]")) { for (int i = 0; i < 4; ++i) { float sx = i & 1 ? 1.f : -1.f, sy = i & 2 ? 1.f : -1.f; ImVec2 q(c.x + sx * k * 1.2f, c.y + sy * k * 1.2f); dl->AddLine(q, ImVec2(q.x - sx * k, q.y), w, px(2)); dl->AddLine(q, ImVec2(q.x, q.y - sy * k), w, px(2)); } } else textFit(dl, p, ImVec2(p.x + s, p.y + s), text, w);
    SetCursorScreenPos(keep); return r;
}
Pad drawPad(const char* id, Canvas& v) {   // cruceta para mover de 1 en 1 (o de 10 en 10) y zoom
    Pad r; if (!app.set.dpad || v.b.y - v.a.y < px(150) || v.b.x - v.a.x < px(250)) return r; PushID(id); static bool fast = false; float s = px(38), g = px(4); ImVec2 o(v.b.x - (s * 3 + g * 2) - px(8), v.b.y - (s * 2 + g) - px(8)); if (cornerButton("rL", ImVec2(o.x, o.y + s + g), "<")) r.dx = -1; if (cornerButton("rD", ImVec2(o.x + s + g, o.y + s + g), "v")) r.dy = 1; if (cornerButton("rR", ImVec2(o.x + (s + g) * 2, o.y + s + g), ">")) r.dx = 1; if (cornerButton("rU", ImVec2(o.x + s + g, o.y), "^")) r.dy = -1; if (cornerButton("f", o, fast ? "x10" : "x1", fast)) fast = !fast; if (cornerButton("full", ImVec2(o.x + (s + g) * 2, o.y), "[]", app.focusCanvas)) app.focusCanvas = !app.focusCanvas;
    r.fast = fast; if (fast) { r.dx *= 10; r.dy *= 10; } g_pad = ImRect(o, v.b); PopID(); return r;
}
