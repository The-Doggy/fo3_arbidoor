// writes where the game crashed to the log, as nobody can see it otherwise.
// the crash itself goes on as before
#pragma once

#include "win.h"

namespace rando {

LPTOP_LEVEL_EXCEPTION_FILTER crash_next = 0;

// "Fallout3.exe+1234", or "" if it's not in a program or dll
inline std::string place_name(uint32_t a) {
  MEMORY_BASIC_INFORMATION mi;
  char path[MAX_PATH] = "", text[MAX_PATH + 20];
  if (!VirtualQuery((void*)a, &mi, sizeof(mi)) || mi.Type != MEM_IMAGE
      || !GetModuleFileNameA((HMODULE)mi.AllocationBase, path, sizeof(path)))
    return "";
  const char *name = strrchr(path, '\\');
  snprintf(text, sizeof(text), "%s+%X", name ? name + 1 : path, (unsigned)(a - (uint32_t)mi.AllocationBase));
  return text;
}

inline bool is_code(uint32_t a) {
  MEMORY_BASIC_INFORMATION mi;
  return VirtualQuery((void*)a, &mi, sizeof(mi)) && mi.Type == MEM_IMAGE
         && (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

LONG WINAPI on_crash(EXCEPTION_POINTERS *e) {
  static bool once = false;
  if (!once) {
    once = true;
    const EXCEPTION_RECORD &r = *e->ExceptionRecord;
    const CONTEXT &c = *e->ContextRecord;
    log("CRASH %08X at %08X (%s)", r.ExceptionCode, (unsigned)r.ExceptionAddress, place_name((uint32_t)r.ExceptionAddress).c_str());
    if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2)
      log("  %s %08X", r.ExceptionInformation[0] ? "writing" : "reading", (unsigned)r.ExceptionInformation[1]);
    log("  eax %08X ebx %08X ecx %08X edx %08X esi %08X edi %08X ebp %08X esp %08X", c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Ebp, c.Esp);
    // what looks like a return address on the stack
    std::string calls;
    int found = 0;
    for (uint32_t *s = (uint32_t*)(c.Esp & ~3), i = 0 ; i < 1024 && found < 24 && readable(s + i, 4) ; i++)
      if (is_code(s[i]) && is_code(s[i] - 6)
          && (*(uint8_t*)(s[i] - 5) == 0xE8 || *(uint8_t*)(s[i] - 2) == 0xFF || *(uint8_t*)(s[i] - 3) == 0xFF || *(uint8_t*)(s[i] - 6) == 0xFF)) {
        calls += " " + place_name(s[i]);
        found++;
      }
    log("  called from:%s", calls.c_str());
  }
  return crash_next ? crash_next(e) : EXCEPTION_CONTINUE_SEARCH;
}

inline void log_crashes() {
  LPTOP_LEVEL_EXCEPTION_FILTER before = SetUnhandledExceptionFilter(on_crash);
  if (before != on_crash)
    crash_next = before;
}

} // namespace rando
