// for testing: sets up a scene of the story and lets it play. the console
// command "PlayScene goat", or play_scene=goat in the .ini
#pragma once

#include "rescue.h"
#include "../fose_types.h"

namespace rando {

// IN_DLC: the ID is from the scene's dlc, not from the game itself
enum : uint32_t { WASTELAND = 0x3C, IN_DLC = 0x01000000, Q_TRANQUILITY = 0x14E8A };

static const struct PlayScene {
  const char *name, *what;
  int childhood;      // which one of the childhood quests, 0 if it's later
  int mod;
  struct { uint32_t quest; int stage; } set[6]; // in this order
  uint32_t marker, place; // then the player goes here. 'place' is its cell or world
  float dx;           // next to it, not on it
  uint32_t over;      // this quest is done by then, scripts ask for that
  uint32_t no_fight;  // variable of the first quest, says that you can't fight until you leave
  uint32_t show[4];   // these people appear, the game's stand-ins for the ones who aren't here
} play_scenes[] = {
  { "baby",       "Baby Steps, dad and the playpen", 1 },
  { "party",      "Growing Up Fast, your 10th birthday", 2 },
  { "goat",       "Future Imperfect, before the G.O.A.T.", 3 },
  { "escape",     "Escape!, Amata wakes you up", 4 },
  { "purifier",   "The Waters of Life, the Enclave comes for dad", 0, M_GAME,
    { { 0x14E8B, 0 }, { 0x14E8B, 75 } }, 0x88225, 0x18520,
    0, Q_TRANQUILITY, WATERS_NO_FIGHTING }, // dad can't be hurt before that quest is over
  { "geck",       "Finding the Garden of Eden, captured in Vault 87", 0, M_GAME,
    { { 0x14E8E, 10 }, { 0x14E8E, 15 }, { 0x14E8E, 30 } }, 0x22FC1, 0x18527 },
  { "ravenrock",  "The American Dream, Autumn questions you", 0, M_GAME, { { 0x14E8F, 1 } } },
  { "liberty",    "Take it Back!, Liberty Prime outside the Citadel", 0, M_GAME,
    // prime waits for vargas, who comes out when you walk to the gate. that only
    // works if the earlier quests have sent him and sarah to the citadel
    { { 0x14E87, 210 }, { 0x1D493, 150 }, { 0x14E8F, 60 }, { 0x14E91, 10 }, { 0x14E91, 20 }, { 0x14E91, 30 } },
    0xAB478, WASTELAND, 0, 0x14E8F, 0, { 0x5FD2C, 0x5FD29, 0x5FD30, 0x5FD31 } },
  { "oasis",      "Oasis, at its gate", 0, M_GAME, {}, 0x32E8, WASTELAND },
  { "pitt",       "The Pitt, inside as a slave (takes your things)", 0, M_PITT, { { 0x108B, 0 } } },
  { "steel",      "Broken Steel, start of Who Dares Wins", 0, M_STEEL, { { 0x11AD, 0 } } },
  { "mansion",    "Point Lookout, Desmond's mansion", 0, M_LOOKOUT, { { 0x5846, 130 }, { 0x5846, 140 } }, IN_DLC | 0x359F, IN_DLC | 0x2881 },
  { "abduction",  "Mothership Zeta, the aliens take you", 0, M_ZETA, {}, 0x7C709, WASTELAND, 200 },
};
enum { PLAY_SCENES = sizeof(play_scenes) / sizeof(*play_scenes) };

struct {
  int want = -1;       // what to play next, -1 is nothing
  uint32_t ms = 0, last = 0;
  bool skipping = false; // going through the childhood first
} play;

inline int scene_named(const std::string &name) {
  for (int i = 0 ; i < PLAY_SCENES ; i++)
    if (!lstrcmpiA(name.c_str(), play_scenes[i].name))
      return i;
  return -1;
}

// "" if it worked
inline std::string ask_for_scene(const std::string &name) {
  int i = scene_named(name);
  if (i < 0)
    return "there is no scene called " + name;
  if (load_order(play_scenes[i].mod) < 0)
    return name + " needs " + mods[play_scenes[i].mod].title;
  play.want = i;
  play.ms = 0;
  play.last = scene.clock();
  play.skipping = false;
  log("going to play scene %s", play_scenes[i].name);
  return "";
}

// as if it never happened, so it can run again. variables of its scripts stay as they are
inline void reset_quest(Ptr q) {
  at<uint8_t>(q, QUEST_STAGE) = 0;
  at<uint8_t>(q, QUEST_FLAGS) &= ~QUEST_COMPLETED;
  Node *n = &at<Node>(q, QUEST_STAGES);
  for (int i = 0 ; i < 256 && readable(n, sizeof(Node)) ; i++, n = n->next)
    if (readable(n->data, 2))
      at<uint8_t>(n->data, 1) = 0; // done
}

inline void run_stage(Ptr q, int stage) {
  log("play scene: quest %08X stage %d", id_of(q), stage);
  if (!(at<uint8_t>(q, QUEST_FLAGS) & QUEST_RUNNING)) {
    if (in_exe(addr.quest_run))
      ((void (__thiscall*)(void*, bool))addr.quest_run)(q, true);
    else
      at<uint8_t>(q, QUEST_FLAGS) |= QUEST_RUNNING;
  }
  ((bool (__thiscall*)(void*, uint32_t))addr.stage_fn)(q, stage);
}

// the door to the scene does this when you walk in, but we skip the door. the
// way out gives it back, if the variable is set
inline void no_fighting(const PlayScene &s) {
  enum { CONTROL_FIGHT = 8 };
  Ptr player = player_in_cell();
  double *var = quest_var(find_form(s.set[0].quest, T_QUST), s.no_fight);
  if (!player || !var || !in_exe(addr.set_controls)) {
    log("SKIPPED turning off fighting: not found");
    return;
  }
  *var = 1;
  ((void (__thiscall*)(void*, bool, uint8_t))addr.set_controls)(player, true, CONTROL_FIGHT);
  log("play scene: no fighting until you leave the room");
}

inline void go_to(const PlayScene &s, int order) {
  Ptr player = player_in_cell();
  auto id = [&](uint32_t i) { return i & IN_DLC ? order << 24 | (i & 0xFFFFFF) : i; };
  Ptr marker = find_form(id(s.marker), T_REFR, T_ACRE);
  // it isn't loaded, so it may not know its cell
  Ptr cell = marker ? at<Ptr>(marker, REF_CELL) : 0, world = 0;
  if (readable(cell, CELL_WORLD + 4) && at<uint8_t>(cell, F_TYPE) == T_CELL)
    world = at<Ptr>(cell, CELL_WORLD);
  else {
    cell = find_form(id(s.place), T_CELL);
    world = find_form(id(s.place), T_WRLD);
  }
  if (!player || !marker || (!cell && !world) || !in_exe(addr.travel_new) || !in_exe(addr.travel)) {
    log("SKIPPED going to %08X: not found", id(s.marker));
    return;
  }
  Ptr trip = (Ptr)((void *(__cdecl*)(uint32_t))addr.game_alloc)(0x34);
  if (!trip)
    return;
  ((void *(__thiscall*)(void*))addr.travel_new)(trip);
  at<Ptr>(trip, 0) = world;
  at<Ptr>(trip, 4) = world ? 0 : cell;
  float *pos = &at<float>(marker, REF_POS);
  at<float>(trip, 0x8) = pos[0] + s.dx;
  at<float>(trip, 0xC) = pos[1];
  at<float>(trip, 0x10) = pos[2] + 8;
  at<float>(trip, 0x14) = 0;
  at<float>(trip, 0x1C) = at<float>(marker, REF_ANGLE + 8);
  at<uint8_t>(trip, 0x20) = 1;
  at<Ptr>(trip, 0x2C) = 0;
  log("play scene: going to %08X in %08X", id_of(marker), id_of(world ? world : cell));
  ((void (__thiscall*)(void*, void*))addr.travel)(player, trip);
}

// only the number, its script would do more
inline void quest_over(uint32_t quest) {
  if (Ptr q = quest ? find_form(quest, T_QUST) : 0) {
    at<uint8_t>(q, QUEST_STAGE) = 200;
    at<uint8_t>(q, QUEST_FLAGS) = (at<uint8_t>(q, QUEST_FLAGS) & ~QUEST_RUNNING) | QUEST_COMPLETED;
  }
}

inline void start_scene(const PlayScene &s) {
  log("play scene: setting up %s", s.name);
  if (!in_exe(addr.stage_fn)) {
    log("SKIPPED playing a scene: unknown Fallout3.exe?");
    return;
  }
  scene.quest = 0; // forget how long the last one took
  if (s.childhood) {
    // each starts the next one, so those have to be new too
    for (int i = s.childhood ; i < CHILDHOOD ; i++)
      if (Ptr q = find_form(childhood[i].quest, T_QUST)) {
        reset_quest(q);
        at<uint8_t>(q, QUEST_FLAGS) &= ~QUEST_RUNNING;
      }
    if (Ptr q = find_form(childhood[s.childhood].quest, T_QUST))
      run_stage(q, 0);
    return;
  }
  int order = load_order(s.mod);
  quest_over(s.over);
  std::set<uint32_t> fresh;
  for (auto &step : s.set) {
    Ptr q = step.quest ? find_form(order << 24 | step.quest, T_QUST) : 0;
    if (!q)
      continue;
    if (fresh.insert(step.quest).second)
      reset_quest(q);
    run_stage(q, step.stage);
  }
  quest_over(s.over); // the steps may have started it again
  for (uint32_t id : s.show)
    if (Ptr p = id ? find_form(id, T_ACHR) : 0)
      if (at<uint32_t>(p, F_FLAGS) & FLAG_DISABLED && in_exe(addr.enable))
        ((void (__cdecl*)(void*))addr.enable)(p);
  if (s.no_fight)
    no_fighting(s);
  if (s.marker)
    go_to(s, order);
}

// call this now and then while the player is in the world
inline void watch_play() {
  uint32_t now = scene.clock();
  play.ms += std::min(now - play.last, 500u);
  play.last = now;
  if (menu_open()) // the scene may remove the one you're talking to, see skip_childhood
    play.ms = 0;
  if (play.want < 0 || play.ms < 2000) // let it load
    return;
  const PlayScene &s = play_scenes[play.want];
  // still a child, or not even born? go through the steps before it, so the
  // game sets up everything
  int goal = s.childhood ? s.childhood : CHILDHOOD, now_at = childhood_now();
  if (now_at < goal) {
    play.skipping = true;
    skip_childhood(goal);
    return;
  }
  int done = play.want;
  bool arrived = play.skipping && s.childhood == now_at; // the last step started it already
  if (play.skipping && !arrived) { // let 'escape!' end
    play.skipping = false;
    play.ms = 0;
    return;
  }
  play.want = -1;
  play.skipping = false;
  if (!arrived)
    start_scene(s);
  log("scene %s is set up", play_scenes[done].name);
}

// ---- the console command ----

inline void console_print(const char *fmt, ...) {
  if (!in_exe(addr.console) || !in_exe(addr.console_print))
    return;
  void *console = ((void *(__cdecl*)(bool))addr.console)(true);
  if (!console)
    return;
  va_list args;
  va_start(args, fmt);
  ((void (__thiscall*)(void*, const char*, va_list))addr.console_print)(console, fmt, args);
  va_end(args);
}

// what was typed after the command: a count, then length + text of each
inline std::string first_text(const uint8_t *data, uint32_t offset) {
  if (!data || !readable(data + offset, 4) || at<uint16_t>((void*)data, offset) == 0)
    return "";
  uint32_t len = at<uint16_t>((void*)data, offset + 2);
  if (len > 100 || !readable(data + offset + 4, len))
    return "";
  return trim(std::string((const char*)data + offset + 4, len));
}

bool __cdecl cmd_play_scene(void*, const uint8_t *data, void*, void*, void*, void*, double *result, uint32_t *offset) {
  if (result)
    *result = 0;
  std::string name = first_text(data, offset ? *offset : 0), wrong = name.empty() ? "" : ask_for_scene(name);
  if (!name.empty() && wrong.empty()) {
    console_print("frando3: close the console, %s starts in a moment. use a save you don't need", play_scenes[play.want].name);
    return true;
  }
  if (!wrong.empty())
    console_print("frando3: %s", wrong.c_str());
  console_print("type PlayScene and one of these:");
  for (auto &s : play_scenes)
    console_print("%s: %s", s.name, s.what);
  return true;
}

inline CommandInfo *play_scene_command() {
  static ParamInfo params[] = { { "String", 0, 1 } }; // optional text
  static CommandInfo c = { "PlayScene", "", 0, "sets up a scene of the story, for testing", 0, 1, params, (void*)cmd_play_scene, 0, 0, 0 };
  return &c;
}

} // namespace rando
