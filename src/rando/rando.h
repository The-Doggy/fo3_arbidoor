// puts the categories together. frando3.cpp calls these.
#pragma once

#include <ctime>
#include "crash.h"
#include "dump.h"
#include "filehook.h"
#include "forms.h"
#include "player.h"
#include "menu.h"
#include "play.h"
#include "../fose_types.h"

namespace rando {

void (*near_door)(Ptr player) = 0; // the door randomizer's, see frando3.cpp

struct {
  Config cfg;
  uint64_t seed = 0;
  std::string seed_text;
  bool own_seed = false;  // seed= is set in the .ini
  bool active = false;    // right game version and enabled
  bool applied = false;   // forms are done
  bool no_data = false;   // or can't be
  std::string applied_key; // the settings they were done with
  Plan plan;
  bool played = false;    // there was a player in the world
  std::string ini_text;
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

// can be called again after settings change
inline void apply_forms() {
  const Config &c = st.cfg;
  std::string key = c.forms_key();
  if (!st.active || st.no_data || (st.applied && key == st.applied_key))
    return;
  Forms f;
  if (!collect(f)) {
    if (form_map())
      st.no_data = st.applied = true; // no point in trying again
    log("SKIPPED game data: not found");
    return;
  }
  if (!st.applied) { // everything is still like it came from the files
    st.plan = Plan();
    changes.clear();
    moved_weather.from.clear();
    st.plan.entry = entry_form_offset(f);
    plan_items(f, st.plan, st.kid_clothes);
    plan_enemies(f, st.plan);
    plan_names(f, st.plan);
  } else
    undo_changes(f, st.plan.entry);
  st.applied = true;
  st.applied_key = key;
  // items need the names, so names go last
  if (c.loot || c.npc_weapons || c.npc_armor)
    shuffle_items(f, st.plan, c, st.seed);
  if (c.enemy_types)
    shuffle_enemies(f, st.plan, st.seed);
  if (c.npc_size || c.creature_size || c.npc_special || c.npc_skills)
    change_actors(f, c, st.seed);
  if (c.weather)
    shuffle_weather(f, st.seed);
  if (c.jump_height)
    change_jump(c, st.seed);
  if (c.text_names)
    shuffle_names(f, st.plan, st.seed);
  if (c.text_menus)
    shuffle_menus(st.seed);
}

inline std::string not_on(const Ini &ini) { // so a log says what it was made with
  std::string set;
  for (auto &i : ini.vals)
    if (i.first != "seed" && !i.second.empty() && i.second != "1" && i.first.find("_enabled") == std::string::npos)
      set += " " + i.first + "=" + i.second;
  return set;
}

// the game reads text and sounds when it starts, those can't change later
static const struct { const char *name; int Config::*value; } restart_only[] = {
  { "text_dialogue", &Config::text_dialogue }, { "text_tags", &Config::text_tags },
  { "text_documents", &Config::text_documents }, { "text_quests", &Config::text_quests },
  { "text_descriptions", &Config::text_descriptions }, { "text_choices", &Config::text_choices },
  { "text_terminals", &Config::text_terminals }, { "voice_lines", &Config::voice_lines },
  { "voice_keep_speaker", &Config::voice_keep_speaker }, { "sound_effects", &Config::sound_effects },
  { "dump_scenes", &Config::dump_scenes },
};

// look at the .ini again. if it's gone or being written right now, keep what we have
inline void reload_settings() {
  if (!st.active)
    return;
  std::string text = read_file(ARB_INI);
  if (text == st.ini_text)
    return;
  Ini ini;
  ini.parse(text);
  if (ini.vals.empty()) {
    log(ARB_INI " is missing or empty, keeping the settings");
    return;
  }
  st.ini_text = text;
  Config c;
  c.read(ini);
  if (!c.enabled)
    c.all_off();
  log("new settings: enabled=%d, everything on but:%s", c.enabled, not_on(ini).c_str());
  std::string later;
  for (auto &r : restart_only)
    if (c.*r.value != st.cfg.*r.value) {
      later += std::string(" ") + r.name;
      c.*r.value = st.cfg.*r.value;
    }
  if (!ini.str("seed").empty() && ini.str("seed") != st.seed_text)
    later += " seed";
  if (!later.empty())
    log("restart the game for:%s", later.c_str());
  st.cfg = c;
  fh.cfg.log_voices = c.log_voices;
}

// the choices go to the .ini, so they are still there when a save is loaded
inline void menu_done() {
  std::string text = read_file(ARB_INI);
  for (auto &t : toggles)
    if (menu.picked.*t.value != st.cfg.*t.value)
      text = set_in_ini(text, t.key, menu.picked.*t.value ? "1" : "0");
  if (text != read_file(ARB_INI)) {
    write_file(ARB_INI, text.c_str(), CREATE_ALWAYS);
    reload_settings();
    for (auto &t : toggles) // can't write there? then they count until you load a save
      if (st.cfg.*t.value != menu.picked.*t.value) {
        log("couldn't store %s in " ARB_INI, t.key);
        st.cfg.*t.value = menu.picked.*t.value;
      }
  }
  apply_forms();
}

inline void tick() {
  if (st.ticks++ == 0)
    log_crashes(); // now, so it comes after the game's own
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
  if (menu.state != MENU_IDLE) { // each frame, or it feels slow. nothing else runs until it's done
    if (!player_in_cell())
      menu.state = MENU_IDLE; // back in the main menu
    else if (run_menu())
      menu_done();
    return;
  }
  if (st.ticks % 10)
    return;
  Ptr p = player_in_cell();
  if (!p) {
    menu.shown = false;
    // still in the first main menu, so a new game can have new settings too
    if (!st.played && st.ticks % 60 == 0) {
      reload_settings();
      apply_forms();
    }
    return;
  }
  st.played = true;
  if (near_door)
    near_door(p);
  log_sky(p, scene.clock());
  if (!new_game_started())
    menu.shown = false; // the next new game asks again
  else if (!menu.shown) {
    menu.shown = true;
    reload_settings(); // show what the file says now
    if (st.cfg.new_game_menu) {
      open_menu(st.cfg);
      return;
    }
    apply_forms();
  }
  if (at<Ptr>(at<Ptr>(p, REF_CELL), CELL_WORLD) != 0)
    pl.been_outside = true;
  watch_scenes(pl.been_outside || play.want >= 0 ? 0 : st.cfg.skip_intro);
  if (st.cfg.help_stuck) {
    watch_walks();
    watch_dad_die();
  }
  watch_play();
  // the scenes in vault 101 were made for normal gravity
  bool on = st.cfg.gravity && (pl.been_outside || !st.cfg.safe_story);
  if (on || pl.base_gravity != 0) // it was on before, so put it back
    change_gravity(p, st.cfg, st.seed, on);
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
inline void play_from_ini() {
  play.want = -1; // not the one of the game before
  rescue.actors.clear();
  if (!st.cfg.play_scene.empty() && st.cfg.play_scene != "0") {
    std::string wrong = ask_for_scene(st.cfg.play_scene);
    if (!wrong.empty())
      log("SKIPPED play_scene: %s", wrong.c_str());
  }
}
void on_load(void*) {
  log("loaded a save");
  play_from_ini();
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
  play_from_ini();
  pl.stats_done = pl.been_outside = false;
} // also for saves from before the mod

// ---- called from frando3.cpp ----

// at plugin load, before the game opens its files
// false if the mod should not run at all
inline bool start(const FOSEInterface *fose, int version) {
  write_file(ARB_LOG, "", CREATE_ALWAYS);
  std::string others = other_copies();
  if (!others.empty()) {
    log("SKIPPED everything: there is another copy of this mod in the same folder: %s", others.c_str());
    MessageBoxA(0, ("There is more than one copy of this mod in Data\\fose\\plugins. It used to be called arbidoor.\n\nClose the game and delete: " + others).c_str(),
                "frando3", MB_OK | MB_ICONWARNING | MB_TOPMOST);
    return false;
  }
  // keep the settings and seed from before the new name, if there are no new ones
  if (CopyFileA(OLD_INI, ARB_INI, TRUE))
    log("copied your settings from " OLD_INI " to " ARB_INI);
  if (CopyFileA(OLD_SEED, ARB_SEED, TRUE))
    log("copied your seed from " OLD_SEED " to " ARB_SEED);
  Ini ini;
  st.ini_text = read_file(ARB_INI);
  ini.parse(st.ini_text);
  st.cfg.read(ini);
  pick_seed(ini);
  log("frando3 %d, seed %s, game %08X, fose %08X", version, st.seed_text.c_str(), fose->runtimeVersion, fose->foseVersion);
  log("safe_story=%d, everything on but:%s", st.cfg.safe_story, not_on(ini).c_str());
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
    dump_scenes(st.cfg.dump_scenes);
  {
    PlainFile esm("Data\\Fallout3.esm");
    if (esm.h != INVALID_HANDLE_VALUE)
      st.kid_clothes = child_clothes(esm);
    log("clothes for children: %u", st.kid_clothes.size());
  }
  install_file_hooks(st.cfg, st.seed);
  st.stage_next = hook_call(addr.stage_call, addr.stage_fn, (uint32_t)stage_hook, "logging quest stages");
  st.frame_next = hook_call(addr.frame_call, addr.frame_fn, (uint32_t)frame_hook, "gravity, player stats and new games");

  fose->SetOpcodeBase(0x3AB0); // saves are tagged with it too
  if (!fose->RegisterCommand(play_scene_command()))
    log("SKIPPED the PlayScene command: FOSE said no");
  uint32_t me = fose->GetPluginHandle();
  st.save = (const FOSESerializationInterface*)fose->QueryInterface(kInterface_Serialization);
  if (st.save) {
    st.save->SetSaveCallback(me, on_save);
    st.save->SetLoadCallback(me, on_load);
    st.save->SetNewGameCallback(me, on_new_game);
  } else
    log("SKIPPED player stats and remembering you left the vault: can't store things in saves");
  return true;
}

// right before a save is loaded
inline void before_load() {
  menu.state = MENU_IDLE;
  reload_settings();
  apply_forms();
}

} // namespace rando
