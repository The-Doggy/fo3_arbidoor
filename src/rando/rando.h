// puts the categories together. arbidoor.cpp calls these.
#pragma once

#include <ctime>
#include "dump.h"
#include "filehook.h"
#include "forms.h"
#include "player.h"
#include "scenes.h"
#include "../fose_types.h"

namespace rando {

struct {
  Config cfg;
  uint64_t seed = 0;
  std::string seed_text;
  bool own_seed = false;  // seed= is set in the .ini
  bool active = false;    // right game version and enabled
  bool applied = false;   // forms are done
  uint32_t stage_next = 0;
  std::set<uint32_t> kid_clothes;
  uint32_t frame_next = 0, forms_seen = 0, ticks = 0;
  const FOSESerializationInterface *save = 0;
} st;

// seed= in the .ini, or the one we made up last time, or a new one
inline void pick_seed(const Ini &ini) {
  st.seed_text = ini.str("seed");
  st.own_seed = !st.seed_text.empty();
  if (!st.own_seed)
    st.seed_text = trim(read_file(ARB_SEED));
  if (st.seed_text.empty()) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    Rng rng(t.QuadPart ^ ((uint64_t)GetTickCount() << 32) ^ time(0), "new seed");
    for (int i = 0 ; i < 10 ; i++)
      st.seed_text += "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"[rng.below(32)];
    write_file(ARB_SEED, st.seed_text.c_str(), CREATE_ALWAYS);
  }
  st.seed = hash_str(st.seed_text.c_str());
}

inline void apply_forms() {
  if (st.applied || !st.active)
    return;
  Forms f;
  if (!collect(f)) {
    if (form_map())
      st.applied = true; // no point in trying again
    log("SKIPPED game data: not found");
    return;
  }
  st.applied = true;
  const Config &c = st.cfg;
  // items need the names, so names go last
  if (c.loot || c.npc_weapons || c.npc_armor)
    shuffle_items(f, c, st.seed, st.kid_clothes);
  if (c.enemy_types)
    shuffle_enemies(f, st.seed);
  if (c.npc_size || c.creature_size || c.npc_special || c.npc_skills)
    change_actors(f, c, st.seed);
  if (c.weather)
    shuffle_weather(f, st.seed);
  if (c.jump_height)
    change_jump(c, st.seed);
  if (c.text_names)
    shuffle_names(f, st.seed);
  if (c.text_menus)
    shuffle_menus(st.seed);
}

inline void tick() {
  st.ticks++;
  if (!st.applied) {
    // wait until the game is done loading its data: the number of forms
    // stays the same for a while. (a save load doesn't wait, see before_load)
    if (st.ticks % 30)
      return;
    GameMap *m = form_map();
    uint32_t n = m ? m->count : 0;
    if (n > 10000 && n == st.forms_seen)
      apply_forms();
    st.forms_seen = n;
    return;
  }
  if (st.ticks % 10)
    return;
  Ptr p = player_in_cell();
  if (!p)
    return;
  if (at<Ptr>(at<Ptr>(p, REF_CELL), CELL_WORLD) != 0)
    pl.been_outside = true;
  else if (!pl.been_outside)
    watch_scenes(st.cfg.skip_intro);
  // the scenes in vault 101 were made for normal gravity
  if (st.cfg.gravity && (pl.been_outside || !st.cfg.safe_story))
    change_gravity(p, st.cfg, st.seed);
  if ((st.cfg.player_special || st.cfg.player_skills) && st.save && !pl.stats_done
      && at<Ptr>(at<Ptr>(p, REF_CELL), CELL_WORLD) != 0)
    change_player_stats(p, st.cfg, st.seed);
}

void __fastcall frame_hook(void *main) {
  tick();
  ((void (__thiscall*)(void*))st.frame_next)(main);
}

// quest stages set by scripts, so a log shows how far a scene got
bool __fastcall stage_hook(void *quest, void*, uint32_t stage) {
  if (readable(quest, F_ID + 4))
    log("quest %08X: stage %u", id_of((Ptr)quest), stage & 0xFFFF);
  return ((bool (__thiscall*)(void*, uint32_t))st.stage_next)(quest, stage);
}

