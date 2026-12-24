#pragma once
// Lo que cambia entre iOS y el banco de pruebas de escritorio.
#include <functional>
#include <string>
#include <vector>

namespace plat {
struct Paths {
    std::string root;      // carpeta de mods: Documents (en la app Archivos: En mi iPhone > NitaStudio)
    std::string cache;     // temporales
    std::string res;       // recursos que vienen con la app
    std::string ffmpeg = "ffmpeg";
};
extern Paths paths;

void setClipboard(const char* text);
std::string getClipboard();
void showKeyboard(bool show);
void pickFile(const char* mime, std::function<void(std::string)> done);  // app Archivos; copia a cache ("folder": copia la carpeta entera a root)
void shareFile(const std::string& path);   // una carpeta se comparte como .zip
void toast(const std::string& text);
bool readAsset(const std::string& name, std::string& out);
void quit();
void keepAwake(bool on);
}
