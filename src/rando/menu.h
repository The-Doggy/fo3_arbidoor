// the pop-up at the start of a new game: switches the parts of the randomizer
// that don't need a restart. uses the game's own message box, one page at a time
#pragma once

#include "scenes.h"
#include "rescue.h"

namespace rando {

struct Toggle { const char *title, *key; int Config::*value; };
enum { TOGGLES = 16, PAGES = 3, MENU_BUTTONS = 10 };
static const Toggle toggles[TOGGLES] = {
  { "Gravity", "gravity", &Config::gravity }, { "Weather", "weather", &Config::weather },
  { "Jump height", "jump_height", &Config::jump_height }, { "Doors", "doors", &Config::doors },
  { "Names", "text_names", &Config::text_names }, { "Menu text", "text_menus", &Config::text_menus },
  { "People's size", "npc_size", &Config::npc_size }, { "Creature size", "creature_size", &Config::creature_size },
  { "Enemy types", "enemy_types", &Config::enemy_types }, { "People's SPECIAL", "npc_special", &Config::npc_special },
  { "People's skills", "npc_skills", &Config::npc_skills },
  { "People's weapons", "npc_weapons", &Config::npc_weapons }, { "People's armor", "npc_armor", &Config::npc_armor },
  { "Loot", "loot", &Config::loot }, { "Your SPECIAL", "player_special", &Config::player_special },
  { "Your skills", "player_skills", &Config::player_skills }
};
static const struct { const char *title; int first, end; } pages[PAGES] = {
  { "World", 0, 6 }, { "People and creatures", 6, 11 }, { "Gear and you", 11, TOGGLES }
};

enum MenuState { MENU_IDLE, MENU_ASK, MENU_WAIT };

struct {
  int state = MENU_IDLE;
  bool shown = false;        // for this new game
  Config picked;
  int page = 0;
  volatile int button = -1;  // what was clicked, set by the game
  uint32_t ms = 0, last = 0; // since the box should be there
  std::string text[MENU_BUTTONS];
} menu;

// changes one setting in the text of an .ini and leaves the rest as it is
inline std::string set_in_ini(const std::string &text, const std::string &key, const std::string &value) {
  std::string out;
  bool found = false;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    end = end == std::string::npos ? text.size() : end + 1;
    std::string line = text.substr(pos, end - pos);
    pos = end;
    size_t eq = line.find('=');
    if (eq != std::string::npos && lower(trim(line.substr(0, eq))) == key) {
      size_t ending = line.find_first_of("\r\n");
      line = line.substr(0, eq + 1) + value + (ending == std::string::npos ? "" : line.substr(ending));
      found = true;
    }
    out += line;
  }
  if (!found) {
    if (!out.empty() && out[out.size() - 1] != '\n')
      out += "\r\n";
    out += key + "=" + value + "\r\n";
  }
  return out;
}

void __cdecl menu_clicked() {
  menu.button = ((int8_t (__cdecl*)())addr.box_result)();
}

inline bool show_page() {
  const auto &p = pages[menu.page];
  int n = 0;
  for (int i = p.first ; i < p.end ; i++)
    menu.text[n++] = std::string(toggles[i].title) + ": " + (menu.picked.*toggles[i].value ? "on" : "off");
  bool any = false;
  for (auto &t : toggles)
    any |= menu.picked.*t.value != 0;
  menu.text[n++] = any ? "Turn all off (every page)" : "Turn all on (every page)";
  menu.text[n++] = "Next page";
  menu.text[n++] = "Start the game";
  const char *b[MENU_BUTTONS] = {};
  for (int i = 0 ; i < n ; i++)
    b[i] = menu.text[i].c_str();
  std::string body = std::string("frando3: what should be random?\n") + p.title + " ("
    + std::to_string(menu.page + 1) + " of " + std::to_string(PAGES) + ")";
  if (!menu.page)
    body += "\nDoors change the next time you load a save.";
  static std::string kept; // in case the game keeps the pointer
  kept = body;
  menu.button = -1;
  // text, ?, title, what to call after a click, ?, ?, buttons, 0
  return ((bool (__cdecl*)(const char*, int, const char*, void (__cdecl*)(), int, int, ...))addr.box)
    (kept.c_str(), 0, "", menu_clicked, 0, 0x17, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], (const char*)0);
}

// true if that was "start the game"
inline bool menu_button(int button) {
  const auto &p = pages[menu.page];
  int count = p.end - p.first;
  if (button >= 0 && button < count)
    menu.picked.*toggles[p.first + button].value ^= 1;
  else if (button == count) {
    bool any = false;
    for (auto &t : toggles)
      any |= menu.picked.*t.value != 0;
    for (auto &t : toggles)
      menu.picked.*t.value = !any;
  } else if (button == count + 1)
    menu.page = (menu.page + 1) % PAGES;
  else if (button == count + 2)
    return true;
  return false; // and show it again
}

// your birth just started. no save can be from this early
inline bool new_game_started() {
  int stage = stage_of(Q_BIRTH);
  return stage >= 5 && stage < 10;
}

inline void open_menu(const Config &now) {
  menu.picked = now;
  menu.page = 0;
  menu.button = -1;
  if (!in_exe(addr.box) || !in_exe(addr.box_result)) {
    log("SKIPPED the menu of a new game: unknown Fallout3.exe?");
    return;
  }
  log("new game, asking what should be random");
  menu.state = MENU_ASK;
  menu.ms = 0;
  menu.last = scene.clock();
}

// each frame while it's open. true once the player is done with it
inline bool run_menu() {
  uint32_t now = scene.clock();
  menu.ms += std::min(now - menu.last, 500u);
  menu.last = now;
  if (menu.state == MENU_ASK) {
    bool busy = menu_open(); // still loading, or the last page is closing
    if (busy && menu.ms < 60000)
      return false;
    menu.state = MENU_WAIT;
    menu.ms = 0;
    if (!busy && show_page())
      return false;
    log("SKIPPED the menu of a new game: the game didn't open it");
    menu.state = MENU_IDLE;
    return true;
  }
  if (menu.button >= 0) {
    menu.state = menu_button(menu.button) ? MENU_IDLE : MENU_ASK;
    menu.button = -1;
    menu.ms = 0;
    return menu.state == MENU_IDLE;
  }
  // gone without a click? then don't hold up the game
  if (menu_open())
    menu.ms = 0;
  if (menu.ms < 5000)
    return false;
  log("the menu of a new game closed without an answer");
  menu.state = MENU_IDLE;
  return true;
}

} // namespace rando
