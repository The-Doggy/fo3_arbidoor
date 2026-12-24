// shared bits: seeded randomness, ini parsing, settings.
// nothing in here touches windows or the game, so tests/ can run it anywhere.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace rando {

inline uint64_t hash_str(const char *s, uint64_t h = 0xCBF29CE484222325ull) {
  for ( ; *s ; s++)
    h = (h ^ (uint8_t)*s) * 0x100000001B3ull; // FNV-1a
  return h;
}

// splitmix64. every category gets its own stream (seed + name), so turning
// one category on or off never changes what the others roll.
struct Rng {
  uint64_t state;
  Rng(uint64_t seed, const char *stream) : state(hash_str(stream) ^ (seed * 0x9E3779B97F4A7C15ull)) { next(); }

  uint64_t next() {
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }
  // 0 .. n-1
  uint32_t below(uint32_t n) { return n ? (uint32_t)(((next() >> 32) * n) >> 32) : 0; }
  // lo .. hi, both included
  int between(int lo, int hi) { return hi <= lo ? lo : lo + (int)below(hi - lo + 1); }
  float real(float lo, float hi) { return lo + (hi - lo) * (float)((next() >> 40) / 16777216.0); }

  template <typename T> void shuffle(std::vector<T> &v) {
    for (size_t i = v.size() ; i > 1 ; i--)
      std::swap(v[i - 1], v[below((uint32_t)i)]);
  }
};

inline std::string lower(std::string s) {
  for (char &c : s)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  return s;
}

