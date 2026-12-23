// dump_scenes=1 writes how the childhood scenes work (their quests, scripts,
// packages, dialogue results and named things in vault 101) from your own
// Fallout3.esm to arbidoor_scenes.txt. for finding out why a scene gets stuck
#pragma once

#include <set>
#include "overlay.h"
#include "win.h"

namespace rando {

#define ARB_SCENES "arbidoor_scenes.txt"

struct SubRec { std::string type, data; };

inline std::vector<SubRec> sub_records(const char *b, uint32_t len) {
  std::vector<SubRec> v;
  uint32_t pos = 0, big = 0;
  while (pos + 6 <= len) {
    std::string type(b + pos, 4);
    uint32_t size = rd16(b + pos + 4);
    pos += 6;
    if (type == "XXXX" && size == 4 && pos + 4 <= len) { // next one is > 64k
      big = rd32(b + pos);
      pos += 4;
      continue;
    }
    if (big) {
      size = big;
      big = 0;
    }
    if (size > len - pos)
      break;
    v.push_back({ type, std::string(b + pos, size) });
    pos += size;
  }
  return v;
}

struct SceneDump {
  std::string out;
  std::set<uint32_t> quests; // the childhood ones
  std::set<uint32_t> scripts; // that have to do with them

  static std::string id(uint32_t v) {
    char s[12];
    snprintf(s, sizeof(s), "%08X", v);
    return s;
  }
  static std::string find(const std::vector<SubRec> &subs, const char *type) {
    for (const SubRec &s : subs)
      if (s.type == type)
        return s.data;
    return "";
  }
  static uint32_t ref(const std::vector<SubRec> &subs, const char *type) {
    std::string s = find(subs, type);
    return s.size() >= 4 ? rd32(s.data()) : 0;
  }
  static bool about_childhood(const std::string &s) { return lower(s).find("cg0") != std::string::npos; }

  void print(const char *h, const std::vector<SubRec> &subs) {
    out += "\n==== " + std::string(h, 4) + " " + id(rd32(h + 12)) + " flags " + id(rd32(h + 8)) + "\n";
    for (const SubRec &s : subs) {
      if (s.type == "SCDA" || s.type == "MODT") // compiled script, model hashes
        continue;
      out += s.type + ": ";
      bool text = s.type == "SCTX";
      if (!text && s.data.size() > 3 && s.data.back() == 0) {
        text = true;
        for (size_t i = 0 ; i + 1 < s.data.size() ; i++)
          text = text && (uint8_t)s.data[i] >= 32;
      }
      if (text)
        out += s.data.c_str();
      else
        for (size_t i = 0 ; i < s.data.size() && i < 128 ; i++) {
          char x[4];
          snprintf(x, sizeof(x), i % 4 == 3 ? "%02X " : "%02X", (uint8_t)s.data[i]);
          out += x;
        }
      out += "\n";
    }
  }

  // 'vault': inside of a vault 101 cell
  void record(const char *h, const char *b, uint32_t len, bool &vault) {
    std::string type(h, 4);
    if (rd32(h + 8) & 0x00040000) // compressed
      return;
    bool scene = type == "QUST" || type == "SCPT" || type == "PACK" || type == "INFO";
    bool placed = type == "REFR" || type == "ACHR" || type == "ACRE";
    if (!scene && type != "CELL" && !(placed && vault))
      return;
    std::vector<SubRec> subs = sub_records(b, len);
    std::string name = find(subs, "EDID");
    bool want = false;
    if (type == "CELL") {
      vault = lower(name).find("vault101") != std::string::npos;
      want = vault;
    } else if (placed)
      want = !name.empty() || type != "REFR";
    else if (type == "INFO")
      want = quests.count(ref(subs, "QSTI")) != 0;
    else {
      want = about_childhood(name);
      for (const SubRec &s : subs)
        want = want || (s.type == "SCTX" && about_childhood(s.data));
      // the script of a childhood quest has all the timers
      want = want || (type == "SCPT" && scripts.count(rd32(h + 12)));
      if (type == "QUST" && lower(name).compare(0, 3, "cg0") == 0) {
        quests.insert(rd32(h + 12));
        scripts.insert(ref(subs, "SCRI"));
      }
    }
    if (want)
      print(h, subs);
  }

  void group(const char *b, uint32_t pos, uint32_t end, bool &vault) {
    while (pos + 24 <= end) {
      uint32_t size = rd32(b + pos + 4);
      if (!memcmp(b + pos, "GRUP", 4)) {
        if (size < 24 || size > end - pos)
          return;
        group(b, pos + 24, pos + size, vault);
        pos += size;
      } else {
        if (size > end - pos - 24)
          return;
        record(b + pos, b + pos + 24, size, vault);
        pos += 24 + size;
      }
    }
  }

  bool read(Source &src) {
    // quests first, the others are found through them
    for (const char *want : { "QUST", "SCPT", "PACK", "DIAL", "CELL" }) {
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
        if (!memcmp(h + 8, want, 4)) {
          std::vector<char> b(size);
          if (!src.read((uint32_t)pos, b.data(), size))
            return false;
          bool vault = false;
          group(b.data(), 24, size, vault);
        }
        pos += size;
      }
    }
    return true;
  }
};

// use this before the file hooks are in, so it sees the real files
struct PlainFile : Source {
  HANDLE h;
  PlainFile(const char *path) { h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0); }
  ~PlainFile() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
  uint32_t size() { return GetFileSize(h, 0); }
  bool read(uint32_t off, void *buf, uint32_t len) {
    LARGE_INTEGER to;
    DWORD n = 0;
    to.QuadPart = off;
    return SetFilePointerEx(h, to, 0, FILE_BEGIN) && ReadFile(h, buf, len, &n, 0) && n == len;
  }
};

// clothes for children: the game's own (editor) names for them start with KID,
// nothing else tells. only the .esm has those names, the running game doesn't
inline std::set<uint32_t> child_clothes(Source &src) {
  std::set<uint32_t> ids;
  char h[24];
  if (!src.read(0, h, 24) || memcmp(h, "TES4", 4))
    return ids;
  uint64_t pos = 24ull + rd32(h + 4), end = src.size();
  while (pos + 24 <= end && src.read((uint32_t)pos, h, 24) && !memcmp(h, "GRUP", 4)) {
    uint32_t size = rd32(h + 4);
    if (size < 24 || size > end - pos)
      break;
    if (!memcmp(h + 8, "ARMO", 4)) {
      std::vector<char> b(size);
      if (!src.read((uint32_t)pos, b.data(), size))
        break;
      for (uint32_t at = 24 ; at + 24 <= size ; ) {
        uint32_t len = rd32(&b[at + 4]);
        if (len > size - at - 24)
          break;
        if (!(rd32(&b[at + 8]) & 0x00040000) // compressed
            && lower(SceneDump::find(sub_records(&b[at + 24], len), "EDID")).compare(0, 3, "kid") == 0)
          ids.insert(rd32(&b[at + 12]));
        at += 24 + len;
      }
    }
    pos += size;
  }
  return ids;
}

inline void dump_scenes(const char *esm) {
  PlainFile src(esm);
  SceneDump d;
  if (src.h == INVALID_HANDLE_VALUE || !d.read(src)) {
    log("SKIPPED dump_scenes: can't read %s", esm);
    return;
  }
  write_file(ARB_SCENES, d.out.c_str(), CREATE_ALWAYS);
  log("dump_scenes: wrote %u bytes to %s", d.out.size(), ARB_SCENES);
}

} // namespace rando
