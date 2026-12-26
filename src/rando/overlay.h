// file overlays: what makes text and voice lines random.
//
// the game reads its .esm and .bsa files piece by piece while you play.
// instead of hunting for every function that uses a line of text or a sound,
// we answer those reads with a few bytes changed (see filehook.h).
// the files on disk are never written to.
//
// - .bsa: the archive's index says where each sound sits. swapping two index
//   entries makes the game play the other sound. voice lines come from all
//   archives, so there the sound itself is replaced while the game reads it.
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
  struct Loan { uint32_t off, len, archive, from; }; // these bytes come from another file
  std::vector<Loan> loans; // same

  void add(uint32_t off, const char *bytes, uint32_t len) {
    patches.push_back({ off, len, (uint32_t)data.size() });
    data.append(bytes, len);
  }
  void finish() {
    std::sort(patches.begin(), patches.end(), [](const Patch &a, const Patch &b) { return a.off < b.off; });
    std::sort(loans.begin(), loans.end(), [](const Loan &a, const Loan &b) { return a.off < b.off; });
  }
  // calls f(part, a, b) for all parts that reach into [pos, end), which is where they do
  template <typename T, typename F> static void each_in(const std::vector<T> &v, uint64_t pos, uint64_t end, F f) {
    auto it = std::upper_bound(v.begin(), v.end(), pos, [](uint64_t p, const T &x) { return p < x.off; });
    if (it != v.begin())
      --it; // the one before may reach into this read
    for ( ; it != v.end() && it->off < end ; ++it) {
      uint64_t a = std::max<uint64_t>(pos, it->off),
               b = std::min<uint64_t>(end, (uint64_t)it->off + it->len);
      if (a < b)
        f(*it, a, b);
    }
  }
  // buf holds [pos, pos+len) of the file. returns bytes replaced.
  // read(archive, offset, buf, len) gets what's in another file
  template <typename R> uint32_t apply(uint64_t pos, char *buf, uint32_t len, R read) const {
    uint32_t done = 0;
    each_in(patches, pos, pos + len, [&](const Patch &p, uint64_t a, uint64_t b) {
      memcpy(buf + (a - pos), data.data() + p.data + (a - p.off), (size_t)(b - a));
      done += (uint32_t)(b - a);
    });
    each_in(loans, pos, pos + len, [&](const Loan &l, uint64_t a, uint64_t b) {
      if (read(l.archive, (uint32_t)(l.from + (a - l.off)), buf + (a - pos), (uint32_t)(b - a)))
        done += (uint32_t)(b - a);
    });
    return done;
  }
  uint32_t apply(uint64_t pos, char *buf, uint32_t len) const {
    return apply(pos, buf, len, [](uint32_t, uint32_t, char*, uint32_t) { return false; });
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
  uint32_t size, data; // the pair as it is. size has a flag in it, see BSA_FLIP
};
enum { BSA_COMPRESSED = 4, BSA_NAMES = 0x100, // flags of an archive: files are compressed, files start with their name
       BSA_FLIP = 0x40000000, BSA_SIZE = 0x3FFFFFFF }; // this file is compressed if the others aren't

