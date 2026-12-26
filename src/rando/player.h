// things that need a running game: gravity and the player's own stats.
#pragma once

#include "game.h"

namespace rando {

struct Player {
  bool stats_done = false; // saved with the game, see rando.h
  bool been_outside = false; // same
  float base_gravity = 0;
  uint32_t area = 0;
  float mult = 0;
  bool gravity_logged = false;
} pl;

// 0 if there is no player in a cell right now
inline Ptr player_in_cell() {
  Ptr p = readable((void*)addr.player, 4) ? *(Ptr*)addr.player : 0;
  if (!readable(p, 0x100))
    return 0;
  Ptr cell = at<Ptr>(p, REF_CELL);
  return readable(cell, CELL_WORLD + 4) && at<uint8_t>(cell, F_TYPE) == T_CELL ? p : 0;
}

// "" if there is none
inline std::string character_name() {
  Ptr p = readable((void*)addr.player, 4) ? *(Ptr*)addr.player : 0;
  Ptr base = readable(p, REF_BASE + 4) ? at<Ptr>(p, REF_BASE) : 0;
  if (!readable(base, name_at(T_NPC) + sizeof(GameStr)))
    return "";
  const GameStr &s = at<GameStr>(base, name_at(T_NPC));
  std::string name;
  while (readable(s.data + name.size(), 1) && s.data[name.size()] && name.size() < 100)
    name += s.data[name.size()];
  return name;
}

// spreads the points you have over other stats. runs once per character, the
// first time you're outside: by then vault 101 is done setting them.
// SPECIAL keeps its total, skills trade places. so it works for old saves too.
// with a min or max in the .ini each gets a new number between them instead
// Variable10 is one of the game's spare values for scripts. it marks who had
// their turn and is in the save itself, as older FOSE versions don't keep ours
enum { STATS_MARK = 4711 };
inline void change_player_stats(Ptr p, const Config &c, uint64_t seed) {
  void *owner = p + ACTOR_VALUES;
  uint32_t get_at = at<uint32_t>(at<void*>(owner, 0), VT_BASE_VALUE),
           set_at = at<uint32_t>(at<void*>(p, 0), VT_SET_ACTOR_VALUE);
  if (!in_exe(get_at) || !in_exe(set_at)) {
    log("SKIPPED player stats: unknown functions");
    pl.stats_done = true;
    return;
  }
  auto get = (float (__thiscall*)(void*, uint32_t))get_at;
  auto set = (void (__thiscall*)(void*, uint32_t, float))set_at;

  if (get(owner, AV_VARIABLE10) == STATS_MARK) {
    pl.stats_done = true;
    return;
  }

  int special[SPECIAL_COUNT], total = 0;
  std::vector<float> skills;
  for (int i = 0 ; i < SPECIAL_COUNT ; i++)
    total += special[i] = (int)get(owner, AV_STRENGTH + i);
  for (int i = 0 ; i < SKILL_COUNT ; i++)
    skills.push_back(get(owner, AV_BARTER + i));
  if (total < SPECIAL_COUNT || total > SPECIAL_COUNT * 10) {
    log("SKIPPED player stats: SPECIAL adds up to %d", total);
    pl.stats_done = true;
    return;
  }

  if (c.player_special) {
    Rng rng(seed, "player_special");
    for (int &s : special)
      s = c.player_special_roll ? c.player_special_r.roll(rng) : 1;
    for (int left = c.player_special_roll ? 0 : total - SPECIAL_COUNT ; left > 0 ; ) {
      int &s = special[rng.below(SPECIAL_COUNT)];
      if (s < 10) {
        s++;
        left--;
      }
    }
    for (int i = 0 ; i < SPECIAL_COUNT ; i++)
      set(p, AV_STRENGTH + i, special[i]);
  }
  if (c.player_skills) {
    Rng rng(seed, "player_skills");
    if (c.player_skills_roll)
      for (float &s : skills)
        s = c.player_skills_r.roll(rng);
    else
      rng.shuffle(skills);
    for (int i = 0 ; i < SKILL_COUNT ; i++)
      set(p, AV_BARTER + i, skills[i]);
  }
  set(p, AV_VARIABLE10, STATS_MARK);
  pl.stats_done = true;
  log("player stats: SPECIAL %d %d %d %d %d %d %d", special[0], special[1], special[2],
      special[3], special[4], special[5], special[6]);
}

// what the sky looks like, for the log: 'it's too dark' can have many reasons
inline void log_sky(Ptr p, uint32_t ms) {
  enum { SKY_WEATHER = 0x10, SKY_COLORS = 0x3C, SKY_FOG_NEAR = 0xD4, SKY_FOG_FAR = 0xD8, SKY_HOUR = 0xEC };
  static uint32_t last = 0, since = 0;
  static bool logged = true;
  Ptr cell = at<Ptr>(p, REF_CELL);
  if (at<Ptr>(cell, CELL_WORLD) == 0)
    return;
  Ptr sky = readable((void*)addr.sky, 4) ? *(Ptr*)addr.sky : 0;
  if (!readable(sky, SKY_HOUR + 4))
    return;
  Ptr weather = at<Ptr>(sky, SKY_WEATHER);
  if (!readable(weather, 0x2F4) || at<uint8_t>(weather, F_TYPE) != T_WTHR)
    return;
  float hour = at<float>(sky, SKY_HOUR);
  uint32_t area = id_of(at<Ptr>(cell, CELL_WORLD)), now = id_of(weather) ^ (area << 8) ^ (uint32_t(hour / 6) << 4);
  if (now != last) {
    last = now;
    since = ms;
    logged = false;
  }
  if (logged || ms - since < 5000) // let it change
    return;
  logged = true;
  uint32_t looks = id_of(weather);
  for (size_t i = 0 ; i < moved_weather.from.size() ; i++)
    if (moved_weather.at_[i] == weather)
      looks = id_of(moved_weather.at_[moved_weather.from[i]]);
  auto color = [&](int kind) { return &at<float>(sky, SKY_COLORS + kind * 12); };
  float *a = color(COLOR_AMBIENT), *s = color(COLOR_SUNLIGHT), *f = color(COLOR_FOG);
  log("sky in %08X at %.1f: weather %08X looks like %08X, ambient %.2f %.2f %.2f, sun %.2f %.2f %.2f, fog %.2f %.2f %.2f from %.0f to %.0f",
      area, hour, id_of(weather), looks, a[0], a[1], a[2], s[0], s[1], s[2], f[0], f[1], f[2], at<float>(sky, SKY_FOG_NEAR), at<float>(sky, SKY_FOG_FAR));
}

// every interior and every world map has its own gravity
// 'on' = false: back to normal
inline void change_gravity(Ptr p, const Config &c, uint64_t seed, bool on = true) {
  Ptr proc = at<Ptr>(p, ACTOR_PROCESS);
  if (!readable(proc, 0x30) || at<uint32_t>(proc, PROCESS_LEVEL) > 1)
    return;
  uint32_t fn = at<uint32_t>(at<void*>(proc, 0), VT_CHAR_CONTROLLER);
  if (!in_exe(fn))
    return;
  Ptr ctrl = ((Ptr (__thiscall*)(void*))fn)(proc);
  if (!readable(ctrl, 0x4F0))
    return;
  Ptr phantom = at<Ptr>(ctrl, CTRL_PHANTOM);
  if (!readable(phantom, 0xC))
    return;
  Ptr object = at<Ptr>(phantom, HAVOK_OBJECT);
  if (!readable(object, 0xC))
    return;
  Ptr world = at<Ptr>(object, OBJECT_WORLD);
  if (!readable(world, 0x20))
    return;

  // only touch it if it looks like gravity: straight down and not absurd
  float *g = &at<float>(world, WORLD_GRAVITY), &own = at<float>(ctrl, CTRL_GRAVITY);
  if (g[0] != 0 || g[1] != 0 || !(g[2] < -0.1f && g[2] > -2000) || !(own > 0.01f && own < 20)) {
    if (!pl.gravity_logged)
      log("SKIPPED gravity: found %f %f %f, %f", g[0], g[1], g[2], own);
    pl.gravity_logged = true;
    return;
  }
  if (pl.base_gravity == 0)
    pl.base_gravity = g[2];

  Ptr cell = at<Ptr>(p, REF_CELL), space = at<Ptr>(cell, CELL_WORLD);
  uint32_t area = at<uint32_t>(space ? space : cell, F_ID);
  char stream[32];
  snprintf(stream, sizeof(stream), "gravity%08X", area);
  float mult = on ? Rng(seed, stream).real(c.gravity_r.lo, c.gravity_r.hi) : 1;
  g[2] = pl.base_gravity * mult; // things
  own = mult;                    // you
  if (area != pl.area || mult != pl.mult)
    log("gravity: x%.2f in %08X (normal is %.2f)", mult, area, pl.base_gravity);
  pl.area = area;
  pl.mult = mult;
}

} // namespace rando
