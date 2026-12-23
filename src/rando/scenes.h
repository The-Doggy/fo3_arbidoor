// the childhood scenes in vault 101: skipping them, and getting dad going
// again if he is stuck. stages and markers come from the game's own quest
// scripts (dump_scenes=1 writes them to a file)
#pragma once

#include <cmath>
#include "forms.h"
#include "player.h"

namespace rando {

enum {
  Q_BIRTH = 0x0001F388, Q_BABY = 0x00014E83, Q_PARTY = 0x00014E84, Q_GOAT = 0x00014E85, // CG00 to CG03
  STAGE_END = 100, // each cleans up and starts the next one
  QUEST_STAGE = 0x60, REF_POS = 0x2C, REF_SCALE = 0x38,
  ID_BABY_DAD = 0x0002EA4D
};

// placed things can be any of three types, that's what 'last' is for
inline Ptr find_form(uint32_t id, int type, int last = 0) {
  GameMap *m = form_map();
  for (MapEntry *e = m ? m->buckets[id % m->nbuckets] : 0 ; e && readable(e, sizeof(*e)) ; e = e->next)
    if (e->key == id)
      return readable(e->data, 0x64) && type_of((Ptr)e->data) >= type
             && type_of((Ptr)e->data) <= (last ? last : type) ? (Ptr)e->data : 0;
  return 0;
}

inline int stage_of(uint32_t quest) {
  Ptr q = find_form(quest, T_QUST);
  return q ? at<uint8_t>(q, QUEST_STAGE) : -1;
}

// never goes back: a stage's script runs again each time it is set
inline void set_stage(uint32_t quest, uint32_t stage, const char *why) {
  Ptr q = find_form(quest, T_QUST);
  if (!q || at<uint8_t>(q, QUEST_STAGE) >= stage || !readable((void*)addr.stage_fn, 1))
    return;
  log("%s: quest %08X stage %d > %u", why, quest, at<uint8_t>(q, QUEST_STAGE), stage);
  ((bool (__thiscall*)(void*, uint32_t))addr.stage_fn)(q, stage);
}

struct {
  uint32_t quest = 0; // what we last saw, and for how long
  int stage = -1;
  uint32_t ms = 0, last = 0, logged = 0;
  uint32_t still = 0; // ms since dad last got anywhere
  float x = 0, y = 0; // and where that was
  uint32_t moved = 0; // when we moved him, 0 if we didn't
  uint32_t (*clock)() = [] { return (uint32_t)GetTickCount(); }; // so tests can be quick
} scene;

// skip 1: birth. 2: everything until you wake up in 'escape!'. 3: until the party
// goes through the same steps as playing it, so the game sets up everything
inline void skip_scenes(int skip) {
  static const struct { uint32_t quest; int from, to; } steps[] = {
    { Q_BIRTH, 10, STAGE_END }, // before that the screen is still black
    { Q_BABY, 5, STAGE_END },
    { Q_PARTY, 10, STAGE_END },
    { Q_PARTY, 5, 10 }, // this is where you get the pip-boy
    { Q_GOAT, 5, STAGE_END }
  };
  if (scene.ms < 2000) // let it load
    return;
  for (auto &s : steps)
    if (scene.quest == s.quest && scene.stage >= s.from && scene.stage < s.to
        && (skip == 2 || s.quest == Q_BIRTH || (skip == 3 && s.quest == Q_BABY))) {
      set_stage(s.quest, s.to, "skip_intro");
      return;
    }
}

inline float distance(const float *a, const float *b) {
  return sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]));
}

// what could be in dad's way: the playpen's gate, or a toy you dragged along
inline void log_surroundings(const float *dad) {
  Ptr gate = find_form(0x00047803, T_REFR, T_ACRE);
  if (gate && in_exe(addr.open_state)) // 1 open, 2 opening, 3 closed, 4 closing
    log("playpen gate: state %u, %.0f from dad",
        ((uint32_t (__cdecl*)(void*))addr.open_state)(gate), distance(dad, &at<float>(gate, REF_POS)));
  for (uint32_t id : { 0x0002ECBF, 0x0003FCCF, 0x0003FCCD, 0x0003F202 })
    if (Ptr toy = find_form(id, T_REFR, T_ACRE)) {
      float *t = &at<float>(toy, REF_POS);
      log("toy %08X: at %.0f %.0f, %.0f from dad", id, t[0], t[1], distance(dad, t));
    }
}

