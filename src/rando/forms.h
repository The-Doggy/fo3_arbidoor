// randomizes the game's loaded data (forms): names, loot, enemies, gear,
// stats, sizes, weather, jump height.
//
// this runs once per game start, after the .esm files are loaded and before
// a save or new game is. the game does not write these changes to saves.
// forms are sorted by ID first, so a seed gives the same result every time
// as long as the active DLCs/mods are the same.
#pragma once

#include <set>
#include <unordered_set>
#include "game.h"

namespace rando {

struct Forms {
  std::vector<Ptr> of[T_COUNT];
  std::unordered_set<void*> known;
};

inline GameMap *form_map() {
  if (!readable((void*)addr.all_forms, 4))
    return 0;
  GameMap *m = *(GameMap**)addr.all_forms;
  if (!readable(m, sizeof(GameMap)) || m->nbuckets == 0 || m->nbuckets > 10000000
      || !readable(m->buckets, m->nbuckets * 4))
    return 0;
  return m;
}

inline bool collect(Forms &f) {
  GameMap *m = form_map();
  if (!m)
    return false;
  uint32_t odd = 0;
  for (uint32_t b = 0 ; b < m->nbuckets ; b++)
    for (MapEntry *e = m->buckets[b] ; e ; e = e->next) {
      Ptr p = (Ptr)e->data;
      // FFxxxxxx are made while playing. loading a save deletes them, so
      // nothing may point at them, and they differ from run to run
      if (!p || e->key >> 24 == 0xFF)
        continue;
      if (at<uint32_t>(p, F_ID) != e->key) {
        if (++odd > 1000) { // not the map we think it is
          log("SKIPPED game data: form IDs don't match");
          return false;
        }
        continue;
      }
      int type = at<uint8_t>(p, F_TYPE);
      if (type >= T_COUNT || !vtable_of(type) || at<uint32_t>(p, 0) != vtable_of(type)
          || (at<uint32_t>(p, F_FLAGS) & FLAG_DELETED))
        continue;
      f.of[type].push_back(p);
      f.known.insert(p);
    }
  for (std::vector<Ptr> &v : f.of)
    std::sort(v.begin(), v.end(), [](Ptr a, Ptr b) { return at<uint32_t>(a, F_ID) < at<uint32_t>(b, F_ID); });
  return !f.of[T_NPC].empty() && !f.of[T_WEAP].empty();
}

inline int type_of(Ptr p) { return at<uint8_t>(p, F_TYPE); }
inline uint32_t id_of(Ptr p) { return at<uint32_t>(p, F_ID); }
inline bool is_player(Ptr p) { return id_of(p) == ID_PLAYER_BASE; }

// 0 if there is no usable name
inline GameStr *name_of(Ptr p) {
  uint32_t off = name_at(type_of(p));
  if (!off)
    return 0;
  GameStr *s = &at<GameStr>(p, off);
  if (!s->data || s->len == 0 || s->len > 300 || !readable(s->data, s->len + 1) || strlen(s->data) != s->len)
    return 0;
  return s;
}

inline bool has_script(Ptr p) {
  uint32_t off = script_at(type_of(p));
  return off && at<void*>(p, off) != 0;
}

inline bool is_dad(Ptr p) {
  GameStr *s = name_of(p);
  return s && (!_stricmp(s->data, "Dad") || !_stricmp(s->data, "James"));
}

// people that scripted scenes depend on. dad goes by name too, because it's
// not known if all his versions are marked essential. use before names change
inline bool in_story(Ptr p) {
  return type_of(p) == T_NPC && ((at<uint32_t>(p, ACTOR_FLAGS) & ACTOR_ESSENTIAL) || has_script(p) || is_dad(p));
}

// calls fn(void *&entry) for all entries
template <typename Fn> void each(void *owner, uint32_t off, Fn fn) {
  int n = 0;
  for (Node *i = &at<Node>(owner, off) ; i && n < 10000 ; i = i->next, n++)
    if (i->data)
      fn(i->data);
}

// ---- text ----

inline void shuffle_names(Forms &f, uint64_t seed) {
  // things only swap names with things of the same group
  static const int groups[][8] = {
    { T_NPC, T_CREA },
    { T_WEAP, T_ARMO, T_AMMO, T_MISC, T_KEYM, T_ALCH, T_BOOK, T_NOTE },
    { T_CONT, T_DOOR, T_ACTI, T_TACT, T_TERM, T_FURN },
    { T_CELL, T_WRLD }, { T_QUST }, { T_PERK }
  };
  auto alloc = (char *(__cdecl *)(uint32_t))addr.game_alloc;
  if (!readable((void*)addr.game_alloc, 16)) {
    log("SKIPPED text_names: game memory not found");
    return;
  }
  Rng rng(seed, "names");
  int n = 0, skipped = 0, unique = 0;
  std::string list;
  for (auto &g : groups) {
    // there are many records with the same name, like all kinds of radroaches.
    // these get the same new one
    std::vector<std::pair<GameStr*, size_t> > at_; // name, its place in 'names'
    std::vector<std::string> names;
    std::map<std::string, size_t> index;
    for (int type : g)
      for (Ptr p : f.of[type]) {
        GameStr *s = is_player(p) ? 0 : name_of(p); // the player's names the .arb
        if (s && is_internal(s->data)) { // nobody is meant to see these
          if (skipped++ < 20)
            list += std::string(" ") + s->data;
        } else if (s) {
          std::string key = type == T_NPC && is_dad(p) ? "dad" : lower(trim(s->data)); // he's also called james
          auto it = index.insert({ key, names.size() });
          if (it.second)
            names.push_back(s->data);
          at_.push_back({ s, it.first->second });
        }
      }
    std::vector<size_t> to(names.size());
    for (size_t i = 0 ; i < to.size() ; i++)
      to[i] = i;
    for (size_t i = to.size() ; i > 1 ; i--) // one big circle, so nothing keeps its name
      std::swap(to[i - 1], to[rng.below((uint32_t)i - 1)]);
    for (auto &a : at_) {
      const std::string &name = names[to[a.second]];
      // everyone needs their own copy, in case the game frees it. the old one is
      // left behind, something may still point to it
      char *copy = alloc((uint32_t)name.size() + 1);
      if (!copy)
        continue;
      memcpy(copy, name.c_str(), name.size() + 1);
      a.first->data = copy;
      a.first->len = a.first->size = (uint16_t)name.size();
      n++;
    }
    unique += names.size();
  }
  log("text_names: shuffled %d (%d different), left out %d internal names:%s", n, unique, skipped, list.c_str());
}

struct Setting { void *vtbl; union { char *s; float f; int i; } v; const char *name; };

template <typename Fn> bool each_setting(Fn fn) {
  if (!readable((void*)addr.settings, 4))
    return false;
  uint32_t all = *(uint32_t*)addr.settings;
  if (!readable((void*)all, 0x120))
    return false;
  GameMap *m = &at<GameMap>((void*)all, 0x10C);
  if (m->nbuckets == 0 || m->nbuckets > 1000000 || !readable(m->buckets, m->nbuckets * 4))
    return false;
  for (uint32_t b = 0 ; b < m->nbuckets ; b++)
    for (MapEntry *e = m->buckets[b] ; e ; e = e->next) {
      Setting *s = (Setting*)e->data;
      if (!readable(e, sizeof(*e)) || !readable(s, sizeof(*s)) || !readable(s->name, 2))
        return false;
      fn(s);
    }
  return true;
}

inline void shuffle_menus(uint64_t seed) {
  std::map<std::string, Setting*> found; // sorted by name
  each_setting([&](Setting *s) {
    if ((s->name[0] != 's' && s->name[0] != 'S') || !readable(s->v.s, 1))
      return;
    // skip formats, codes and paths, those break things
    size_t len = strlen(s->v.s);
    if (len >= 2 && !strpbrk(s->v.s, "%&<\\/._"))
      found[lower(s->name)] = s;
  });
  std::vector<char*> strs;
  for (auto &i : found)
    strs.push_back(i.second->v.s);
  Rng(seed, "menus").shuffle(strs);
  size_t n = 0;
  for (auto &i : found)
    i.second->v.s = strs[n++];
  log("text_menus: shuffled %u", n);
}

// ---- items ----

enum { ITEM_KEEP, ITEM_THING, ITEM_STACK, ITEM_WEAPON, ITEM_THROWN, ITEM_BODY, ITEM_HEAD,
       ITEM_KID_BODY, ITEM_KID_HEAD, ITEM_KINDS };

struct Items {
  std::vector<Ptr> pool[ITEM_KINDS];

