# frando3, a Fallout 3 randomizer

A FOSE plugin that randomizes Fallout 3. It started as
[zlice's door randomizer, arbidoor](https://github.com/zlice/fo3_arbidoor), and now
does the rest of the game too. All credit for the doors goes to zlice.

Coming from arbidoor: delete `arbidoor.dll`. Your `arbidoor.ini` and
`arbidoor.seed` are copied to the new names the first time, and `.arb` files are
still used.

Each part has its own toggle in
[frando3.ini](./frando3.ini):

| Toggle | What it does |
|---|---|
| `safe_story` | for when a scripted scene gets stuck (off by default): dad and other people the story needs keep their size, stats and gear, and gravity is normal until you leave Vault 101 |
| `new_game_menu` | a menu at the start of a new game to switch everything that doesn't need a restart. Your choices are stored in `frando3.ini` (on by default) |
| `help_stuck` | if someone gets stuck on a walk that the story waits for, moves them to where they want to go after 20 seconds (on by default) |
| `play_scene` | for testing: jumps to a scene each time a save is loaded. The console command `PlayScene goat` does it once, `PlayScene` lists them. Use a save you don't need |
| `skip_intro` | for testing: 1 skips your birth, 2 skips the whole childhood up to `Escape!`, 3 goes to the birthday party (off by default) |
| `dump_scenes` | writes the scripts of the childhood scenes to `frando3_scenes.txt`, for hunting bugs. 2 does all quests (off by default) |
| `doors` | where doors lead, see [Doors](#doors) |
| `text_names` | names of people, items, places and quests. Things that had the same name still do, so every radroach gets the same new one |
| `text_dialogue` | subtitles and your answers. Tags like `<Lie.>` stay on their option, `text_tags=1` moves them too |
| `text_documents`, `text_quests`, `text_descriptions` | notes, books, terminals; objectives; perks, messages, loading screens |
| `text_choices` | choices in message boxes, like the G.O.A.T. answers. What they do stays the same, and buttons like yes, no and cancel are left alone |
| `text_terminals` | what you can pick in terminals |
| `text_menus` | buttons and menus (off by default) |
| `voice_lines` | which recording plays, mouths move along. Lines of the game and all DLCs are mixed, but only with ones of about the same length, because scripted scenes wait for them. `voice_keep_speaker=1` keeps everyone's voice, unless they have no other line of that length |
| `sound_effects` | all other sounds (off by default) |
| `gravity` | different in every interior and world map |
| `weather` | sky, light, fog and rain of all weathers. ones that are too dark, like space, stay where they are |
| `jump_height` | one roll per seed |
| `player_special`, `player_skills` | your points, moved around once when you first go outside. With `player_special_min`, `_max`, `player_skills_min` or `_max` filled in, new numbers in that range instead |
| `npc_special`, `npc_skills` | everybody else's, from `_min` to `_max` |
| `npc_size`, `creature_size` | people the story needs only change a little, or they get stuck in doors |
| `enemy_types` | who is in the game's spawn lists |
| `npc_weapons`, `npc_armor` | what people carry and wear. Children only get other children's clothes |
| `loot` | containers, shops, drops. Quest items stay put |

Sizes, gravity and jump height have `_min` and `_max` multipliers.

Most settings are read again when you load a save. Dialogue and other text from
the game's files (all `text_` ones but `text_names` and `text_menus`), voice
lines, sound effects, `seed` and the door areas need a restart of the game.
What you turn off is put back like it was. Your own SPECIAL and skills are
changed only once and are part of your save.

Everything but doors is decided by `seed`. Same seed, settings and DLCs give the same
game. The seed in use is in `frando3.seed` if you didn't set one.

The game's files are never changed. **Make a backup of your saves anyway**, and
don't load them without the mod afterwards: what is in a container or
who spawned somewhere is stored in the save once you've been there.

### If something doesn't work

`frando3.log` (next to the Fallout 3 exe) lists what was randomized. If the
mod finds something in the game that it doesn't expect, it leaves that part
alone and writes a line with `SKIPPED`. Please add the log to bug reports.

### Known limits

- People and creatures that are placed by hand keep their type, only spawn
  lists are shuffled.
- Items lying around in the world are not randomized, only containers,
  shops and inventories.
- Changes to people (size, gear, enemy types) don't affect ones a save already
  met, until their area resets.
- Names of map markers don't change.

# Doors

It aims for
all doors to be reachable without the use of console, glitches or speedrun
tricks, although some are tricky and require unintended clever climbing.

It creates a '.arb' 'seed file' from your configuration tied to the
player-character-name (e.g. todd.arb). If the active DLCs change and
the total number of doors mismatches the '.arb' seed file, then the
randomizer may silently quit, and doors will not be random.

To generate a new seed, you can move, rename, or delete the '.arb' file for your
character. You can make backups or share seed files as long as the plugin
versions and config options match.

Quest locked doors and any that change due to scripts are not included.

# Installation

(same for the whole mod)

Make sure you have Fallout 3 version 1.7.0.3.

GOG is at this version, Steam requires a downpatch
[Fallout Anniversary Patcher](https://www.nexusmods.com/fallout3/mods/24913).

Assuming you have [FOSE](https://www.nexusmods.com/fallout3/mods/8606) installed.

- Put `frando3.dll` in `Fallout 3\Data\fose\plugins`

- Put `frando3.ini` in `Fallout 3\` (alongside fose_loader and Fallout3 exe files)

Seed '.arb' files will be in `Fallout 3\` (alongside fose_loader and Fallout 3 exe files)

If this does not seem to work, make sure:

- DLCs you have configured are enabled and active

- fose.log says `FO3frando3` was loaded correctly

- try to rename `.arb` file and see if a new one works

# Config frando3.ini

Pretty self explanatory, but some lengthier explanations of
[frando3.ini](./frando3.ini)

### General options

#### - enabled

The whole mod.

#### - doors

Can be toggled during gameplay. A save-load will un/randomize doors with
the player's seed file.

New seed files are random unless `seed` is set.

#### - sane_doors

Pairs doors 1<>1, so you can go back the way you came. This also tries
to make sure all doors are reachable.

### Optional areas

#### - fo3base

The main world map and vanilla game. (excluding...)

#### - vault101child

You're not supposed to come back here, there's only a few doors, and
you'd probably miss out on leaving the vault proper during 'ESCAPE!'

The vault also gets switched out for the Homefront quest later in the game.
This is done by changing the cave<>outside door, effectively making this
a 1-way.

#### - tranquility

Having tranquility enabled allows for a nice hub of doors. But whatever
you do, **DO NOT USE THE EXIT DOOR**. Using the 'failsafe exit' before
sitting in the chair **WILL SOFTLOCK** you as a child. The box with all your
stuff in it (and the door that goes to the sim) are OOB in the 112 cell. Not
only that, but going into 112 after having been in Tranquility will take all
of your stuff, and it will not be in the box. So plan ahead!

If you want to route getting to 112, sit in the chair, then make your way
as a kid to wherever the quest objectives are, which may be anywhere or dead
if you're doing the whole quest line, WITHOUT PIPBOY, and THEN take the exit
door, you should be fine.

The easiest way to do this is to just avoid the chair and exit door altogether.
Again, make sure you drop your gear if you went into Tranquility first and THEN
go into 112 to talk to dad once you're done.

#### - vault87

Not all vault87 cells have quest markers by default.
You can use [arb-elper](https://www.nexusmods.com/fallout3/mods/26961)
to make vault87 and clearing out Jefferson less of a guessing game.

Since Joseph's door is not random and quest locked, markers may seem
confusing and you could come in from 'wrong' doors which only show up
on the map while in certain cells after some chasing.

Or you can not use it if you want a challenge :)

#### - ravenrock

Going through the front door works 100% fine in vanilla...however...
There are invisible walls and doors are locked due to not being in
the right quest stages. Not sure how going back here works when the
quest is complete.

#### - anchorage

The whole sim is full of softlocks and 1-way doors. You would probably
never know it because why would you go back? But multiple areas will
go through a door, only to have a holo-door behind you and the real
door behind the wall. In some areas, like when Montgomery comes out of
the pipes, a holo-door closes behind you and if he's not at the expected
quest stage, you're softlocked. The commander's tent after the artillery
guns will softlock if you didn't do everything before that. The end door
before the fight isn't supposed to be gone through the opposite way,
and either way it will disable player controls.

So the only doors included here are the few that touch the main map and
'real' world.

#### - pitt

Some doors are quest locked, mainly everything from the handcart to the
front gate, and a door in the Mill.

The handcart is a 1-way and teleports you to the start of the DLC.

The gate changes out when you complete the DLC so you can use it.

Midea can get stuck if the path to her hut is blocked.

Some of the doors for 1 of the ending's of Pitt are also quest locked.


#### - pointlookout

Some of the main quests have locked doors
(bog, seatub, under lighthouse, chinese spy hatch)

Since this has a decent sized map and plenty of doors, it is the
best for a randomizer.

#### - zeta :(

Nothing here is usable. Teleporters are turned off willy-nilly.
Entering the DLC only has 1 door and you have to hope it's a good one.
Half way through normal gameplay you are locked out of half the DLC,
which is a poor design choice on top of being bad for a randomizer.
Then the second half gets cut off when you beat the DLC. So if any
crucial or useful doors were linked here, you will lose them because
you have to beat the DLC to leave.

There were a few dev rooms that are really interesting too. They're in
doors.h, check them out with `player.moveto <doorid>` if you get a chance.
Sadly, none of it can be used because the whole thing becomes inaccesible
for no good reason :(

#### - brokensteel

The airforce base is the main area used here. A lot of the post-game
quests are locked until you beat the game because they touch the world
map. And then a lot of the end stuff like presidential metro is locked
or has 1-ways like the train. The doors are right under it, but when
they randomize the train ignores them.

# Misc notes, areas and quest issues

You can check doors.h and cell*.h files for more doors and notes.

Some more important items:

#### Quest/map marker

This works surprisingly well. It may not take you the best way, but it should
take you the right way. Routes change depending on where you are, either on the
map or per-cell. If you fast travel or go inside a door, you may be able to find
a better path to where you're going.

Since the doors are replaced on save-loads, if you are focused on a door when
loading, the text will be briefly incorrect. Similarly for the map marker, you
will have to go into another door or toggle active quest for it to update after
loading.

See vault87 section about adding quest markers for some of the main quests.

#### Pits / Ledges / bridges

There are some shared cells and outside locations that have unreachable,
clearly world-building intended uses. Constantine and some other areas
have bridges between buildings. There are satellites and roofs on the map
where you would never be able to get to the top of and a door up there
would require the ~ console to get to.

These should be covered in sane-door logic, and there are a few special
locations where you can climb even though it's not intended :) but if
you find any unreachables that could make a door inaccessible, please
open a issue or pull request. (Clicking on the door in ~ console to get the
ID for the problem door. The text "door" should show up. A map pic, screenshot,
or save file will help too.)

#### Dev areas

There's a few secrets. Sadly not all of them are included as some drop
you in the middle of a random spot that doesn't make sense, with no door
to go back through.

#### Washington monument

The elevator doors are OOB but do not get used by the elevator itself.
No matter what you will be teleported to the same areas.

The front is behind a quest locked terminal, so there's no point in
trying to make it behave like a 1-way just for a potential shortcut
to the mall where you will be able to fast travel anyway.

#### Tenpenny

If you have ever done Roy's quest, you may have seen the alternate
version of Tenpenny. This has some 'shared cells' and doors, so some
doors like the front door and the generator room (waringtonstation03)
become 1-ways if randomized, as the game changes them out similar to 101.

The front and generator doors will always take you to the active Tenpenny doors,
which means you'd have to circle around to however you got to alternate Tenpenny.
But that's a small price for the other doors you usually can only see for
3 in-game days.

#### Citadel

The front gate only opens on quest completion. It is also a spot where
dad and the scientist can get confused on finding their way to Jefferson.

>Note: you CAN access Citadel gate by going around back. This can be
done with a very specific OOB route, or by clipping.

#### Jefferson / Taft

The front is swapped with the Broken Steel variant after completing the
main quest. So both are left out of randomizing. However this means the
inside of vanilla Jefferson may become inaccesible. As long as a primary
Broken Steel quest isn't on both of the inside doors, this should be fine.

The valve inside of pipes, and the quest marker,
is actually outside in the main world.
The pipes are locked off before and after the main quest section
of the game, on top of being a 1-way. Taft is also cut off before and after
the main quests, and during the middle of traversing Taft itself.

#### Randomizer saves are their own

Trying to load a save you had a randomizer enabled on can cause major issues
when playing non-randomized or with a new seed. NPCs being in unexpected
locations can lead to crashes. In some cases, this can be a hard timer from when
the save is loaded without the original randomizer or seed.

#### Controls disabled

Some areas, scripts, quests, NPCs seem to disable player controls and require
the console command `enableplayercontrols`. I think this may be related to
dialog like interacting with a Dave Escort outside of Republic of Dave, or
after you have already made them hostile.

#### NPCs and quests

As mentioned above, this messes with AI pathing. Some NPCs will be in the middle
of nowhere. I've seen Evan King walk over a mine, and multiple NPCS in the
middle of the wasteland.

Some NPCs need a little nudge by going to the correct activators or spots to
progress the quest. In some cells, like the scientist making their way to
Jefferson, certain layouts or pathing may stall them in place.

Some quests may require game and/or quests/stage knowledge, best to make safety
saves if you're unsure.
It can also outright end some quest
(e.g. Evan King is the only way to start the Family quest).

The worst has been...

#### Vanilla end game (Take it back!)

This quest is buggy on its own. Speedruns have issues with it too.
If you do not have Sarah with you to finish the quest, then Broken
Steel will not start.

Sarah does not always come into the rotunda. You have to go to Jefferson,
and then exit and talk to her, or maybe even go to where she is marked on
the map and get her to follow you. Then most likely have to go into the
randomized door in Jefferson gift-shop to the rotunda (that goes somewhere
else). Then find the rotunda and hope she spawns after talking to Autumn.
If Autumn doesn't talk to you on his own, she will probably not say her
lines about the purifier. This can take a few tries to get right. Me and
others have had this issue.

Or, maybe that's just luck :) The quest is buggy, the game is buggy, and
moving doors around isn't doing it any favors.

# Thanks

Thanks to everyone who helped test and ChaseDel for the thumbnail!

Addresses and layouts of the game's data come from the work of
[FOSE](https://www.nexusmods.com/fallout3/mods/8606),
[ButcherPeteFOSE](https://github.com/c6-dev/ButcherPeteFOSE) and
[FO3WithMe](https://github.com/Marcm2003/FO3WithMe).

# Building

On Linux with `g++-mingw-w64-i686-win32`, from `src/`: the command at the top of
[frando3.cpp](./src/frando3.cpp). Tests that don't need the game are in
[tests/](./tests/test_rando.cpp), they run in wine.