// the points in the baby scene where the story waits for dad to arrive. he
// gets there in about 5 seconds. he can't open the playpen's gate, so he gets
// stuck in it if you close it behind you, also without this mod. 'wait' is for
// when he does move but never arrives
inline void help_dad(uint32_t passed) {
  static const struct { int stage, next; uint32_t marker, wait; } walks[] = {
    { 14, 16, 0x000457C2, 20000 }, // out of the playpen
    { 16, 18, 0x000457C0, 45000 }, // talks, then to the room's door
    { 70, 72, 0x000401BA, 30000 }, // back into the room
    { 73, 74, 0x0003A180, 20000 }  // to the bible verse
  };
  if (scene.quest != Q_BABY)
    return;
  for (auto &w : walks) {
    if (scene.stage != w.stage)
      continue;
    Ptr dad = find_form(ID_BABY_DAD, T_REFR, T_ACRE), marker = find_form(w.marker, T_REFR, T_ACRE);
    if (!dad || !marker)
      return;
    float *d = &at<float>(dad, REF_POS), *m = &at<float>(marker, REF_POS);
    float before[2] = { scene.x, scene.y }, away = distance(d, m);
    if (scene.ms == 0 || distance(d, before) > 10) {
      scene.x = d[0];
      scene.y = d[1];
      scene.still = 0;
    } else
      scene.still += passed;
    if (scene.ms >= scene.logged) {
      Ptr base = at<Ptr>(dad, REF_BASE);
      Ptr you = player_in_cell();
      float none[3] = { 0, 0, 0 }, *p = you ? &at<float>(you, REF_POS) : none;
      log("dad at stage %d for %.1f s: at %.0f %.0f %.0f, goes to %.0f %.0f %.0f (%.0f away), still for %.1f s, "
          "you at %.0f %.0f (%.0f from him), scale %.2f, height %.2f",
          w.stage, scene.ms / 1000.f, d[0], d[1], d[2], m[0], m[1], m[2], away, scene.still / 1000.f,
          p[0], p[1], distance(d, p), at<float>(dad, REF_SCALE),
          readable(base, NPC_HEIGHT + 4) ? at<float>(base, NPC_HEIGHT) : 0);
      scene.logged = scene.ms + 1000;
    }
    // once he's there he still has to close a gate or say something
    bool stuck = scene.still >= (away > 50 ? 4000 : 12000) || scene.ms >= w.wait;
    if (stuck && !scene.moved) {
      scene.moved = scene.ms;
      log_surroundings(d);
      log("dad is stuck, moving him to where he wants to go");
      auto set_pos = (void (__cdecl*)(void*, int, float))addr.set_pos;
      for (int i = 0 ; i < 3 ; i++)
        set_pos(dad, 'X' + i, m[i]);
    } else if (scene.moved && scene.ms >= scene.moved + 10000)
      set_stage(Q_BABY, w.next, "dad is still stuck, going on without him");
    return;
  }
}

// call this now and then while the player is in the world
inline void watch_scenes(int skip) {
  uint32_t now = scene.clock(), quest = 0;
  int stage = -1;
  // a finished one stays at 100, so the first that isn't is the current one
  for (uint32_t q : { Q_BIRTH, Q_BABY, Q_PARTY, Q_GOAT }) {
    stage = stage_of(q);
    quest = q;
    if (stage < STAGE_END)
      break;
  }
  static bool told = false;
  if (stage < 0 && !told) {
    log("SKIPPED skip_intro and helping dad: quest %08X not found", quest);
    told = true;
  }
  uint32_t passed = std::min(now - scene.last, 500u); // more is loading or a pause
  if (quest != scene.quest || stage != scene.stage) {
    scene.quest = quest;
    scene.stage = stage;
    scene.ms = scene.logged = scene.still = scene.moved = 0;
  } else
    scene.ms += passed;
  scene.last = now;
  if (stage <= 0 || stage >= STAGE_END)
    return;
  if (skip)
    skip_scenes(skip);
  help_dad(passed);
}

} // namespace rando
