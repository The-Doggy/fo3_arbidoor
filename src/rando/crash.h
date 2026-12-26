// writes where the game crashed to the log, as nobody can see it otherwise.
// the crash itself goes on as before
#pragma once

#include <set>
#include "scenes.h" // find_form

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

inline std::string bytes_at(uint32_t from, int count) {
  std::string s;
  char hex[4];
  for (int i = 0 ; i < count && readable((void*)(from + i), 1) ; i++) {
    snprintf(hex, sizeof(hex), "%02X ", *(uint8_t*)(from + i));
    s += hex;
  }
  return s;
}

// "REFR 0001D42D", if p is something of the game with an ID
inline std::string form_name(uint32_t p) {
  char text[40];
  if (p & 3 || !readable((void*)p, F_ID + 4))
    return "";
  uint32_t id = at<uint32_t>((void*)p, F_ID);
  uint8_t type = at<uint8_t>((void*)p, F_TYPE);
  if (!id || type >= T_COUNT || find_form(id, type) != (Ptr)p)
    return "";
  snprintf(text, sizeof(text), "%02X:%08X", type, id);
  return text;
}

inline void log_crash(const EXCEPTION_RECORD &r, const CONTEXT &c) {
  log("CRASH %08X at %08X (%s)", r.ExceptionCode, (unsigned)r.ExceptionAddress, place_name((uint32_t)r.ExceptionAddress).c_str());
  if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2)
    log("  %s %08X", r.ExceptionInformation[0] ? "writing" : "reading", (unsigned)r.ExceptionInformation[1]);
  log("  eax %08X ebx %08X ecx %08X edx %08X esi %08X edi %08X ebp %08X esp %08X", c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Ebp, c.Esp);
  log("  code: %s", bytes_at(c.Eip - 16, 48).c_str());
  // what looks like a return address on the stack
  std::string calls;
  int found = 0;
  for (uint32_t *s = (uint32_t*)(c.Esp & ~3), i = 0 ; i < 1024 && found < 24 && readable(s + i, 4) ; i++)
    if (is_code(s[i]) && is_code(s[i] - 6)
        && (*(uint8_t*)(s[i] - 5) == 0xE8 || *(uint8_t*)(s[i] - 2) == 0xFF || *(uint8_t*)(s[i] - 3) == 0xFF || *(uint8_t*)(s[i] - 6) == 0xFF)) {
      calls += " " + place_name(s[i]);
      if (found++ < 3)
        log("  code before and after %s: %s", place_name(s[i]).c_str(), bytes_at(s[i] - 48, 96).c_str());
    }
  log("  called from:%s", calls.c_str());
  // people, things and places it was busy with, as type:ID
  std::string forms;
  std::set<uint32_t> seen;
  const uint32_t regs[] = { c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Ebp };
  auto add = [&](uint32_t p) {
    if (seen.size() < 24 && !seen.count(p) && !form_name(p).empty()) {
      seen.insert(p);
      forms += " " + form_name(p);
    }
  };
  for (uint32_t p : regs)
    add(p);
  for (uint32_t *s = (uint32_t*)(c.Esp & ~3), i = 0 ; i < 512 && readable(s + i, 4) ; i++)
    add(s[i]);
  log("  busy with:%s", forms.c_str());
}

// seen when going through the back door of harold's room: the game asks how high
// the water is in the cell of something that has none (yet), and crashes. so it
// gets an answer: a cell without water. it reads the flags at +24 of the cell in
// ecx (1 = indoors, 2 = has water) and then only the height, if there's water
uint32_t water_fn = 0x004D5350;

inline bool step_over(const EXCEPTION_RECORD &r, CONTEXT &c) {
  static uint8_t no_cell[0x100]; // flags: indoors, no water
  static int times = 0;
  if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2 || r.ExceptionInformation[0] != 0
      || r.ExceptionInformation[1] != 0x24 || c.Eip != water_fn || c.Ecx != 0)
    return false;
  // mov al / movzx eax / mov eax / test, all with [ecx+24]
  const uint8_t *b = (const uint8_t*)c.Eip;
  bool known = ((b[0] == 0x8A || b[0] == 0x8B) && b[1] == 0x41 && b[2] == 0x24)
               || (b[0] == 0x0F && b[1] == 0xB6 && b[2] == 0x41 && b[3] == 0x24) || (b[0] == 0xF6 && b[1] == 0x41 && b[2] == 0x24);
  if (!known)
    return false;
  if (times++ == 0) {
    log_crash(r, c);
    log("  stepped over it, the game goes on");
  }
  no_cell[0x24] = 1;
  c.Ecx = (uint32_t)no_cell;
  return true;
}

LONG WINAPI on_crash(EXCEPTION_POINTERS *e) {
  static bool once = false;
  if (step_over(*e->ExceptionRecord, *e->ContextRecord))
    return EXCEPTION_CONTINUE_EXECUTION;
  if (!once) {
    once = true;
    log_crash(*e->ExceptionRecord, *e->ContextRecord);
  }
  return crash_next ? crash_next(e) : EXCEPTION_CONTINUE_SEARCH;
}

inline void log_crashes() {
  LPTOP_LEVEL_EXCEPTION_FILTER before = SetUnhandledExceptionFilter(on_crash);
  if (before != on_crash)
    crash_next = before;
}

} // namespace rando
