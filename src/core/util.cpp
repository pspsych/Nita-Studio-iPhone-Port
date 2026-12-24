#include "util.h"
#include "platform.h"
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdarg>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#define STAT_MTIM st_mtimespec
#else
#define STAT_MTIM st_mtim
#endif

namespace plat { Paths paths; }

std::string lower(std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}
bool endsWith(const std::string& s, const char* suf) {
    size_t n = strlen(suf);
    return s.size() >= n && lower(s.substr(s.size() - n)) == suf;
}
bool contains(const std::string& s, const std::string& w) { return lower(s).find(lower(w)) != std::string::npos; }
std::string fname(const std::string& p) { size_t i = p.find_last_of('/'); return i == std::string::npos ? p : p.substr(i + 1); }
std::string dirOf(const std::string& p) { size_t i = p.find_last_of('/'); return i == std::string::npos ? "" : p.substr(0, i); }
std::string ext(const std::string& p) { std::string f = fname(p); size_t i = f.rfind('.'); return i == std::string::npos || i == 0 ? "" : lower(f.substr(i)); }
std::string stem(const std::string& p) { std::string f = fname(p); size_t i = f.rfind('.'); return i == std::string::npos || i == 0 ? f : f.substr(0, i); }
std::string join(const std::string& a, const std::string& b) { return a.empty() ? b : b.empty() ? a : a.back() == '/' ? a + b : a + "/" + b; }
std::string fmt(const char* f, ...) {
    va_list a; va_start(a, f); va_list b; va_copy(b, a);
    int n = vsnprintf(nullptr, 0, f, a); va_end(a);
    std::string s((size_t)std::max(n, 0), '\0'); vsnprintf(&s[0], s.size() + 1, f, b); va_end(b);
    return s;
}
std::vector<std::string> splitCsv(const std::string& s) {
    std::vector<std::string> out; size_t i = 0;
    while (i <= s.size()) {
        size_t c = s.find(',', i); std::string t = trim(s.substr(i, c == std::string::npos ? c : c - i));
        if (!t.empty()) out.push_back(t);
        if (c == std::string::npos) break;
        i = c + 1;
    }
    return out;
}
bool exists(const std::string& p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0; }
bool isDir(const std::string& p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
uint64_t fileSize(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 ? (uint64_t)st.st_size : 0; }
int64_t mtime(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 ? (int64_t)st.st_mtime * 1000 + st.STAT_MTIM.tv_nsec / 1000000 : 0; }
bool readFile(const std::string& p, Bytes& out) {
    FILE* f = fopen(p.c_str(), "rb"); if (!f) return false;
    struct stat st; if (fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode)) { fclose(f); return false; }
    out.resize((size_t)st.st_size); size_t n = out.empty() ? 0 : fread(out.data(), 1, out.size(), f); fclose(f);
    return n == out.size();
}
bool readText(const std::string& p, std::string& out) { Bytes b; if (!readFile(p, b)) return false; out.assign(b.begin(), b.end()); return true; }
bool writeFile(const std::string& p, const void* data, size_t n) {
    std::string t = p + ".tmp~";
    FILE* f = fopen(t.c_str(), "wb"); if (!f) return false;
    bool ok = n == 0 || fwrite(data, 1, n, f) == n; ok = fclose(f) == 0 && ok;
    if (ok && rename(t.c_str(), p.c_str()) == 0) return true;
    remove(t.c_str()); return false;
}
bool writeText(const std::string& p, const std::string& s) { return writeFile(p, s.data(), s.size()); }
bool loadJson(const std::string& p, json& out) {
    std::string s; if (!readText(p, s)) return false;
    out = json::parse(s, nullptr, false, true); return !out.is_discarded();
}
bool saveJson(const std::string& p, const json& j) { return writeText(p, j.dump(4, ' ', false, json::error_handler_t::replace)); }
bool mkdirs(const std::string& p) { std::error_code e; fs::create_directories(p, e); return isDir(p); }
bool copyAny(const std::string& a, const std::string& b) {
    std::error_code e; mkdirs(dirOf(b)); fs::copy(a, b, fs::copy_options::recursive | fs::copy_options::overwrite_existing, e); return !e;
}
bool removeAny(const std::string& p) { std::error_code e; fs::remove_all(p, e); return !e && !exists(p); }
bool moveAny(const std::string& a, const std::string& b) {
    mkdirs(dirOf(b)); if (rename(a.c_str(), b.c_str()) == 0) return true;
    return copyAny(a, b) && removeAny(a);
}
std::string uniquePath(const std::string& p) {
    if (!exists(p)) return p;
    std::string d = dirOf(p), s = isDir(p) ? fname(p) : stem(p), e = isDir(p) ? "" : fname(p).substr(s.size());
    for (int i = 1;; ++i) { std::string c = join(d, s + (i == 1 ? " - Copy" : fmt(" - Copy (%d)", i)) + e); if (!exists(c)) return c; }
}
std::string tempPath(const std::string& suf) { static std::atomic<int> n{0}; mkdirs(plat::paths.cache); return join(plat::paths.cache, fmt("tmp_%d_%d%s", (int)getpid(), n++, suf.c_str())); }
std::string safeId(const std::string& name, const std::string& fb) {
    std::string o; for (unsigned char c : name) { if (isalnum(c) || c == '_' || c == '-') o += (char)tolower(c); else if (c == ' ') o += '-'; }
    return o.empty() ? fb : o;
}
const char* nameError(const std::string& n) {
    if (trim(n).empty()) return "Name cannot be empty.";
    if (n.find_first_of("\\/:*?\"<>|") != std::string::npos) return "Contains invalid characters (\\ / : * ? \" < > |).";
    if (n == "." || n == ".." || n.back() == '.') return "Name cannot be '.' or '..' or end with a dot.";
    return nullptr;
}
double now() { using namespace std::chrono; return duration<double>(steady_clock::now().time_since_epoch()).count(); }

std::string packPath(const std::string& p) { const std::string& r = plat::paths.root; return !r.empty() && p.compare(0, r.size() + 1, r + "/") == 0 ? "@/" + p.substr(r.size() + 1) : p; }
std::string unpackPath(const std::string& p) { return p.compare(0, 2, "@/") == 0 ? plat::paths.root + "/" + p.substr(2) : p; }
int runProc(const std::vector<std::string>& args, std::string* log, Bytes* out) {
    Proc p; if (!p.start(args, out != nullptr)) return -1;
    if (out) { char b[65536]; long n; while ((n = p.read(b, sizeof b)) > 0) out->insert(out->end(), b, b + n); }
    int r = p.wait(); if (log) *log = p.tail; return r;
}
