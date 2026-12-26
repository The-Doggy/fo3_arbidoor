// gets people going again who stopped on the way to a marker while the story
// waits for them, like dad in the baby scene (that one is in scenes.h).
// they are moved to the marker, so their walk ends the normal way and the
// game runs its script itself. walks.h has the list of walks
#pragma once

#include "scenes.h"
#include "walks.h"

namespace rando {

enum {
  // ProcessManager, the actors around you
  PM_ACTORS = 0x08, PM_BEGIN = 0x14, PM_END = 0x24,
  // BaseProcess, TESPackage and its location, actor
  PROCESS_PACKAGE = 0x04, PACK_TYPE = 0x20, PACK_LOCATION = 0x2C, PACK_TRAVEL = 6,
  LOC_TYPE = 0x0, LOC_RADIUS = 0x4, LOC_REF = 0x8, LOC_NEAR_REF = 0,
  LIFE_STATE = 0xFC, // 0 is alive and well, others are dead, unconscious, restrained
  FLAG_DISABLED = 0x800,
  QUEST_EDITOR_NAME = 0x64,

  STUCK_STILL = 20000,  // ms without moving
  STUCK_LOST = 90000,   // ms without getting any closer
  STUCK_AGAIN = 15000   // ms after we moved them
};

// a quest of each file, to find out where it is in your load order
static const struct { uint32_t quest; const char *editor, *title; } mods[M_COUNT] = {
  { 0, "", "Fallout 3" }, { 0x9BE, "DLC02OA1", "Operation: Anchorage" }, { 0x108C, "DLC01Quest01", "The Pitt" },
  { 0x11AD, "DLC03BS3", "Broken Steel" }, { 0x5846, "DLC04MQ01", "Point Lookout" }, { 0x802, "DLC05MZ1", "Mothership Zeta" }
};

// the first two digits of its form IDs, -1 if you don't have it
inline int load_order(int mod) {
  if (mod == M_GAME)
    return 0;
  int maybe = -1, count = 0;
  for (int i = 1 ; i < 0xFF ; i++) {
    Ptr q = find_form(i << 24 | mods[mod].quest, T_QUST);
    if (!q)
      continue;
    const GameStr &s = at<GameStr>(q, QUEST_EDITOR_NAME);
    size_t len = strlen(mods[mod].editor) + 1;
    if (readable(s.data, len) && !memcmp(s.data, mods[mod].editor, len))
      return i;
    maybe = i;
    count++;
  }
  return count == 1 ? maybe : -1;
}

struct Stuck {
  uint32_t package = 0;
  float at[3] = { 0, 0, 0 };
  float best = 0;                  // closest so far
  uint32_t still = 0, lost = 0;    // ms without moving, without getting closer
  int moves = 0;
  uint32_t seen = 0;
};

struct {
  std::map<uint32_t, const char*> walks; // package > name
  std::map<uint32_t, Stuck> actors;
  uint32_t last = 0, round = 0;
  bool ready = false;
} rescue;

inline void find_walks() {
  rescue.ready = true;
  rescue.walks.clear();
  int order[M_COUNT];
  std::string have;
  for (int m = 0 ; m < M_COUNT ; m++) {
    order[m] = load_order(m);
    if (m && order[m] >= 0)
      have += std::string(have.empty() ? "" : ", ") + mods[m].title;
  }
  for (const Walk &w : walks)
    if (order[w.mod] >= 0)
      rescue.walks[order[w.mod] << 24 | w.id] = w.name;
  log("watching %u walks the story waits for. dlcs: %s", (unsigned)rescue.walks.size(), have.empty() ? "none" : have.c_str());
}

inline bool same_place(Ptr a, Ptr b) {
  Ptr x = at<Ptr>(a, REF_CELL), y = at<Ptr>(b, REF_CELL);
  if (!readable(x, CELL_WORLD + 4) || !readable(y, CELL_WORLD + 4))
    return false;
  return x == y || (at<Ptr>(x, CELL_WORLD) && at<Ptr>(x, CELL_WORLD) == at<Ptr>(y, CELL_WORLD));
}

// where they want to go, if it's one of our walks and they aren't there yet
inline Ptr walk_target(Ptr actor, uint32_t &package) {
  if (at<uint32_t>(actor, F_FLAGS) & (FLAG_DELETED | FLAG_DISABLED) || at<uint32_t>(actor, LIFE_STATE) != 0)
    return 0;
  Ptr process = at<Ptr>(actor, ACTOR_PROCESS);
  Ptr pack = readable(process, PROCESS_LEVEL + 4) ? at<Ptr>(process, PROCESS_PACKAGE) : 0;
  if (!readable(pack, PACK_LOCATION + 4) || !rescue.walks.count(id_of(pack)) || at<uint8_t>(pack, PACK_TYPE) != PACK_TRAVEL)
    return 0;
  package = id_of(pack);
  Ptr loc = at<Ptr>(pack, PACK_LOCATION);
  if (!readable(loc, LOC_REF + 4) || at<uint8_t>(loc, LOC_TYPE) != LOC_NEAR_REF)
    return 0;
  Ptr to = at<Ptr>(loc, LOC_REF);
  if (!readable(to, LIFE_STATE) || at<uint8_t>(to, F_TYPE) < T_REFR || at<uint8_t>(to, F_TYPE) > T_ACRE
      || !same_place(actor, to)) // in another place: they still have to go through a door
    return 0;
  return to;
}

inline float distance3(const float *a, const float *b) {
  return sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

inline void check_walk(Ptr actor, Ptr to, uint32_t package, uint32_t passed) {
  Stuck &s = rescue.actors[id_of(actor)];
  s.seen = rescue.round;
  const char *name = rescue.walks[package];
  float *a = &at<float>(actor, REF_POS), *m = &at<float>(to, REF_POS);
  float away = distance3(a, m), radius = at<uint32_t>(at<Ptr>(at<Ptr>(at<Ptr>(actor, ACTOR_PROCESS), PROCESS_PACKAGE), PACK_LOCATION), LOC_RADIUS);
  if (s.package != package) {
    s = Stuck();
    s.seen = rescue.round;
    s.package = package;
    memcpy(s.at, a, sizeof(s.at));
    s.best = away;
    log("%08X starts %s, %.0f to go", id_of(actor), name, away);
    return;
  }
  bool there = away <= std::max(radius, 50.f);
  if (there && s.moves == 0) { // they are there, the rest is up to the game
    s.still = s.lost = 0;
    return;
  }
  if (distance3(a, s.at) > 10) {
    memcpy(s.at, a, sizeof(s.at));
    s.still = 0;
  } else
    s.still += passed;
  if (away < s.best - 20) {
    s.best = away;
    s.lost = 0;
  } else
    s.lost += passed;
  if (s.moves == 0 ? s.still < STUCK_STILL && s.lost < STUCK_LOST : s.still < STUCK_AGAIN && s.lost < STUCK_LOST)
    return;
  if (s.moves > 2)
    return;
  if (++s.moves > 2) {
    log("%08X is still in %s after two moves, giving up", id_of(actor), name);
    return;
  }
  log("%08X is stuck in %s at %.0f %.0f %.0f, %.0f away (still for %.0f s), moving there: %.0f %.0f %.0f",
      id_of(actor), name, a[0], a[1], a[2], away, s.still / 1000.f, m[0], m[1], m[2]);
  auto set_pos = (void (__cdecl*)(void*, int, float))addr.set_pos;
  for (int i = 0 ; i < 3 ; i++)
    set_pos(actor, 'X' + i, m[i]);
  memcpy(s.at, a, sizeof(s.at));
  s.best = distance3(a, m);
  s.still = s.lost = 0;
}

// call this now and then while the player is in the world
inline void watch_walks() {
  if (!rescue.ready)
    find_walks();
  uint32_t now = scene.clock(), passed = std::min(now - rescue.last, 500u); // more is loading or a pause
  rescue.last = now;
  if (menu_open())
    return;
  Ptr pm = (Ptr)addr.actors;
  if (!readable(pm, PM_END + 4))
    return;
  Ptr *list = at<Ptr*>(pm, PM_ACTORS);
  uint32_t from = at<uint32_t>(pm, PM_BEGIN), to = at<uint32_t>(pm, PM_END);
  if (from > to || to - from > 1000 || !readable(list, to * 4))
    return;
  rescue.round++;
  for (uint32_t i = from ; i < to ; i++) {
    Ptr actor = list[i];
    if (!readable(actor, LIFE_STATE + 4) || (at<uint8_t>(actor, F_TYPE) != T_ACHR && at<uint8_t>(actor, F_TYPE) != T_ACRE))
      continue;
    uint32_t package = 0;
    if (Ptr target = walk_target(actor, package))
      check_walk(actor, target, package, passed);
  }
  for (auto a = rescue.actors.begin() ; a != rescue.actors.end() ; ) // who is done, or left
    if (a->second.seen != rescue.round) {
      if (a->second.moves)
        log("%08X got out of %s", a->first, rescue.walks[a->second.package]);
      a = rescue.actors.erase(a);
    } else
      ++a;
}

// ---- dad's death in the purifier ----

// a variable of the quest's script, 0 if it isn't there. the number is from the .esm
inline double *quest_var(Ptr quest, uint32_t number) {
  Ptr script = quest ? at<Ptr>(quest, QUEST_VARS) : 0;
  Node *n = readable(script, 0x10) ? at<Node*>(script, 0xC) : 0;
  for (int i = 0 ; i < 1000 && readable(n, sizeof(Node)) ; i++, n = n->next)
    if (readable(n->data, 0x10) && at<uint32_t>(n->data, 0) == number)
      return &at<double>(n->data, 8);
  return 0;
}

enum { Q_WATERS = 0x14E8B, WATERS_DEATH_SCENE = 0x14, WATERS_NO_FIGHTING = 0x1A, ID_WATERS_DAD = 0x19D09,
       DAD_DIES_AFTER = 60000 }; // ms. it's 15 s once he is at the glass

struct {
  uint32_t ms = 0, last = 0;
  int tries = 0;
} dying;

// he plays his death, then a script kills him once. if that didn't work he gets
// up again and dr. li waits forever, because she only goes on when he is dead
inline void watch_dad_die() {
  uint32_t now = scene.clock(), passed = std::min(now - dying.last, 500u);
  dying.last = now;
  Ptr q = find_form(Q_WATERS, T_QUST);
  double *scene_on = q && at<uint8_t>(q, QUEST_STAGE) == 75 ? quest_var(q, WATERS_DEATH_SCENE) : 0;
  Ptr dad = scene_on && *scene_on == 1 ? find_form(ID_WATERS_DAD, T_ACHR) : 0;
  uint32_t life = dad ? at<uint32_t>(dad, LIFE_STATE) : 0;
  if (!dad || life == 1 || life == 2 || (at<uint32_t>(dad, F_FLAGS) & (FLAG_DELETED | FLAG_DISABLED))) {
    dying.ms = dying.tries = 0;
    return;
  }
  if (menu_open())
    return;
  dying.ms += passed;
  // someone who is knocked out can't be killed, wait until he is up
  if (dying.ms < DAD_DIES_AFTER || life != 0 || dying.tries > 3 || !in_exe(addr.kill) || !in_exe(addr.set_ghost))
    return;
  dying.ms = DAD_DIES_AFTER - 5000; // see if it worked
  if (++dying.tries > 3) {
    log("dad is still alive, giving up");
    return;
  }
  Ptr base = at<Ptr>(dad, REF_BASE);
  bool npc = readable(base, ACTOR_FLAGS + 4) && at<uint8_t>(base, F_TYPE) == T_NPC;
  log("dad should be dead by now, ending it (base %08X, flags %08X)", npc ? id_of(base) : 0, npc ? at<uint32_t>(base, ACTOR_FLAGS) : 0);
  if (npc)
    at<uint32_t>(base, ACTOR_FLAGS) &= ~ACTOR_ESSENTIAL; // the script did this too
  ((void (__thiscall*)(void*, bool))addr.set_ghost)(dad, false);
  ((void (__thiscall*)(void*, void*, float))addr.kill)(dad, 0, 0);
}

} // namespace rando
