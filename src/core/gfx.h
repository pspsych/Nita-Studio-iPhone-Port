#pragma once
#include "formats.h"
#include "SpritemapParser.hpp"
#include "../third_party/imgui/imgui.h"
#include <map>
#include <memory>

struct Tex {
    unsigned id = 0; int w = 0, h = 0;       // w/h: tamaño original (la textura puede estar reducida)
    std::string format; bool failed = false; int lastUsed = 0; int64_t stamp = 0; size_t bytes = 0;
    bool ok() const { return id != 0; }
    ImTextureRef ref() const { return ImTextureRef((ImTextureID)(intptr_t)id); }
};
void uploadTex(Tex& t, const Image& img, int maxSize = 0);
void updateTex(Tex& t, const uint8_t* rgba, int w, int h);
void freeTex(Tex& t);

// Caché de texturas: se decodifica en otro hilo y se sube a la GPU en update().
namespace texcache {
Tex* get(const std::string& path, bool thumb = false);   // nunca nullptr; puede no estar lista todavía
Tex* getNow(const std::string& path);                    // carga en el acto
void drop(const std::string& path);
void clear();
void contextLost();                                      // se perdió el contexto GL
void update();
bool busy();
}

struct Affine { float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0; ImVec2 map(float x, float y) const { return ImVec2(a * x + c * y + tx, b * x + d * y + ty); } };
Affine mul(const Affine& parent, const Affine& child);

// Hoja de sprites: atlas Sparrow (.xml), spritemap de Adobe Animate o imagen suelta.
struct Sheet {
    std::string key, imagePath, xmlPath, folder; int64_t stamp = 0;
    bool isSpritemap = false, hasAtlas = false; Atlas atlas; SpritemapData sm; std::vector<std::string> prefixes;
    Tex* tex() const;
    std::vector<int> frames(const std::string& prefix, const std::vector<int>& indices) const;
    ImVec2 frameSize(const std::string& prefix, int frame) const;    // tamaño lógico del cuadro
    // m lleva del espacio del sprite (esquina superior izquierda en 0,0) a la pantalla.
    // Personaje u objeto animado con las reglas del motor: escala desde el centro, offsets y volteo.
    void drawActor(ImDrawList* dl, const std::string& prefix, const std::vector<int>& frames, int i, ImVec2 pos, float zoom, bool flip, float sx, float sy, ImVec2 off, ImU32 col, bool smooth = true) const;
    bool actorBounds(const std::string& prefix, const std::vector<int>& frames, int i, ImVec2 pos, float zoom, bool flip, float sx, float sy, ImVec2 off, ImVec2& a, ImVec2& b) const;
    void draw(ImDrawList* dl, const std::string& prefix, const std::vector<int>& frames, int i, const Affine& m, ImU32 col, bool smooth = true) const;
};
std::shared_ptr<Sheet> loadSheet(const std::string& image, const std::string& xml, const std::string& folder);
