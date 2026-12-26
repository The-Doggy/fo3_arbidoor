// small windows helpers: log, whole-file reads, pointer checks, hooks.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include "core.h"

namespace rando {

// what FOSE gets to see, and how copies of this mod find each other
#define MOD_NAME "FO3frando3"

#define ARB_LOG  "frando3.log"
#define ARB_INI  "frando3.ini"
#define ARB_SEED "frando3.seed"
// from when it was still called arbidoor
#define OLD_INI  "arbidoor.ini"
#define OLD_SEED "arbidoor.seed"

inline void write_file(const char *name, const char *text, DWORD how) {
  HANDLE f = CreateFileA(name, how == OPEN_ALWAYS ? FILE_APPEND_DATA : GENERIC_WRITE,
                         FILE_SHARE_READ, 0, how, FILE_ATTRIBUTE_NORMAL, 0);
  if (f == INVALID_HANDLE_VALUE)
    return;
  DWORD n;
  WriteFile(f, text, strlen(text), &n, 0);
  CloseHandle(f);
}

inline std::string read_file(const char *name) {
  std::string s;
  HANDLE f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (f == INVALID_HANDLE_VALUE)
    return s;
  char buf[1024];
  DWORD n = 0;
  while (ReadFile(f, buf, sizeof(buf), &n, 0) && n > 0)
    s.append(buf, n);
  CloseHandle(f);
  return s;
}

// everything the randomizer does or refuses to do ends up in frando3.log
inline void log(const char *fmt, ...) {
  char buf[600];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
  va_end(ap);
  if (n < 0 || n > (int)sizeof(buf) - 3)
    n = sizeof(buf) - 3;
  buf[n] = '\r';
  buf[n + 1] = '\n';
  buf[n + 2] = 0;
  write_file(ARB_LOG, buf, OPEN_ALWAYS);
}

// other copies of this mod next to this one, whatever they are called. two at
// once shuffle everything twice, and older ones don't know about each other
inline std::string other_copies() {
  char path[MAX_PATH] = "";
  HMODULE me = 0;
  if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          (LPCSTR)&other_copies, &me) || !GetModuleFileNameA(me, path, sizeof(path)))
    return "";
  std::string full = path, dir = full.substr(0, full.find_last_of("\\/") + 1),
              own = lower(full.substr(dir.size())), found;
  WIN32_FIND_DATAA f;
  HANDLE h = FindFirstFileA((dir + "*.dll").c_str(), &f);
  if (h == INVALID_HANDLE_VALUE)
    return "";
  // the names versions gave themselves, see FOSEPlugin_Query. the old one is in
  // two parts so an old version doesn't find it here and ask to delete this one
  std::string old = "FO3arbi";
  old += "door";
  do {
    if (lower(f.cFileName) == own)
      continue;
    std::string dll = read_file((dir + f.cFileName).c_str());
    if (dll.find(MOD_NAME) != std::string::npos || dll.find(old) != std::string::npos)
      found += (found.empty() ? "" : ", ") + std::string(f.cFileName);
  } while (FindNextFileA(h, &f));
  FindClose(h);
  return found;
}

inline bool readable(const void *p, size_t len) {
  const char *at = (const char*)p, *end = at + len;
  if (at < (const char*)0x10000 || end < at)
    return false;
  while (at < end) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(at, &mi, sizeof(mi)) || mi.State != MEM_COMMIT
        || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
      return false;
    at = (const char*)mi.BaseAddress + mi.RegionSize;
  }
  return true;
}

inline bool in_exe(uint32_t addr) {
  uint32_t base = (uint32_t)GetModuleHandleA(0);
  IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
  return addr >= base && addr < base + nt->OptionalHeader.SizeOfImage;
}

// points the 'call' at 'site' to 'hook'. returns where it went before,
// or 0 (and changes nothing) if the game's code is not what we expect there
inline uint32_t hook_call(uint32_t site, uint32_t expected, uint32_t hook, const char *what) {
  if (!readable((void*)site, 5) || *(uint8_t*)site != 0xE8) {
    log("SKIPPED %s: no call at %08X, unknown Fallout3.exe?", what, site);
    return 0;
  }
  uint32_t before = site + 5 + *(uint32_t*)(site + 1);
  // somewhere outside the exe is another plugin's hook, that's fine
  if (before != expected && in_exe(before)) {
    log("SKIPPED %s: call at %08X goes to %08X, not %08X", what, site, before, expected);
    return 0;
  }
  DWORD old;
  if (!VirtualProtect((void*)site, 5, PAGE_EXECUTE_READWRITE, &old))
    return 0;
  *(uint32_t*)(site + 1) = hook - site - 5;
  VirtualProtect((void*)site, 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)site, 5);
  return before;
}

// swaps one function the exe imports for ours. returns how many were found
inline int hook_import(const char *func, void *hook, void **before) {
  uint32_t base = (uint32_t)GetModuleHandleA(0);
  IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
  IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  void *real = (void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), func);
  int found = 0;
  *before = real;
  if (dir.VirtualAddress == 0)
    return 0;
  for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress) ; d->Name ; d++) {
    if (_stricmp((char*)(base + d->Name), "kernel32.dll") != 0)
      continue;
    uint32_t *slot = (uint32_t*)(base + d->FirstThunk),
             *name = d->OriginalFirstThunk ? (uint32_t*)(base + d->OriginalFirstThunk) : 0;
    for ( ; *slot ; slot++) {
      bool match = *slot == (uint32_t)real;
      if (name) {
        if (*name && !(*name & IMAGE_ORDINAL_FLAG32)
            && strcmp((char*)((IMAGE_IMPORT_BY_NAME*)(base + *name))->Name, func) == 0)
          match = true; // by name too, in case another plugin was here first
        name++;
      }
      DWORD old;
      if (!match || !VirtualProtect(slot, 4, PAGE_READWRITE, &old))
        continue;
      *before = (void*)*slot;
      *slot = (uint32_t)hook;
      VirtualProtect(slot, 4, old, &old);
      found++;
    }
  }
  return found;
}

} // namespace rando