// reads the index of a v104 (fo3) archive
inline bool read_bsa(Source &src, std::vector<std::string> &folders, std::vector<BsaFile> &files, uint32_t *flags_out = 0) {
  char h[36];
  if (!src.read(0, h, 36) || memcmp(h, "BSA\0", 4) || rd32(h + 4) != 104)
    return false;
  uint32_t flags = rd32(h + 12), nfolder = rd32(h + 16), nfile = rd32(h + 20),
           folder_names = rd32(h + 24), file_names = rd32(h + 28);
  if ((flags & 3) != 3 || (flags & 0x40) || nfolder > 100000 || nfile > 2000000)
    return false; // needs both name tables, little endian
  if (flags_out)
    *flags_out = flags;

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
      files.push_back({ (uint32_t)pos + 8, f, "", rd32(&b[pos + 8]), rd32(&b[pos + 12]) });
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

// shuffles the sounds under 'prefix'. returns how many got moved
inline int shuffle_sounds(Source &src, const std::string &prefix, Rng rng, Overlay &out) {
  std::vector<std::string> folders;
  std::vector<BsaFile> files;
  if (!read_bsa(src, folders, files))
    return 0;
  std::map<std::string, std::vector<uint32_t> > groups; // by type
  for (uint32_t i = 0 ; i < files.size() ; i++) {
    size_t dot = files[i].name.rfind('.');
    if (dot == std::string::npos || folders[files[i].folder].compare(0, prefix.size(), prefix) != 0)
      continue;
    std::string ext = files[i].name.substr(dot);
    if (ext == ".ogg" || ext == ".wav" || ext == ".mp3")
      groups[ext].push_back(i);
  }
  int moved = 0;
  for (auto &g : groups) {
    std::vector<uint32_t> to = g.second;
    rng.shuffle(to);
    for (size_t i = 0 ; i < to.size() ; i++)
      if (g.second[i] != to[i]) {
        uint32_t rec[2] = { files[to[i]].size, files[to[i]].data };
        out.add(files[g.second[i]].rec, (char*)rec, 8);
        moved++;
      }
  }
  return moved;
}

// ---- voice lines ----

struct VoiceArchive {
  std::string name;
  uint32_t flags = 0;
  std::vector<std::string> folders;
  std::vector<BsaFile> files;
  // results
  Overlay out;
  int moved = 0, borrowed = 0; // borrowed: from other archives
};

// "sound/voice/fallout3.esm/maleuniquebutchkid" -> "male kid"
inline std::string voice_kind(const std::string &folder) {
  std::string v = folder.substr(folder.rfind('\\') + 1);
  bool kid = v.find("child") != std::string::npos || v.find("kid") != std::string::npos;
  return std::string(v.find("female") != std::string::npos ? "female" : v.find("male") != std::string::npos ? "male" : "other")
         + (kid ? " kid" : "");
}

// gives every voice line another one, from any of the archives. it takes its
// .lip (mouth movement) along.
//
// where a line sits in its archive stays the same, but the game gets the bytes
// of another one when it reads there. so the new one must fit: it's as long or
// a bit shorter. that's also good for scripted scenes, which wait for a line to
// end before they go on. otherwise dad may get a 5 minute radio show and the
// scene looks stuck.
struct VoiceMixer {
  struct Line {
    uint32_t archive, file;
    int lip;        // -1 is none
    uint32_t size, lip_size;
    bool alone;     // nothing else uses its place in the archive
    std::vector<int> pools; // who may take its sound: the same voice, a similar one, anyone
    int gets = -1;  // whose sound it plays
  };
  typedef std::vector<std::pair<uint32_t, uint32_t> > Pool; // sorted {size, line}

  std::vector<VoiceArchive> &archives;
  std::vector<Line> lines;
  std::vector<Pool> pools;
  std::map<std::string, int> pool_ids;

  VoiceMixer(std::vector<VoiceArchive> &a) : archives(a) {}

  const BsaFile &file(const Line &l) const { return archives[l.archive].files[l.file]; }
  const std::string &folder(const Line &l) const { return archives[l.archive].folders[file(l).folder]; }
  std::string path(const Line &l) const { return folder(l) + "\\" + file(l).name; }

  std::vector<int> pools_of(const Line &l, bool keep_speaker) {
    std::string type = file(l).name.substr(file(l).name.rfind('.')) + (l.lip >= 0 ? "+lip " : " ")
                       + (archives[l.archive].flags & BSA_NAMES ? "+name " : "");
    std::vector<std::string> v;
    if (keep_speaker)
      v = { type + "\\" + folder(l).substr(folder(l).rfind('\\') + 1), type + voice_kind(folder(l)) };
    v.push_back(type);
    std::vector<int> ids;
    for (const std::string &p : v) {
      auto it = pool_ids.insert({ p, (int)pools.size() });
      if (it.second)
        pools.push_back(Pool());
      ids.push_back(it.first->second);
    }
    return ids;
  }

  void collect(uint32_t archive, bool keep_speaker) {
    VoiceArchive &a = archives[archive];
    std::vector<std::pair<uint32_t, uint32_t> > places; // {where, file}
    std::map<std::pair<uint32_t, std::string>, uint32_t> lips; // folder + name w/o ext
    std::vector<uint32_t> found;
    for (uint32_t i = 0 ; i < a.files.size() ; i++) {
      const BsaFile &f = a.files[i];
      places.push_back({ f.data, i });
      size_t dot = f.name.rfind('.');
      if (dot == std::string::npos || a.folders[f.folder].compare(0, 12, "sound\\voice\\") != 0)
        continue;
      std::string ext = f.name.substr(dot);
      if (ext == ".lip")
        lips[{ f.folder, f.name.substr(0, dot) }] = i;
      else if (ext == ".ogg" || ext == ".wav" || ext == ".mp3")
        found.push_back(i);
    }
    // the same recording may be in the index twice
    std::sort(places.begin(), places.end());
    std::vector<bool> shared(a.files.size());
    uint64_t end = 0;
    uint32_t last = 0;
    for (auto &p : places) {
      if (p.first < end)
        shared[p.second] = shared[last] = true;
      uint64_t e = (uint64_t)p.first + (a.files[p.second].size & BSA_SIZE);
      if (e > end) {
        end = e;
        last = p.second;
      }
    }
    for (uint32_t i : found) {
      const BsaFile &f = a.files[i];
      auto it = lips.find({ f.folder, f.name.substr(0, f.name.rfind('.')) });
      Line l = { archive, i, it == lips.end() ? -1 : (int)it->second, f.size & BSA_SIZE, 0, !shared[i], {} };
      if (l.lip >= 0) {
        lips.erase(it); // it can't go two ways, if there's an .ogg and a .wav
        l.lip_size = a.files[l.lip].size & BSA_SIZE;
        l.alone = l.alone && !shared[l.lip];
      }
      l.pools = pools_of(l, keep_speaker);
      for (int p : l.pools)
        pools[p].push_back({ l.size, (uint32_t)lines.size() });
      lines.push_back(l);
    }
  }

  // one that fits in its place, from 80% of its size. -1 if there is none
  int find_fitting(uint32_t me, const Pool &v, Rng &rng) const {
    const Line &l = lines[me];
    size_t lo = std::lower_bound(v.begin(), v.end(), std::make_pair(l.size - l.size / 5, 0u)) - v.begin(),
           hi = std::upper_bound(v.begin(), v.end(), std::make_pair(l.size, 0xFFFFFFFFu)) - v.begin();
    auto fits = [&](size_t i) { return v[i].second != me && lines[v[i].second].lip_size <= l.lip_size; };
    for (int tries = 0 ; tries < 20 && hi > lo ; tries++) {
      size_t i = lo + rng.below((uint32_t)(hi - lo));
      if (fits(i))
        return v[i].second;
    }
    for (size_t i = hi ; i > lo ; i--)
      if (fits(i - 1))
        return v[i - 1].second;
    return -1;
  }

  // one in the same archive that already has a sound we can play too.
  // done: these, as sorted {size of that sound, line}
  int find_other(uint32_t me, int pool, uint32_t max, const Pool &done, Rng &rng) const {
    const Line &l = lines[me];
    size_t lo = std::lower_bound(done.begin(), done.end(), std::make_pair(l.size - l.size / 5, 0u)) - done.begin(),
           hi = std::upper_bound(done.begin(), done.end(), std::make_pair(max, 0xFFFFFFFFu)) - done.begin();
    auto fits = [&](size_t i) {
      uint32_t gets = lines[done[i].second].gets;
      const std::vector<int> &v = lines[gets].pools;
      return gets != me && std::find(v.begin(), v.end(), pool) != v.end();
    };
    for (int tries = 0 ; tries < 20 && hi > lo ; tries++) {
      size_t i = lo + rng.below((uint32_t)(hi - lo));
      if (fits(i))
        return done[i].second;
    }
    for (size_t i = hi ; i > lo ; i--)
      if (fits(i - 1))
        return done[i - 1].second;
    return -1;
  }

  // 'at' plays the sound of 'from', and it's read at the place of 'place'
  void put(uint32_t at, uint32_t from, uint32_t place) {
    const Line &a = lines[at], &f = lines[from], &p = lines[place];
    VoiceArchive &to = archives[a.archive], &src = archives[f.archive];
    auto one = [&](uint32_t at_file, uint32_t from_file, uint32_t place_file) {
      const BsaFile &s = src.files[from_file];
      uint32_t size = s.size & BSA_SIZE, where = to.files[place_file].data;
      bool compressed = !(src.flags & BSA_COMPRESSED) != !(s.size & BSA_FLIP),
           flip = compressed != !!(to.flags & BSA_COMPRESSED);
      uint32_t rec[2] = { size | (flip ? BSA_FLIP : 0), where };
      to.out.add(to.files[at_file].rec, (char*)rec, 8);
      if (at == place && size)
        to.out.loans.push_back({ where, size, f.archive, s.data });
    };
    one(a.file, f.file, p.file);
    if (a.lip >= 0)
      one(a.lip, f.lip, p.lip);
    to.moved++;
    to.borrowed += a.archive != f.archive;
    std::string &s = to.out.sounds[to.files[p.file].data];
    s = (s.empty() ? "" : s + " or ") + path(a) + " <- " + path(f) + " (" + std::to_string(f.size) + " bytes)";
  }

  void mix(uint64_t seed, bool keep_speaker) {
    for (uint32_t i = 0 ; i < archives.size() ; i++)
      collect(i, keep_speaker);
    for (Pool &p : pools)
      std::sort(p.begin(), p.end());

    for (uint32_t a = 0 ; a < archives.size() ; a++) {
      Rng rng(seed, ("voice" + archives[a].name).c_str());
      std::vector<uint32_t> left;
      Pool done;
      for (uint32_t i = 0 ; i < lines.size() ; i++) {
        Line &l = lines[i];
        if (l.archive != a)
          continue;
        if (l.alone)
          l.gets = find_fitting(i, pools[l.pools[0]], rng);
        if (l.gets >= 0) {
          put(i, l.gets, i);
          done.push_back({ lines[l.gets].size, i });
        } else
          left.push_back(i);
      }
      std::sort(done.begin(), done.end());
      // the shortest ones and people with few lines
      for (uint32_t i : left) {
        const Line &l = lines[i];
        int place = -1, gets = -1;
        for (int p : l.pools) {
          if (place < 0 && gets < 0)
            place = find_other(i, p, l.size + l.size / 4, done, rng);
          if (place < 0 && gets < 0 && l.alone)
            gets = find_fitting(i, pools[p], rng);
        }
        const Pool &any = pools[l.pools.back()];
        if (place < 0 && l.alone) {
          // the longest ones: take the next shorter
          for (size_t k = std::lower_bound(any.begin(), any.end(), std::make_pair(l.size, i)) - any.begin() ; gets < 0 && k > 0 ; k--)
            if (lines[any[k - 1].second].lip_size <= l.lip_size)
              gets = any[k - 1].second;
        }
        if (place < 0 && gets < 0)
          place = find_other(i, l.pools.back(), l.size * 2, done, rng);
        if (place >= 0)
          put(i, lines[place].gets, place);
        else if (gets >= 0)
          put(i, gets, i);
        else {
          std::string &s = archives[a].out.sounds[file(l).data]; // for the log
          s = (s.empty() ? "" : s + " or ") + path(l);
        }
      }
    }
  }
};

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