  // things that are quest related, scripted, hidden or nameless stay put
  static bool ok(Ptr p) {
    if ((at<uint32_t>(p, F_FLAGS) & FLAG_QUEST_ITEM) || has_script(p) || !name_of(p))
      return false;
    switch (type_of(p)) {
    case T_WEAP: return !(at<uint8_t>(p, WEAP_FLAGS1) & (WEAP_EMBEDDED | WEAP_NONPLAYABLE));
    case T_ARMO: return !(at<uint32_t>(p, ARMO_FLAGS) & ARMO_NONPLAYABLE);
    case T_AMMO: return !(at<uint32_t>(p, AMMO_FLAGS) & AMMO_NONPLAYABLE);
    case T_MISC: case T_ALCH: case T_BOOK: return true;
    }
    return false;
  }
  // caps and ammo come in piles, so they only swap with each other
  static int loot_kind(Ptr p) {
    return !ok(p) ? ITEM_KEEP : type_of(p) == T_AMMO || id_of(p) == ID_CAPS ? ITEM_STACK : ITEM_THING;
  }
  static int gear_kind(Ptr p) {
    if (!ok(p))
      return ITEM_KEEP;
    if (type_of(p) == T_WEAP)
      return at<uint32_t>(p, WEAP_FLAGS2) & WEAP_PLAYER_ONLY ? ITEM_KEEP
             : at<uint8_t>(p, WEAP_TYPE) >= WEAP_FIRST_THROWN ? ITEM_THROWN : ITEM_WEAPON;
    if (type_of(p) == T_ARMO) {
      uint32_t slots = at<uint32_t>(p, ARMO_SLOTS);
      return slots & 0x4 ? ITEM_BODY       // upper body
             : slots & 0x4E03 ? ITEM_HEAD  // head, hair, headband, hat, glasses, mask
             : ITEM_KEEP;
    }
    return ITEM_KEEP;
  }
  // 'kids' and 'adults': clothes they wear in the unchanged game. nothing in an
  // item says who it fits, so that's how we know
  Items(Forms &f, const std::unordered_set<void*> &kids, const std::unordered_set<void*> &adults) {
    for (int type : { T_WEAP, T_ARMO, T_AMMO, T_MISC, T_ALCH, T_BOOK })
      for (Ptr p : f.of[type]) {
        int gear = gear_kind(p);
        bool clothes = gear == ITEM_BODY || gear == ITEM_HEAD, kid = clothes && kids.count(p);
        if (!kid || adults.count(p)) { // adults put on what they carry, so not as loot either
          pool[loot_kind(p)].push_back(p);
          pool[gear].push_back(p);
        }
        // some hats are for both, but a body that adults wear is an adult's
        if (kid && (gear == ITEM_HEAD || !adults.count(p)))
          pool[gear == ITEM_BODY ? ITEM_KID_BODY : ITEM_KID_HEAD].push_back(p);
      }
  }
  Ptr pick(int kind, Rng &rng) { return pool[kind][rng.below(pool[kind].size())]; }
};

// leveled list entries hold a form and some numbers. which of the first two
// fields is the form isn't documented for fo3, so look: it's the one that
// always points at a form we know. -1 if neither does
inline int entry_form_offset(Forms &f) {
  uint32_t total = 0, hit[2] = { 0, 0 };
  bool bad = false;
  for (int type : { T_LVLI, T_LVLC, T_LVLN })
    for (Ptr list : f.of[type])
      each(list, LIST_ENTRIES, [&](void *&e) {
        if (bad || !readable(e, 8)) {
          bad = true;
          return;
        }
        total++;
        hit[0] += f.known.count(at<void*>(e, 0));
        hit[1] += f.known.count(at<void*>(e, 4));
      });
  if (bad || total < 10)
    return -1;
  // some may point at types we don't collect
  return hit[0] * 100 > total * 95 ? 0 : hit[1] * 100 > total * 95 ? 4 : -1;
}

// 1 child, 0 adult, -1 no idea
inline int is_child(Ptr npc) {
  Ptr race = at<Ptr>(npc, NPC_RACE);
  return !readable(race, RACE_FLAGS + 4) ? -1 : (at<uint32_t>(race, RACE_FLAGS) & RACE_CHILD) != 0;
}

// 'kid_ids': clothes known to be for children, also if nobody wears them
inline void shuffle_items(Forms &f, const Config &c, uint64_t seed, const std::set<uint32_t> &kid_ids) {
  int entry = entry_form_offset(f), n_loot = 0, n_weap = 0, n_armo = 0, n_kids = 0;

  // who has what before we touch it. [0] adults, [1] children, with all the
  // leveled lists their things come from
  std::unordered_set<void*> has[2];
  for (Ptr npc : f.of[T_NPC]) {
    int child = is_child(npc);
    if (is_player(npc) || child < 0)
      continue;
    auto &mine = has[child];
    std::vector<Ptr> todo;
    auto visit = [&](Ptr p) {
      if (f.known.count(p) && mine.insert(p).second && type_of(p) == T_LVLI)
        todo.push_back(p);
    };
    each(npc, ACTOR_ITEMS, [&](void *&e) { visit(((ItemCount*)e)->form); });
    if (entry >= 0)
      for (size_t i = 0 ; i < todo.size() ; i++) { // grows
        Ptr list = todo[i];
        each(list, LIST_ENTRIES, [&](void *&e) { visit(at<Ptr>(e, entry)); });
      }
  }
  for (Ptr p : f.of[T_ARMO])
    if (kid_ids.count(id_of(p)))
      has[1].insert(p);
  Items items(f, has[1], has[0]);
  Rng loot(seed, "loot"), weap(seed, "npc_weapons"), armo(seed, "npc_armor"),
      kid_armo(seed, "child_armor");

  auto swap_loot = [&](Ptr &p) {
    int kind = Items::loot_kind(p);
    if (kind != ITEM_KEEP) {
      Ptr to = items.pick(kind, loot); // roll even if it's off, see Rng
      if (c.loot) {
        p = to;
        n_loot++;
      }
    }
  };
  // something else than what they had, if there is anything
  auto other = [&](int kind, Rng &rng, Ptr had) {
    Ptr p = items.pick(kind, rng);
    for (int i = 0 ; i < 5 && p == had ; i++)
      p = items.pick(kind, rng);
    return p;
  };
  // weapons and clothes of people have their own toggles
  auto swap_gear = [&](Ptr &p) {
    int kind = Items::gear_kind(p);
    if (kind == ITEM_WEAPON || kind == ITEM_THROWN) {
      if (c.npc_weapons) {
        p = other(kind, weap, p);
        n_weap++;
      }
    } else if (kind == ITEM_BODY || kind == ITEM_HEAD) {
      if (c.npc_armor) {
        p = other(kind, armo, p);
        n_armo++;
      }
    } else if (type_of(p) != T_WEAP && type_of(p) != T_ARMO)
      swap_loot(p);
  };

  // children only trade clothes with each other
  auto swap_kid = [&](Ptr &p) {
    int kind = Items::gear_kind(p);
    if (kind != ITEM_BODY && kind != ITEM_HEAD)
      return;
    kind = kind == ITEM_BODY ? ITEM_KID_BODY : ITEM_KID_HEAD;
    if (c.npc_armor && !items.pool[kind].empty()) {
      p = other(kind, kid_armo, p);
      n_kids++;
    }
  };

  for (Ptr npc : f.of[T_NPC]) {
    int child = is_child(npc);
    if (is_player(npc) || child < 0 || (c.safe_story && in_story(npc)))
      continue;
    each(npc, ACTOR_ITEMS, [&](void *&e) {
      Ptr &p = ((ItemCount*)e)->form;
      if (!f.known.count(p))
        return;
      Ptr had = p;
      if (child)
        swap_kid(p);
      else
        swap_gear(p);
      if (type_of(had) == T_ARMO && is_dad(npc)) // there's one for each scene
        log("dad %08X wears: %s -> %s", id_of(npc), name_of(had) ? name_of(had)->data : "?",
            p == had ? "same" : name_of(p)->data);
    });
  }

  for (int type : { T_CONT, T_CREA })
    for (Ptr owner : f.of[type])
      each(owner, type == T_CONT ? CONT_ITEMS : ACTOR_ITEMS, [&](void *&e) {
        Ptr &p = ((ItemCount*)e)->form;
        // a creature's weapon is how it attacks
        if (f.known.count(p) && !(type == T_CREA && type_of(p) == T_WEAP))
          swap_loot(p);
      });

  if (entry < 0)
    log("SKIPPED leveled lists (part of loot and npc gear): unknown layout");
  else
    for (Ptr list : f.of[T_LVLI]) {
      // leveled lists that people get their inventory from count as gear
      bool adult = has[0].count(list) != 0, child = has[1].count(list) != 0;
      each(list, LIST_ENTRIES, [&](void *&e) {
        Ptr &p = at<Ptr>(e, entry);
        if (!f.known.count(p))
          return;
        int kind = Items::gear_kind(p);
        if (child && (kind == ITEM_BODY || kind == ITEM_HEAD)) {
          if (!adult) // if it's for both, nothing else fits both
            swap_kid(p);
        } else if (adult || child)
          swap_gear(p);
        else
          swap_loot(p);
      });
    }
  log("loot: %d, npc_weapons: %d, npc_armor: %d, children: %d (%u outfits, %u hats)", n_loot, n_weap,
      n_armo, n_kids, items.pool[ITEM_KID_BODY].size(), items.pool[ITEM_KID_HEAD].size());
}

// ---- enemies ----

// most enemies come from leveled lists. any creature that is in one of those
// can now show up in any other, same for people (raiders, mercs, ...)
inline void shuffle_enemies(Forms &f, uint64_t seed) {
  int entry = entry_form_offset(f), n = 0;
  if (entry < 0) {
    log("SKIPPED enemy_types: unknown layout");
    return;
  }
  Rng rng(seed, "enemy_types");
  static const int kinds[2][2] = { { T_LVLC, T_CREA }, { T_LVLN, T_NPC } };
  for (auto &k : kinds) {
    std::vector<Ptr*> spots;
    std::vector<Ptr> pool;
    std::unordered_set<void*> seen; // each kind of enemy is equally likely
    for (Ptr list : f.of[k[0]])
      each(list, LIST_ENTRIES, [&](void *&e) {
        Ptr &p = at<Ptr>(e, entry);
        if (!f.known.count(p) || type_of(p) != k[1] || is_player(p) || has_script(p))
          return;
        spots.push_back(&p);
        if (seen.insert(p).second)
          pool.push_back(p);
      });
    for (Ptr *p : spots)
      *p = pool[rng.below(pool.size())];
    n += spots.size();
  }
  log("enemy_types: %d", n);
}

// ---- actors ----

inline void change_actors(Forms &f, const Config &c, uint64_t seed) {
  Rng size(seed, "npc_size"), csize(seed, "creature_size"), special(seed, "npc_special"), skills(seed, "npc_skills");
  int n = 0, story = 0;
  for (Ptr p : f.of[T_NPC]) {
    if (is_player(p))
      continue;
    if (is_dad(p)) {
      std::string items;
      each(p, ACTOR_ITEMS, [&](void *&e) {
        Ptr i = ((ItemCount*)e)->form;
        char s[12];
        snprintf(s, sizeof(s), " %08X", f.known.count(i) ? id_of(i) : 0);
        items += s;
      });
      log("dad: %08X, flags %08X, script %d, height %.2f, items%s", id_of(p), at<uint32_t>(p, ACTOR_FLAGS),
          has_script(p), at<float>(p, NPC_HEIGHT), items.c_str());
    }
    if (c.safe_story && in_story(p)) {
      story++;
      continue;
    }
    float &h = at<float>(p, NPC_HEIGHT);
    if (c.npc_size && h > 0.05f && h < 10) {
      float mult = size.real(c.npc_size_r.lo, c.npc_size_r.hi);
      if (in_story(p)) // must still fit through doors to get where scripts send them
        mult = std::min(std::max(mult, 0.85f), 1.1f);
      h *= mult;
    }
    if (c.npc_special)
      for (int i = 0 ; i < SPECIAL_COUNT ; i++)
        at<uint8_t>(p, ACTOR_SPECIAL + i) = special.between(1, 10);
    if (c.npc_skills)
      for (int i = 0 ; i < SKILL_COUNT ; i++)
        at<uint8_t>(p, NPC_SKILLS + i) = skills.between(5, 100);
    n++;
  }
  for (Ptr p : f.of[T_CREA]) {
    float &s = at<float>(p, CREA_SCALE);
    if (c.creature_size && s > 0.05f && s < 10)
      s *= csize.real(c.creature_size_r.lo, c.creature_size_r.hi);
    if (c.npc_special)
      for (int i = 0 ; i < SPECIAL_COUNT ; i++)
        at<uint8_t>(p, ACTOR_SPECIAL + i) = special.between(1, 10);
    n++;
  }
  // 'auto calculated' people get their numbers from their class
  if (c.npc_special)
    for (Ptr p : f.of[T_CLASS])
      for (int i = 0 ; i < SPECIAL_COUNT ; i++)
        at<uint8_t>(p, CLASS_SPECIAL + i) = special.between(1, 10);
  log("npc/creature size, special and skills: %d actors, %d story people left alone", n, story);
}

// ---- world ----

// weathers trade looks: sky, clouds, fog, light, rain, sounds
inline void shuffle_weather(Forms &f, uint64_t seed) {
  // 0x18 image spaces, textures, colors, rain, fog, sounds 0x188 | 0x2F0 number of cloud layers
  static const uint32_t part[2][2] = { { 0x18, 0x170 }, { 0x2F0, 4 } };
  // vtables of the objects inside that. they come along, so must be the same
  static const uint32_t vt[] = { 0x18, 0x2C, 0x38, 0x44, 0x50, 0xA0 };
  std::vector<Ptr> w = f.of[T_WTHR];
  for (Ptr p : w)
    for (uint32_t v : vt)
      if (at<uint32_t>(p, v) != at<uint32_t>(w[0], v)) {
        log("SKIPPED weather: unknown layout");
        return;
      }
  std::vector<std::string> looks;
  for (Ptr p : w)
    looks.push_back(std::string((char*)p + part[0][0], part[0][1]) + std::string((char*)p + part[1][0], part[1][1]));
  Rng(seed, "weather").shuffle(looks);
  for (size_t i = 0 ; i < w.size() ; i++) {
    memcpy(w[i] + part[0][0], looks[i].data(), part[0][1]);
    memcpy(w[i] + part[1][0], looks[i].data() + part[0][1], part[1][1]);
  }
  log("weather: shuffled %u", w.size());
}

inline void change_jump(const Config &c, uint64_t seed) {
  float mult = Rng(seed, "jump_height").real(c.jump_r.lo, c.jump_r.hi);
  int n = 0;
  each_setting([&](Setting *s) {
    bool jump = !_stricmp(s->name, "fJumpHeightMin"),
         fall = !_stricmp(s->name, "fJumpFallHeightMin"); // how far you can fall unhurt
    if (jump || (fall && mult > 1)) {
      s->v.f *= mult;
      n += jump;
    }
  });
  if (n)
    log("jump_height: x%.2f", mult);
  else
    log("SKIPPED jump_height: setting not found");
}

} // namespace rando