inline std::string trim(const std::string &s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// names that only the people who made the game should see, like raceHispanicM06
// or CG02CakeSpeech. RadAway and MacCready are fine
inline bool is_internal(const std::string &s) {
  int up = 0, digits = 0, run = 0, long_words = 0;
  bool hump = false;
  for (size_t i = 0 ; i < s.size() ; i++) {
    char c = s[i];
    bool u = c >= 'A' && c <= 'Z', l = c >= 'a' && c <= 'z', d = c >= '0' && c <= '9';
    if (c == '_')
      return s.find(' ') == std::string::npos;
    if (!u && !l && !d)
      return false; // spaces, punctuation, other languages
    if (u && i > 0 && s[i - 1] >= 'a' && s[i - 1] <= 'z') {
      hump = true;
      long_words += run >= 4;
      run = 0;
    }
    up += u;
    digits += d;
    run += !d;
  }
  long_words += run >= 4;
  if (s.empty())
    return false;
  bool numbered = digits >= 2 && s.size() >= 6 && s[s.size() - 2] == '0' && s[s.size() - 1] <= '9'; // Raider01
  return (hump && (digits || long_words >= 2)) || (up && s[0] >= 'a' && s[0] <= 'z') || numbered;
}

// 'key=value' lines, keys are case insensitive.
// any line that does not start with a letter is a comment.
struct Ini {
  std::map<std::string, std::string> vals;

  void parse(const std::string &text) {
    size_t pos = 0;
    while (pos < text.size()) {
      size_t end = text.find('\n', pos);
      if (end == std::string::npos)
        end = text.size();
      std::string line = trim(text.substr(pos, end - pos));
      pos = end + 1;
      if (line.empty() || lower(line.substr(0, 1))[0] < 'a' || lower(line.substr(0, 1))[0] > 'z')
        continue;
      size_t eq = line.find('=');
      if (eq != std::string::npos)
        vals[lower(trim(line.substr(0, eq)))] = trim(line.substr(eq + 1));
    }
  }
  std::string str(const char *key) const {
    auto it = vals.find(key);
    return it == vals.end() ? "" : it->second;
  }
  // like the original: '1' is on, anything else is off. missing keeps the default
  int flag(const char *key, int def) const {
    auto it = vals.find(key);
    return it == vals.end() ? def : it->second == "1";
  }
  float num(const char *key, float def, float lo, float hi) const {
    auto it = vals.find(key);
    if (it == vals.end())
      return def;
    char *end = 0;
    float v = strtof(it->second.c_str(), &end);
    if (end == it->second.c_str() || !(v >= lo)) // also catches nan
      return end == it->second.c_str() ? def : lo;
    return v > hi ? hi : v;
  }
};

struct Range {
  float lo, hi;
  int roll(Rng &rng) const { return rng.between((int)lo, (int)hi); } // whole numbers
};

struct Config {
  int enabled, doors, safe_story, dump_scenes, skip_intro, help_stuck, new_game_menu;
  std::string play_scene;
  // text
  int text_names, text_dialogue, text_tags, text_documents, text_quests, text_descriptions, text_choices, text_terminals, text_menus;
  // sound
  int voice_lines, voice_keep_speaker, sound_effects, log_voices;
  // world
  int gravity, weather, jump_height;
  // actors
  int npc_size, creature_size, npc_special, npc_skills, player_special, player_skills;
  int enemy_types, npc_weapons, npc_armor;
  // items
  int loot;
  Range gravity_r, jump_r, npc_size_r, creature_size_r;
  Range npc_special_r, npc_skills_r, player_special_r, player_skills_r;
  bool player_special_roll, player_skills_roll; // has a min or max, so roll new numbers

  void read(const Ini &ini) {
    enabled           = ini.flag("enabled", 1);
    doors             = ini.flag("doors", 1);
    safe_story        = ini.flag("safe_story", 0);
    skip_intro        = (int)ini.num("skip_intro", 0, 0, 3);
    help_stuck        = ini.flag("help_stuck", 1);
    new_game_menu     = ini.flag("new_game_menu", 1);
    play_scene        = ini.str("play_scene");
    dump_scenes       = (int)ini.num("dump_scenes", 0, 0, 2);
    text_names        = ini.flag("text_names", 1);
    text_dialogue     = ini.flag("text_dialogue", 1);
    text_tags         = ini.flag("text_tags", 0);
    text_documents    = ini.flag("text_documents", 1);
    text_quests       = ini.flag("text_quests", 1);
    text_descriptions = ini.flag("text_descriptions", 1);
    text_choices      = ini.flag("text_choices", 1);
    text_terminals    = ini.flag("text_terminals", 1);
    text_menus        = ini.flag("text_menus", 0);
    voice_lines       = ini.flag("voice_lines", 1);
    voice_keep_speaker = ini.flag("voice_keep_speaker", 0);
    log_voices        = ini.flag("log_voices", 1);
    sound_effects     = ini.flag("sound_effects", 0);
    gravity           = ini.flag("gravity", 1);
    weather           = ini.flag("weather", 1);
    jump_height       = ini.flag("jump_height", 1);
    npc_size          = ini.flag("npc_size", 1);
    creature_size     = ini.flag("creature_size", 1);
    npc_special       = ini.flag("npc_special", 1);
    npc_skills        = ini.flag("npc_skills", 1);
    player_special    = ini.flag("player_special", 1);
    player_skills     = ini.flag("player_skills", 1);
    enemy_types       = ini.flag("enemy_types", 1);
    npc_weapons       = ini.flag("npc_weapons", 1);
    npc_armor         = ini.flag("npc_armor", 1);
    loot              = ini.flag("loot", 1);
    gravity_r       = range(ini, "gravity", 0.5f, 1.5f, 0.1f, 5.0f);
    jump_r          = range(ini, "jump_height", 1.0f, 3.0f, 0.1f, 20.0f);
    npc_size_r      = range(ini, "npc_size", 0.6f, 1.5f, 0.1f, 5.0f);
    creature_size_r = range(ini, "creature_size", 0.4f, 2.0f, 0.1f, 5.0f);
    npc_special_r    = range(ini, "npc_special", 1, 10, 1, 10);
    npc_skills_r     = range(ini, "npc_skills", 5, 100, 0, 100);
    player_special_r = range(ini, "player_special", 1, 10, 1, 10);
    player_skills_r  = range(ini, "player_skills", 5, 100, 0, 100);
    player_special_roll = !(ini.str("player_special_min") + ini.str("player_special_max")).empty();
    player_skills_roll  = !(ini.str("player_skills_min") + ini.str("player_skills_max")).empty();
  }

  // enabled=0 while the game runs
  void all_off() {
    play_scene = "";
    safe_story = skip_intro = help_stuck = new_game_menu = text_names = text_menus = gravity = weather = jump_height = npc_size = creature_size
      = npc_special = npc_skills = player_special = player_skills = enemy_types = npc_weapons = npc_armor = loot = 0;
  }

  // everything that changes loaded game data, to see if there's something to do
  std::string forms_key() const {
    std::string k;
    for (int v : { safe_story, text_names, text_menus, weather, jump_height, npc_size, creature_size, npc_special,
                   npc_skills, enemy_types, npc_weapons, npc_armor, loot })
      k += std::to_string(v) + " ";
    for (const Range &r : { jump_r, npc_size_r, creature_size_r, npc_special_r, npc_skills_r })
      k += std::to_string(r.lo) + " " + std::to_string(r.hi) + " ";
    return k;
  }

  static Range range(const Ini &ini, const char *name, float lo, float hi, float min, float max) {
    Range r = { ini.num((std::string(name) + "_min").c_str(), lo, min, max),
                ini.num((std::string(name) + "_max").c_str(), hi, min, max) };
    if (r.lo > r.hi && ini.str((std::string(name) + "_min").c_str()).empty())
      r.lo = r.hi; // only one is set, so that one counts
    else if (r.lo > r.hi && ini.str((std::string(name) + "_max").c_str()).empty())
      r.hi = r.lo;
    else if (r.lo > r.hi)
      std::swap(r.lo, r.hi);
    return r;
  }
};

} // namespace rando