// player stats are changed once per character. remember that in the save
enum { REC_STATS = 0x54535241 }; // 'ARST'
void on_save(void*) {
  uint8_t done = (pl.stats_done ? 1 : 0) | (pl.been_outside ? 2 : 0);
  st.save->WriteRecord(REC_STATS, 1, &done, 1);
}
void on_load(void*) {
  log("loaded a save");
  uint32_t type, version, len;
  pl.stats_done = pl.been_outside = false;
  while (st.save->GetNextRecordInfo(&type, &version, &len)) {
    uint8_t done = 0;
    if (type == REC_STATS && st.save->ReadRecordData(&done, 1) == 1) {
      pl.stats_done = done & 1;
      pl.been_outside = done != 0; // stats are only done outside
    }
  }
}
void on_new_game(void*) {
  log("new game, or a save without data from this mod");
  pl.stats_done = pl.been_outside = false;
} // also for saves from before the mod

// ---- called from arbidoor.cpp ----

// at plugin load, before the game opens its files
// false if the mod should not run at all
inline bool start(const FOSEInterface *fose, int version) {
  write_file(ARB_LOG, "", CREATE_ALWAYS);
  std::string others = other_copies();
  if (!others.empty()) {
    log("SKIPPED everything: there is another arbidoor in the same folder: %s", others.c_str());
    MessageBoxA(0, ("There is more than one arbidoor in Data\\fose\\plugins.\n\nClose the game and delete: " + others).c_str(),
                "arbidoor", MB_OK | MB_ICONWARNING | MB_TOPMOST);
    return false;
  }
  Ini ini;
  ini.parse(read_file(ARB_INI));
  st.cfg.read(ini);
  pick_seed(ini);
  log("arbidoor %d, seed %s, game %08X, fose %08X", version, st.seed_text.c_str(), fose->runtimeVersion, fose->foseVersion);
  std::string set; // so a log says what it was made with
  for (auto &i : ini.vals)
    if (i.first != "seed" && i.second != "1" && i.first.find("_enabled") == std::string::npos)
      set += " " + i.first + "=" + i.second;
  log("safe_story=%d, everything on but:%s", st.cfg.safe_story, set.c_str());
  if (!st.cfg.enabled) {
    log("enabled=0, nothing to do");
    return true;
  }
  if (fose->runtimeVersion != 0x01070030) {
    log("SKIPPED everything but doors: this is not Fallout 3 1.7.0.3");
    return true;
  }
  st.active = true;
  if (st.cfg.dump_scenes)
    dump_scenes("Data\\Fallout3.esm");
  if (st.cfg.npc_armor || st.cfg.loot) {
    PlainFile esm("Data\\Fallout3.esm");
    if (esm.h != INVALID_HANDLE_VALUE)
      st.kid_clothes = child_clothes(esm);
    log("clothes for children: %u", st.kid_clothes.size());
  }
  install_file_hooks(st.cfg, st.seed);
  st.stage_next = hook_call(addr.stage_call, addr.stage_fn, (uint32_t)stage_hook, "logging quest stages");
  st.frame_next = hook_call(addr.frame_call, addr.frame_fn, (uint32_t)frame_hook, "gravity, player stats and new games");

  if (st.cfg.player_special || st.cfg.player_skills || st.cfg.gravity) {
    fose->SetOpcodeBase(0x3AB0); // we have no commands, but saves are tagged with it
    uint32_t me = fose->GetPluginHandle();
    st.save = (const FOSESerializationInterface*)fose->QueryInterface(kInterface_Serialization);
    if (st.save) {
      st.save->SetSaveCallback(me, on_save);
      st.save->SetLoadCallback(me, on_load);
      st.save->SetNewGameCallback(me, on_new_game);
    } else
      log("SKIPPED player stats and remembering you left the vault: can't store things in saves");
  }
  return true;
}

// right before a save is loaded
inline void before_load() { apply_forms(); }

} // namespace rando
