// where things are in fallout3.exe 1.7.0.3 (the patched / GOG one) and in
// its objects. offsets are facts collected by FOSE, ButcherPeteFOSE and
// FO3WithMe, see README 'Thanks'.
//
// everything here is checked at runtime before use where possible: vtables,
// form IDs, names. if something looks off that category is skipped + logged.
#pragma once

#include "win.h"

namespace rando {

typedef uint8_t *Ptr; // some game object

template <typename T> inline T &at(void *p, uint32_t off) { return *(T*)((uint8_t*)p + off); }

// not const so tests/ can point them at fake objects
struct {
  uint32_t player     = 0x0107A104, // PlayerCharacter*
           sky        = 0x0107A0E8, // Sky*
           all_forms  = 0x0106DD14, // map of form ID > TESForm*
           settings   = 0x010701A8, // game settings (GMST)
           game_alloc = 0x00401000, // the game's malloc: (size)
           frame_call = 0x006EEC86, // main loop: call frame()
           frame_fn   = 0x006EDBE0,
           stage_call = 0x00524FE3, // the SetStage command: call TESQuest::SetStage(stage)
           stage_fn   = 0x0055C9C0,
           set_pos    = 0x00522910, // SetPos command: (ref, 'X' to 'Z', value)
           open_state = 0x0044DF30, // what GetOpenState calls: (ref)
           quest_run  = 0x0055C690, // TESQuest::SetRunning(bool)
           travel_new = 0x00432E50, // constructor of a trip, 0x34 bytes
           travel     = 0x007882F0, // PlayerCharacter: go on that trip, like fast travel
           actors     = 0x0107C0A0, // ProcessManager, not a pointer to it
           menus      = 0x011797C4, // a bool for each menu
           enable     = 0x00518FF0, // what Enable calls: (ref), it appears a moment later
           set_controls = 0x00784160, // what DisablePlayerControls calls: PlayerCharacter (bool off, uint8_t which)
           kill       = 0x0071AC50, // Actor: (Actor *killer, float damage)
           set_ghost  = 0x006F7BD0, // Actor: (bool)
           box        = 0x00619700, // message box, see menu.h
           box_result = 0x00619750, // which button was clicked
           console    = 0x0062B5D0, // the console: (bool create)
           console_print = 0x0062B190; // its Print(format, va_list)
} addr;

enum FormType {
  T_CLASS = 0x07, T_SCRIPT = 0x11, T_ACTI = 0x15, T_TACT, T_TERM, T_ARMO, T_BOOK, T_CLOT, T_CONT, T_DOOR,
  T_MISC = 0x1F, T_FURN = 0x27, T_WEAP, T_AMMO, T_NPC, T_CREA, T_LVLC, T_LVLN, T_KEYM, T_ALCH,
  T_NOTE = 0x31, T_LVLI = 0x34, T_WTHR, T_CLMT, T_CELL = 0x39, T_REFR = 0x3A, T_ACHR, T_ACRE, T_WRLD = 0x41, T_QUST = 0x47,
  T_PERK = 0x56, T_COUNT = 0x67
};

// vtables of the types we write to
inline uint32_t vtable_of(int type) {
  switch (type) {
  case T_CLASS: return 0xDE345C;
  case T_ACTI: return 0xDC900C;
  case T_TACT: return 0xDC4E3C;
  case T_TERM: return 0xDC517C;
  case T_ARMO: return 0xDC96E4;
  case T_BOOK: return 0xDC9A34;
  case T_CONT: return 0xDC9FB4;
  case T_DOOR: return 0xDCA1FC;
  case T_MISC: return 0xDCA524;
  case T_FURN: return 0xDC5FBC;
  case T_WEAP: return 0xDCB47C;
  case T_AMMO: return 0xDC585C;
  case T_NPC:  return 0xDE4DE4;
  case T_CREA: return 0xDE3CFC;
  case T_LVLC: return 0xDC7AB4;
  case T_LVLN: return 0xDC78BC;
  case T_KEYM: return 0xDC76E4;
  case T_ALCH: return 0xDB32B4;
  case T_NOTE: return 0xDE190C;
  case T_LVLI: return 0xDC7C84;
  case T_WTHR: return 0xDCFB0C;
  case T_CELL: return 0xDCD75C;
  case T_WRLD: return 0xDD021C;
  case T_QUST: return 0xDE5364;
  case T_PERK: return 0xDE1F4C;
  }
  return 0; // not used
}

// TESForm
enum { F_TYPE = 0x04, F_FLAGS = 0x08, F_ID = 0x0C };
enum { FLAG_DELETED = 0x20, FLAG_QUEST_ITEM = 0x400 };

enum { ID_PLAYER_BASE = 0x7, ID_CAPS = 0xF };

// a BSString, the game's text
struct GameStr { char *data; uint16_t len, size; };

// a linked list, the first node sits inside the owner
struct Node { void *data; Node *next; };

struct MapEntry { MapEntry *next; uint32_t key; void *data; };
struct GameMap { void *vtbl; uint32_t nbuckets; MapEntry **buckets; uint32_t count; };

struct ItemCount { int32_t count; Ptr form; }; // in containers and actors

// where a type keeps its name (offset of the GameStr), 0 = none
inline uint32_t name_at(int type) {
  switch (type) {
  case T_NPC: case T_CREA: return 0xD4;
  case T_CELL: case T_WRLD: case T_PERK: return 0x1C;
  case T_CONT: return 0x40;
  case T_NOTE: return 0x4C;
  case T_WEAP: case T_ARMO: case T_AMMO: case T_MISC: case T_KEYM: case T_ALCH: case T_BOOK:
  case T_DOOR: case T_ACTI: case T_TACT: case T_TERM: case T_FURN: case T_QUST: return 0x34;
  }
  return 0;
}

// where an item keeps its script pointer, 0 = none
inline uint32_t script_at(int type) {
  switch (type) {
  case T_WEAP: case T_MISC: case T_BOOK: return 0x6C;
  case T_ARMO: return 0x40;
  case T_ALCH: return 0x8C;
  case T_NPC: case T_CREA: return 0xF8;
  }
  return 0;
}

enum {
  // TESNPC / TESCreature (both start as TESActorBase)
  ACTOR_FLAGS = 0x34, ACTOR_ESSENTIAL = 0x2,
  ACTOR_ITEMS = 0x68, ACTOR_SPECIAL = 0xBC,
  NPC_RACE = 0x110, NPC_SKILLS = 0x114, NPC_HEIGHT = 0x1D4,
  CREA_SCALE = 0x13C,
  RACE_FLAGS = 0x70, RACE_CHILD = 0x4,
  CLASS_SPECIAL = 0x3C,
  CONT_ITEMS = 0x34,
  LIST_ENTRIES = 0x34, // leveled lists
  WEAP_TYPE = 0xF4, WEAP_FLAGS1 = 0x100, WEAP_FLAGS2 = 0x12C,
  WEAP_EMBEDDED = 0x20, WEAP_NONPLAYABLE = 0x80, WEAP_PLAYER_ONLY = 0x1, WEAP_FIRST_THROWN = 10,
  ARMO_SLOTS = 0x74, ARMO_FLAGS = 0x78, ARMO_NONPLAYABLE = 0x40,
  AMMO_FLAGS = 0xA0, AMMO_NONPLAYABLE = 0x2,
  // placed references, actors, cells
  REF_ANGLE = 0x20, REF_BASE = 0x1C, REF_CELL = 0x3C, CELL_WORLD = 0xC0,
  ACTOR_PROCESS = 0x60, PROCESS_LEVEL = 0x28, ACTOR_VALUES = 0x9C,
  // vtable offsets
  VT_SET_ACTOR_VALUE = 0x390, VT_CHAR_CONTROLLER = 0x288, VT_BASE_VALUE = 0x4,
  // character controller > physics world
  CTRL_GRAVITY = 0x3D8, CTRL_PHANTOM = 0x424, HAVOK_OBJECT = 0x8, OBJECT_WORLD = 0x8, WORLD_GRAVITY = 0x10
};

enum { AV_STRENGTH = 5, AV_BARTER = 32, AV_VARIABLE10 = 71, SPECIAL_COUNT = 7, SKILL_COUNT = 14 };

} // namespace rando
