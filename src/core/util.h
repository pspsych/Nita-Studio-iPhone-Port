#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "../third_party/json.hpp"

namespace fs = std::filesystem;
using json = nlohmann::json;
using Bytes = std::vector<uint8_t>;

std::string lower(std::string s);
std::string trim(const std::string& s);
bool endsWith(const std::string& s, const char* suffix);      // sin distinguir mayúsculas
bool contains(const std::string& s, const std::string& what); // sin distinguir mayúsculas
std::string ext(const std::string& path);                     // ".png", en minúsculas
std::string stem(const std::string& path);
std::string fname(const std::string& path);
std::string dirOf(const std::string& path);
std::string join(const std::string& a, const std::string& b);
std::string fmt(const char* f, ...);
std::vector<std::string> splitCsv(const std::string& s);
bool exists(const std::string& p);
bool isDir(const std::string& p);
uint64_t fileSize(const std::string& p);
int64_t mtime(const std::string& p);
bool readFile(const std::string& p, Bytes& out);
bool readText(const std::string& p, std::string& out);
bool writeFile(const std::string& p, const void* data, size_t n);  // escribe aparte y luego reemplaza
bool writeText(const std::string& p, const std::string& s);
bool loadJson(const std::string& p, json& out);
bool saveJson(const std::string& p, const json& j);                // 4 espacios, como el original
bool mkdirs(const std::string& p);
bool copyAny(const std::string& from, const std::string& to);
bool removeAny(const std::string& p);
bool moveAny(const std::string& from, const std::string& to);
std::string uniquePath(const std::string& p);
std::string tempPath(const std::string& suffix);
std::string safeId(const std::string& name, const std::string& fallback);
const char* nameError(const std::string& name);                    // nullptr si vale como nombre de archivo
double now();

// FFmpeg. iOS no permite abrir otros programas: fflib.cpp hace el mismo trabajo dentro de la app, en otro hilo,
// entendiendo las mismas órdenes que la versión de línea de comandos.
struct Proc {
    struct Task; std::shared_ptr<Task> task;
    bool start(const std::vector<std::string>& args, bool wantOut);
    long read(void* buf, size_t n);          // stdout
    std::string tail;                        // final de stderr
    int wait();
    void kill();
    ~Proc() { kill(); }
};
std::string packPath(const std::string& p);     // rutas guardadas: la carpeta de la app cambia de sitio al actualizarla
std::string unpackPath(const std::string& p);
int runProc(const std::vector<std::string>& args, std::string* log = nullptr, Bytes* out = nullptr);
