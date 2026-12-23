// answers the game's own file reads through overlays (see overlay.h).
// works on the exe's import table, so it does not depend on game addresses.
#pragma once

#include "overlay.h"
#include "win.h"

namespace rando {

typedef HANDLE (WINAPI *CreateFileA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI *CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *ReadFile_t)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI *CloseHandle_t)(HANDLE);

struct FileHooks {
  CRITICAL_SECTION lock;
  Config cfg;
  uint64_t seed;
  std::map<std::string, Overlay*> files; // by path. 0 if there is nothing to change
  std::map<HANDLE, const Overlay*> open;
  uint32_t served;
  bool active;
  CreateFileA_t create_a;
  CreateFileW_t create_w;
  ReadFile_t read;
  CloseHandle_t close;
};
FileHooks fh;

struct HandleSource : Source {
  HANDLE h;
  HandleSource(const char *path) { h = fh.create_a(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); }
  ~HandleSource() { if (h != INVALID_HANDLE_VALUE) fh.close(h); }
  uint32_t size() { DWORD hi = 0, lo = GetFileSize(h, &hi); return hi ? 0xFFFFFFFF : lo; }
  bool read(uint32_t off, void *buf, uint32_t len) {
    LARGE_INTEGER to;
    DWORD n = 0;
    to.QuadPart = off;
    return SetFilePointerEx(h, to, 0, FILE_BEGIN) && fh.read(h, buf, len, &n, 0) && n == len;
  }
};

inline Overlay *build_overlay(const std::string &path) {
  size_t slash = path.find_last_of("\\/");
  std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
  bool bsa = path.compare(path.size() - 4, 4, ".bsa") == 0;
  const Config &c = fh.cfg;
  if (bsa ? !(c.voice_lines || c.sound_effects)
          : !(c.text_dialogue || c.text_documents || c.text_quests || c.text_descriptions))
    return 0;

  HandleSource src(path.c_str());
  if (src.h == INVALID_HANDLE_VALUE)
    return 0;
  Overlay *o = new Overlay;
  int voices = 0, sounds = 0, texts = 0;
  // the file name is in the stream name, so a new dlc doesn't change the others
  if (bsa) {
    if (c.voice_lines)
      voices = shuffle_sounds(src, "sound\\voice\\", c.voice_keep_speaker, true, c.safe_story ? "cg0" : "", Rng(fh.seed, ("voice" + name).c_str()), *o);
    if (c.sound_effects)
      sounds = shuffle_sounds(src, "sound\\fx\\", false, false, "", Rng(fh.seed, ("fx" + name).c_str()), *o);
  } else {
    TextSpots spots;
    const int on[TEXT_KINDS] = { c.text_dialogue, c.text_dialogue, c.text_documents, c.text_quests, c.text_descriptions };
    static const char *const stream[TEXT_KINDS] = { "line", "prompt", "document", "quest", "desc" };
    if (read_esm(src, spots))
      for (int k = 0 ; k < TEXT_KINDS ; k++)
        if (on[k])
          texts += shuffle_text(spots[k], Rng(fh.seed, (stream[k] + name).c_str()), *o);
  }
  if (o->patches.empty()) {
    delete o;
    return 0;
  }
  o->finish();
  log("%s: shuffled %d voice lines, %d sound effects, %d texts", name.c_str(), voices, sounds, texts);
  if (o->kept)
    log("%s: %d childhood voice lines left alone", name.c_str(), o->kept);
  return o;
}

inline void track(const std::string &raw, DWORD access, HANDLE h) {
  if (h == INVALID_HANDLE_VALUE || !fh.active)
    return;
  DWORD err = GetLastError();
  std::string path = lower(raw), ext = path.size() > 4 ? path.substr(path.size() - 4) : "";
  EnterCriticalSection(&fh.lock);
  fh.open.erase(h);
  if (!(access & GENERIC_WRITE) && (ext == ".bsa" || ext == ".esm" || ext == ".esp")) {
    auto it = fh.files.find(path);
    if (it == fh.files.end())
      it = fh.files.insert({ path, build_overlay(path) }).first;
    if (it->second)
      fh.open[h] = it->second;
  }
  LeaveCriticalSection(&fh.lock);
  SetLastError(err);
}

HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD how, DWORD flags, HANDLE tmpl) {
  HANDLE h = fh.create_a(name, access, share, sa, how, flags, tmpl);
  track(name ? name : "", access, h);
  return h;
}

HANDLE WINAPI my_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD how, DWORD flags, HANDLE tmpl) {
  HANDLE h = fh.create_w(name, access, share, sa, how, flags, tmpl);
  char path[MAX_PATH * 2] = "";
  if (name)
    WideCharToMultiByte(CP_ACP, 0, name, -1, path, sizeof(path) - 1, 0, 0);
  track(path, access, h);
  return h;
}

// the game may read in blocks, so a line can start anywhere in a read. then
// its neighbors are in there too: only the first few are worth a log entry
inline void log_voice(const Overlay &o, uint32_t pos, uint32_t n) {
  int left = 3;
  for (auto s = o.sounds.lower_bound(pos) ; s != o.sounds.end() && s->first - pos < n && left-- ; ++s)
    log("voice%s: %s", s->first == pos ? "" : " (in block)", s->second.c_str());
}

BOOL WINAPI my_ReadFile(HANDLE h, LPVOID buf, DWORD len, LPDWORD got, LPOVERLAPPED ov) {
  const Overlay *o = 0;
  EnterCriticalSection(&fh.lock);
  auto it = fh.open.find(h);
  if (it != fh.open.end())
    o = it->second;
  LeaveCriticalSection(&fh.lock);
  if (!o)
    return fh.read(h, buf, len, got, ov);

  LARGE_INTEGER pos, zero;
  zero.QuadPart = 0;
  if (ov) {
    pos.LowPart = ov->Offset;
    pos.HighPart = ov->OffsetHigh;
  } else if (!SetFilePointerEx(h, zero, &pos, FILE_CURRENT))
    return fh.read(h, buf, len, got, ov);

  DWORD n = 0;
  BOOL ok = fh.read(h, buf, len, &n, ov);
  DWORD err = GetLastError();
  if (got)
    *got = n;
  if (ok) {
    if (fh.cfg.log_voices && !o->sounds.empty() && !pos.HighPart)
      log_voice(*o, pos.LowPart, n);
    uint32_t changed = o->apply(pos.QuadPart, (char*)buf, n);
    if (changed && InterlockedExchangeAdd((LONG*)&fh.served, changed) == 0)
      log("the game is reading shuffled files"); // so we know the hooks work
  }
  SetLastError(err);
  return ok;
}

BOOL WINAPI my_CloseHandle(HANDLE h) {
  EnterCriticalSection(&fh.lock);
  fh.open.erase(h);
  LeaveCriticalSection(&fh.lock);
  return fh.close(h);
}

inline void install_file_hooks(const Config &cfg, uint64_t seed) {
  InitializeCriticalSection(&fh.lock);
  fh.cfg = cfg;
  fh.seed = seed;
  HMODULE k = GetModuleHandleA("kernel32.dll");
  fh.create_a = (CreateFileA_t)GetProcAddress(k, "CreateFileA");
  fh.create_w = (CreateFileW_t)GetProcAddress(k, "CreateFileW");
  fh.read = (ReadFile_t)GetProcAddress(k, "ReadFile");
  fh.close = (CloseHandle_t)GetProcAddress(k, "CloseHandle");
  // close first and open last, so nothing is tracked before it can be untracked
  int c = hook_import("CloseHandle", (void*)my_CloseHandle, (void**)&fh.close),
      r = hook_import("ReadFile", (void*)my_ReadFile, (void**)&fh.read),
      w = hook_import("CreateFileW", (void*)my_CreateFileW, (void**)&fh.create_w),
      a = hook_import("CreateFileA", (void*)my_CreateFileA, (void**)&fh.create_a);
  fh.active = c && r && (a || w);
  if (!fh.active)
    log("SKIPPED text and voice lines: file imports not found (%d %d %d %d)", c, r, w, a);
}

} // namespace rando
