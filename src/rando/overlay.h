// file overlays: what makes text and voice lines random.
//
// the game reads its .esm and .bsa files piece by piece while you play.
// instead of hunting for every function that uses a line of text or a sound,
// we answer those reads with a few bytes changed (see filehook.h).
// the files on disk are never written to.
//
// - .bsa: the archive's index says where each sound sits. swapping two index
//   entries makes the game play the other sound.
// - .esm: text is swapped for other text of the same or a shorter length,
//   padded with spaces, so nothing else in the file moves.
//
// no windows and no game in here either, see tests/
#pragma once

#include <algorithm>
#include <cstdio>
#include <set>
#include "core.h"

namespace rando {

struct Overlay {
  std::map<uint32_t, std::string> sounds; // where a voice line's data is > what plays it
  struct Patch { uint32_t off, len, data; };
  std::vector<Patch> patches; // sorted by off, never overlapping
  std::string data;

  void add(uint32_t off, const char *bytes, uint32_t len) {
    patches.push_back({ off, len, (uint32_t)data.size() });
    data.append(bytes, len);
  }
  void finish() {
    std::sort(patches.begin(), patches.end(),
              [](const Patch &a, const Patch &b) { return a.off < b.off; });
  }
  // buf holds [pos, pos+len) of the file. returns bytes replaced
  uint32_t apply(uint64_t pos, char *buf, uint32_t len) const {
    uint64_t end = pos + len;
    uint32_t done = 0;
    auto it = std::upper_bound(patches.begin(), patches.end(), pos,
                               [](uint64_t p, const Patch &x) { return p < x.off; });
    if (it != patches.begin())
      --it; // the one before may reach into this read
    for ( ; it != patches.end() && it->off < end ; ++it) {
      uint64_t a = std::max<uint64_t>(pos, it->off),
               b = std::min<uint64_t>(end, (uint64_t)it->off + it->len);
      if (a >= b)
        continue;
      memcpy(buf + (a - pos), data.data() + it->data + (a - it->off), (size_t)(b - a));
      done += (uint32_t)(b - a);
    }
    return done;
  }
};

// where the builders read from. a FILE for tests, a HANDLE in game
struct Source {
  virtual ~Source() {}
  virtual uint32_t size() = 0;
  virtual bool read(uint32_t off, void *buf, uint32_t len) = 0;
};

inline uint32_t rd32(const char *p) { uint32_t v; memcpy(&v, p, 4); return v; }
inline uint16_t rd16(const char *p) { uint16_t v; memcpy(&v, p, 2); return v; }

// ---- archives ----

struct BsaFile {
  uint32_t rec; // file offset of this entry's {size, offset} pair
  uint32_t folder;
  std::string name;
};

// reads the index of a v104 (fo3) archive
inline bool read_bsa(Source &src, std::vector<std::string> &folders, std::vector<BsaFile> &files) {
  char h[36];
  if (!src.read(0, h, 36) || memcmp(h, "BSA\0", 4) || rd32(h + 4) != 104)
    return false;
  uint32_t flags = rd32(h + 12), nfolder = rd32(h + 16), nfile = rd32(h + 20),
           folder_names = rd32(h + 24), file_names = rd32(h + 28);
  if ((flags & 3) != 3 || (flags & 0x40) || nfolder > 100000 || nfile > 2000000)
    return false; // needs both name tables, little endian

  // folder records, then per folder: name + file records, then all file names
  uint64_t total = 36ull + nfolder * 16ull + nfolder + folder_names + nfile * 16ull + file_names;
  if (total > src.size())
    return false;
  std::vector<char> b((size_t)total);
  if (!src.read(0, b.data(), (uint32_t)total))
    return false;

  size_t pos = 36 + nfolder * 16, end = (size_t)total - file_names;
  files.reserve(nfile);
  for (uint32_t f = 0 ; f < nfolder ; f++) {
    uint32_t count = rd32(&b[36 + f * 16 + 8]);
    if (pos >= end)
      return false;
    uint32_t len = (uint8_t)b[pos++]; // counts the ending 0
    if (len == 0 || pos + len + count * 16ull > end)
      return false;
    folders.push_back(lower(std::string(&b[pos], len - 1)));
    pos += len;
    for (uint32_t i = 0 ; i < count ; i++, pos += 16)
      files.push_back({ (uint32_t)pos + 8, f, "" });
  }
  if (files.size() != nfile || pos != end)
    return false;
  for (BsaFile &f : files) {
    const char *s = &b[pos], *z = (const char *)memchr(s, 0, (size_t)total - pos);
    if (!z)
      return false;
    f.name = lower(std::string(s, z - s));
    pos += f.name.size() + 1;
  }
  return true;
}

// "sound/voice/fallout3.esm/maleuniquebutchkid" -> "male kid"
inline std::string voice_kind(const std::string &folder) {
  std::string v = folder.substr(folder.rfind('\\') + 1);
  bool kid = v.find("child") != std::string::npos || v.find("kid") != std::string::npos;
  return std::string(v.find("female") != std::string::npos ? "female" : v.find("male") != std::string::npos ? "male" : "other")
         + (kid ? " kid" : "");
}

// shuffles the sounds under 'prefix'. an .ogg takes its .lip (mouth movement)
// along. returns how many sounds got moved.
//
// scripted scenes wait for a line to end before they go on. so voice lines
// ('same_length') only swap with lines of about the same size, and only with
// ones that also do or don't have a .lip. otherwise dad may get a 5 minute
// radio show and the scene looks stuck
inline int shuffle_sounds(Source &src, const std::string &prefix, bool same_folder, bool same_length, Rng rng, Overlay &out) {
  std::vector<std::string> folders;
  std::vector<BsaFile> files;
  if (!read_bsa(src, folders, files))
    return 0;

  std::map<std::pair<uint32_t, std::string>, uint32_t> lips; // folder + name w/o ext
  std::map<std::string, std::vector<uint32_t> > groups; // sounds allowed to swap
  std::vector<std::pair<std::string, uint32_t> > found;
  for (uint32_t i = 0 ; i < files.size() ; i++) {
    const BsaFile &f = files[i];
    size_t dot = f.name.rfind('.');
    if (dot == std::string::npos || folders[f.folder].compare(0, prefix.size(), prefix) != 0)
      continue;
    std::string ext = f.name.substr(dot);
    if (ext == ".lip")
      lips[{ f.folder, f.name.substr(0, dot) }] = i;
    else if (ext == ".ogg" || ext == ".wav" || ext == ".mp3")
      found.push_back({ same_folder ? ext + folders[f.folder] : ext, i });
  }

  auto lip_of = [&](uint32_t i) {
    auto it = lips.find({ files[i].folder, files[i].name.substr(0, files[i].name.rfind('.')) });
    return it == lips.end() ? -1 : (int)it->second;
  };
  int moved = 0;
  char rec[8];
  for (auto &f : found) {
    const BsaFile &file = files[f.second];
    if (same_length && src.read(file.rec, rec, 8)) // for the log, also if it won't move
      out.sounds[rd32(rec + 4)] = folders[file.folder] + "\\" + file.name;
    groups[same_length && lip_of(f.second) >= 0 ? f.first + "+lip" : f.first].push_back(f.second);
  }

  if (same_length) { // cut groups into pieces where the longest is < 1.25x the shortest
    std::map<std::string, std::vector<uint32_t> > pieces;
    for (auto &g : groups) {
      std::vector<std::pair<uint32_t, uint32_t> > by_size;
      for (uint32_t i : g.second)
        if (src.read(files[i].rec, rec, 4))
          by_size.push_back({ rd32(rec) & 0x3FFFFFFF, i });
      std::sort(by_size.begin(), by_size.end());
      uint32_t start = 0, n = 0;
      for (auto &s : by_size) {
        if (n == 0 || s.first > start + start / 4) {
          start = s.first;
          n++;
        }
        pieces[g.first + " " + std::to_string(n)].push_back(s.second);
      }
    }
    groups.swap(pieces);
  }
  auto put = [&](uint32_t at, uint32_t from) {
    if (!src.read(files[from].rec, rec, 8))
      return;
    out.add(files[at].rec, rec, 8);
    moved++;
    if (same_length) { // the log can't tell which one it was if a line is used twice
      std::string &s = out.sounds[rd32(rec + 4)], other = s.find(" <- ") == std::string::npos ? "" : s.substr(0, s.find(" <- ")) + " or ";
      s = other + folders[files[at].folder] + "\\" + files[at].name + " <- "
          + folders[files[from].folder] + "\\" + files[from].name + " (" + std::to_string(rd32(rec) & 0x3FFFFFFF) + " bytes)";
    }
    int from_lip = lip_of(from), at_lip = lip_of(at);
    if (from_lip >= 0 && at_lip >= 0 && src.read(files[from_lip].rec, rec, 8))
      out.add(files[at_lip].rec, rec, 8);
  };
  std::vector<uint32_t> stuck; // got themselves
  for (auto &g : groups) {
    std::vector<uint32_t> to = g.second;
    rng.shuffle(to);
    for (size_t i = 0 ; i < to.size() ; i++)
      if (g.second[i] != to[i])
        put(g.second[i], to[i]);
      else
        stuck.push_back(to[i]);
  }
  if (!same_length)
    return moved;

  // people with few lines often have none that's as long as another. these play
  // a line that's also used elsewhere: their own, else one of a similar voice,
  // else anyone's
  std::map<std::string, std::vector<std::pair<uint32_t, uint32_t> > > choice; // sorted {size, file}
  auto pools = [&](uint32_t i) {
    const std::string &dir = folders[files[i].folder];
    std::string type = files[i].name.substr(files[i].name.rfind('.')) + (lip_of(i) >= 0 ? "+lip " : " ");
    std::vector<std::string> v;
    if (same_folder)
      v = { type + dir, type + voice_kind(dir) };
    v.push_back(type);
    return v;
  };
  for (auto &f : found)
    if (src.read(files[f.second].rec, rec, 4))
      for (const std::string &p : pools(f.second))
        choice[p].push_back({ rd32(rec) & 0x3FFFFFFF, f.second });
  for (auto &p : choice)
    std::sort(p.second.begin(), p.second.end());
  for (uint32_t i : stuck) {
    if (!src.read(files[i].rec, rec, 4))
      continue;
    uint32_t size = rd32(rec) & 0x3FFFFFFF;
    std::pair<uint32_t, uint32_t> me(size, i);
    bool done = false;
    std::vector<std::string> names = pools(i);
    for (const std::string &p : names) {
      auto &v = choice[p];
      size_t self = std::lower_bound(v.begin(), v.end(), me) - v.begin(),
             lo = std::lower_bound(v.begin(), v.end(), std::make_pair(size - size / 5, 0u)) - v.begin(),
             hi = std::upper_bound(v.begin(), v.end(), std::make_pair(size + size / 4, 0xFFFFFFFFu)) - v.begin();
      if (hi - lo < 2)
        continue;
      size_t n = lo + rng.below((uint32_t)(hi - lo - 1)); // all but itself
      put(i, v[n >= self ? n + 1 : n].second);
      done = true;
      break;
    }
    if (!done) { // the longest ones: take the next shorter
      auto &v = choice[names.back()];
      size_t self = std::lower_bound(v.begin(), v.end(), me) - v.begin();
      if (self > 0)
        put(i, v[self - 1].second);
      else if (v.size() > 1 && v[1].first / 2 <= size)
        put(i, v[1].second);
    }
  }
  return moved;
}

// ---- game data (.esm/.esp) ----

enum TextKind { TEXT_LINE, TEXT_PROMPT, TEXT_DOCUMENT, TEXT_QUEST, TEXT_DESC, TEXT_CHOICE, TEXT_TERMINAL, TEXT_KINDS };

struct TextSpot {
  uint32_t off;
  std::string text; // without the ending 0
  // tags like <Lie.> stay where they are, only the words move. 'len' is the room
  // for all three
  std::string head, tail;
  uint32_t len;
  uint32_t box = 0; // choices you see together have the same one
  TextSpot(uint32_t o, const std::string &t) : off(o), text(t), len((uint32_t)t.size()) {}
};
typedef std::vector<TextSpot> TextSpots[TEXT_KINDS];

// some text has codes in it that the game fills in. leave those alone
inline bool is_plain_text(const char *s, uint32_t len, bool tags) {
  if (len < 3 || s[len - 1] != 0) // empty, 1 letter or not a string
    return false;
  for (uint32_t i = 0 ; i + 1 < len ; i++)
    if (s[i] == 0 || s[i] == '&' || (s[i] == '%' && (i == 0 || s[i - 1] < '0' || s[i - 1] > '9')) // 100% is ok
        || (s[i] == '<' && (!tags || !memchr(s + i, '>', len - i))))
      return false;
  return !is_internal(std::string(s, len - 1));
}

// buttons that you need to get around: ok, [Exit], Go back., Return to main menu
inline bool is_control(const std::string &text) {
  std::string s;
  for (char c : lower(text))
    if ((c >= 'a' && c <= 'z') || (c == ' ' && !s.empty() && s.back() != ' ') || (uint8_t)c >= 0x80)
      s += c;
  s = trim(s);
  static const char *const exact[] = { "yes", "no", "ok", "okay", "done", "finished", "finish", "continue", "accept", "decline",
                                       "next", "previous", "more", "nevermind", "never mind", "do nothing" };
  static const char *const first[] = { "exit", "back", "go back", "return", "cancel", "quit", "close", "leave", "log out",
                                       "log off", "logout", "logoff" };
  for (const char *c : exact)
    if (s == c)
      return true;
  for (const char *c : first)
    if (s.size() <= 24 && s.compare(0, strlen(c), c) == 0 && (s.size() == strlen(c) || s[strlen(c)] == ' '))
      return true;
  return false;
}

// "I'm sick. <Lie.>" -> words and tag. text that's nothing but a tag stays whole
inline void split_tags(TextSpot &t) {
  const std::string s = t.text;
  std::string words, head, tail;
  for (size_t i = 0 ; i < s.size() ; ) {
    size_t end = s[i] == '<' ? s.find('>', i) : s[i] == '[' ? s.find(']', i) : std::string::npos;
    if (end == std::string::npos || end - i > 40) {
      words += s[i++];
      continue;
    }
    std::string tag = s.substr(i, end + 1 - i);
    i = end + 1;
    if (trim(words).empty())
      head += tag + (i < s.size() && s[i] == ' ' ? " " : "");
    else {
      tail += (tail.empty() && words.back() != ' ' ? "" : " ") + tag;
      while (i < s.size() && s[i] == ' ' && words.back() == ' ')
        i++; // it had a space on both sides
    }
  }
  words = trim(words);
  if (words.size() < 2 || (head.empty() && tail.empty()))
    return;
  t.text = words;
  t.head = head;
  t.tail = tail;
}

inline void read_record(const char *type, const char *b, uint32_t len, uint32_t base, TextSpots &spots) {
  bool is_text_note = false, is_topic = !memcmp(type, "DIAL", 4);
  std::vector<TextSpot> topic;
  std::string id;
  int topic_type = 0;
  uint32_t pos = 0, big = 0;
  while (pos + 6 <= len) {
    const char *sub = b + pos;
    uint32_t size = rd16(sub + 4);
    pos += 6;
    if (!memcmp(sub, "XXXX", 4) && size == 4 && pos + 4 <= len) { // next one is > 64k
      big = rd32(b + pos);
      pos += 4;
      continue;
    }
    if (big) {
      size = big;
      big = 0;
    }
    if (size > len - pos)
      return;
    auto is = [&](const char *t, const char *s) { return !memcmp(type, t, 4) && !memcmp(sub, s, 4); };
    int kind = -1;
    if (is("NOTE", "DATA"))
      is_text_note = size == 1 && b[pos] == 1; // 0 sound, 1 text, 2 image, 3 voice
    else if (is("INFO", "NAM1"))
      kind = TEXT_LINE;
    else if (is("INFO", "RNAM") || is("DIAL", "FULL"))
      kind = TEXT_PROMPT;
    else if (is("DIAL", "EDID") && size)
      id.assign(b + pos, size - 1);
    else if (is("DIAL", "DATA") && size)
      topic_type = (uint8_t)b[pos];
    else if (is("BOOK", "DESC") || is("TERM", "DESC") || is("TERM", "RNAM")
             || (is("NOTE", "TNAM") && is_text_note))
      kind = TEXT_DOCUMENT;
    else if (is("QUST", "CNAM") || is("QUST", "NNAM"))
      kind = TEXT_QUEST;
    else if (is("PERK", "DESC") || is("LSCR", "DESC") || is("MESG", "DESC") || is("AVIF", "DESC"))
      kind = TEXT_DESC;
    else if (is("MESG", "ITXT")) // the buttons of a message box, like the G.O.A.T. answers
      kind = TEXT_CHOICE;
    else if (is("TERM", "ITXT"))
      kind = TEXT_TERMINAL;
    bool choice = kind == TEXT_CHOICE || kind == TEXT_TERMINAL,
         speech = kind == TEXT_LINE || kind == TEXT_PROMPT || choice;
    if (kind >= 0 && is_plain_text(b + pos, size, speech)) {
      TextSpot t(base + pos, std::string(b + pos, size - 1));
      t.box = choice ? base : 0;
      if (!choice || !is_control(t.text))
        (is_topic ? topic : spots[kind]).push_back(t);
    }
    pos += size;
  }
  // topics that you can't pick have a name for the makers: conversations between
  // others (1), combat (2), detection (4), misc (6), radio (7)
  if (topic_type != 1 && topic_type != 2 && topic_type != 4 && topic_type != 6 && topic_type != 7)
    for (TextSpot &t : topic)
      if (lower(t.text) != lower(id))
        spots[TEXT_PROMPT].push_back(t);
}

inline void read_group(const char *b, uint32_t pos, uint32_t end, uint32_t base, TextSpots &spots) {
  while (pos + 24 <= end) {
    uint32_t size = rd32(b + pos + 4);
    if (!memcmp(b + pos, "GRUP", 4)) { // size includes this header
      if (size < 24 || size > end - pos)
        return;
      read_group(b, pos + 24, pos + size, base, spots);
      pos += size;
    } else {
      if (size > end - pos - 24)
        return;
      if (!(rd32(b + pos + 8) & 0x00040000)) // compressed
        read_record(b + pos, b + pos + 24, size, base + pos + 24, spots);
      pos += 24 + size;
    }
  }
}

// 'move_tags': tags go along with their words
inline bool read_esm(Source &src, TextSpots &spots, bool move_tags = false) {
  static const char *const wanted[] = { "DIAL", "NOTE", "TERM", "BOOK", "QUST", "PERK", "LSCR", "MESG", "AVIF" };
  char h[24];
  if (!src.read(0, h, 24) || memcmp(h, "TES4", 4))
    return false;
  uint64_t pos = 24ull + rd32(h + 4), end = src.size();
  while (pos + 24 <= end) {
    if (!src.read((uint32_t)pos, h, 24) || memcmp(h, "GRUP", 4))
      return false;
    uint32_t size = rd32(h + 4);
    if (size < 24 || size > end - pos)
      return false;
    for (const char *w : wanted)
      if (!memcmp(h + 8, w, 4)) {
        std::vector<char> b(size);
        if (!src.read((uint32_t)pos, b.data(), size))
          return false;
        read_group(b.data(), 24, size, (uint32_t)pos, spots);
      }
    pos += size;
  }
  if (!move_tags)
    for (int k : { TEXT_LINE, TEXT_PROMPT, TEXT_CHOICE, TEXT_TERMINAL })
      for (TextSpot &t : spots[k])
        split_tags(t);
  return true;
}

// give every spot some other text that fits. returns how many changed
inline int shuffle_text(std::vector<TextSpot> &spots, Rng rng, Overlay &out) {
  std::stable_sort(spots.begin(), spots.end(),
                   [](const TextSpot &a, const TextSpot &b) { return a.text.size() < b.text.size(); });
  int changed = 0;
  std::set<std::pair<uint32_t, std::string> > used; // no box with the same choice twice
  size_t lo = 0, hi = 0;
  for (size_t i = 0 ; i < spots.size() ; i++) {
    size_t len = spots[i].text.size();
    while (hi < spots.size() && spots[hi].text.size() <= len)
      hi++; // everything before hi fits
    while (spots[lo].text.size() * 10 < len * 7)
      lo++; // but not much shorter
    // long ones may have nothing near their length
    size_t from = hi - lo >= 20 ? lo : hi > 20 ? hi - 20 : 0;
    std::string text;
    for (int tries = 0 ; tries < (spots[i].box ? 20 : 5)
                         && (tries == 0 || text == spots[i].text || used.count({ spots[i].box, text })) ; tries++)
      text = spots[from + rng.below((uint32_t)(hi - from))].text;
    if (spots[i].box)
      used.insert({ spots[i].box, text });
    if (text == spots[i].text)
      continue;
    text = spots[i].head + text + spots[i].tail;
    text.resize(spots[i].len, ' ');
    out.add(spots[i].off, text.data(), spots[i].len);
    changed++;
  }
  return changed;
}

} // namespace rando
