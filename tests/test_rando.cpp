// tests everything in src/rando that can run without the game: file overlays
// go through real windows file calls, game data is faked in memory.
//
// i686-w64-mingw32-g++ -fpermissive -masm=intel -Os -static -o test_rando.exe test_rando.cpp
// wine test_rando.exe
#include "../src/rando/rando.h"

#include <set>

using namespace rando;

int failed = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

// ---- fake files ----

std::string u32(uint32_t v) { return std::string((char*)&v, 4); }
std::string u16(uint16_t v) { return std::string((char*)&v, 2); }

void put_file(const char *name, const std::string &s) {
  HANDLE h = CreateFileA(name, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
  DWORD n;
  WriteFile(h, s.data(), s.size(), &n, 0);
  CloseHandle(h);
}

// small odd sized reads, so changes get split between reads
std::string game_read(const char *name, uint32_t step, bool overlapped_struct = false) {
  std::string s;
  HANDLE h = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
  std::vector<char> buf(step);
  DWORD n = 0;
  for (;;) {
    OVERLAPPED ov = {};
    ov.Offset = s.size();
    if (!ReadFile(h, buf.data(), step, &n, overlapped_struct ? &ov : 0) || n == 0)
      break;
    s.append(buf.data(), n);
  }
  CloseHandle(h);
  return s;
}

struct MemSource : Source {
  std::string s;
  uint32_t size() { return s.size(); }
  bool read(uint32_t off, void *buf, uint32_t len) {
    if ((uint64_t)off + len > s.size())
      return false;
    memcpy(buf, s.data() + off, len);
    return true;
  }
};

typedef std::vector<std::pair<std::string, std::vector<std::string> > > Folders;

// every file's content is its own path
std::string make_bsa(const Folders &folders) {
  uint32_t nfile = 0, folder_names = 0, file_names = 0;
  for (auto &f : folders) {
    folder_names += f.first.size() + 1;
    for (auto &n : f.second) {
      nfile++;
      file_names += n.size() + 1;
    }
  }
  uint32_t blocks = 36 + folders.size() * 16;
  uint32_t data = blocks + folders.size() + folder_names + nfile * 16 + file_names;
  std::string recs, body, names, content;
  uint32_t at_block = blocks;
  for (auto &f : folders) {
    recs += u32(1) + u32(2) + u32(f.second.size()) + u32(at_block + file_names);
    std::string b(1, (char)(f.first.size() + 1));
    b += f.first + '\0';
    for (auto &n : f.second) {
      std::string c = f.first + "\\" + n;
      b += u32(3) + u32(4) + u32(c.size()) + u32(data + content.size());
      content += c;
      names += n + '\0';
    }
    at_block += b.size();
    body += b;
  }
  return std::string("BSA\0", 4) + u32(104) + u32(36) + u32(3) + u32(folders.size()) + u32(nfile)
         + u32(folder_names) + u32(file_names) + u32(0) + recs + body + names + content;
}

// path in the index > what the game would play
std::map<std::string, std::string> play_all(const std::string &bsa) {
  MemSource src;
  src.s = bsa;
  std::vector<std::string> folders;
  std::vector<BsaFile> files;
  std::map<std::string, std::string> out;
  CHECK(read_bsa(src, folders, files));
  for (auto &f : files)
    out[folders[f.folder] + "\\" + f.name] = bsa.substr(rd32(&bsa[f.rec + 4]), rd32(&bsa[f.rec]));
  return out;
}

std::string sub(const char *type, const std::string &data) { return type + u16(data.size()) + data; }
std::string zs(const std::string &s) { return s + '\0'; }
std::string rec(const char *type, const std::string &data, uint32_t flags = 0) {
  return type + u32(data.size()) + u32(flags) + u32(0x123) + u32(0) + u32(0) + data;
}
std::string group(const char *label, const std::string &data) {
  return "GRUP" + u32(data.size() + 24) + label + u32(0) + u32(0) + u32(0) + data;
}

void test_core() {
  Ini ini;
  ini.parse("# loot=0\r\nLoot = 0\r\n;x=1\r\nseed=My Seed\r\ngravity_min=2\ngravity_max=0.5\njump_height_max=abc\nnpc_size_min=-4\nweather=1");
  Config c;
  c.read(ini);
  CHECK(!c.loot && c.weather && c.doors && !c.text_menus);
  CHECK(ini.str("seed") == "My Seed");
  CHECK(c.gravity_r.lo == 0.5f && c.gravity_r.hi == 2.0f); // swapped back
  CHECK(c.jump_r.hi == 3.0f && c.npc_size_r.lo == 0.1f);

  Rng a(5, "x"), b(5, "x"), d(5, "y"), e(6, "x");
  uint64_t first = a.next();
  CHECK(first == b.next() && first != d.next() && first != e.next());
  std::set<int> seen;
  for (int i = 0 ; i < 1000 ; i++) {
    seen.insert(a.between(1, 10));
    float f = a.real(0.5f, 1.5f);
    CHECK(f >= 0.5f && f <= 1.5f);
  }
  CHECK(seen.size() == 10 && *seen.begin() == 1 && *seen.rbegin() == 10);
}

Folders voice_folders() {
  Folders f;
  for (std::string v : { "maleadult01", "femaleadult02", "threedog" }) {
    std::vector<std::string> names;
    for (int i = 0 ; i < 40 ; i++) {
      names.push_back("line" + std::to_string(i) + ".ogg");
      if (i % 10) // some have no lip file
        names.push_back("line" + std::to_string(i) + ".lip");
    }
    f.push_back({ "sound\\voice\\fallout3.esm\\" + v, names });
  }
  std::vector<std::string> fx;
  for (int i = 0 ; i < 30 ; i++)
    fx.push_back("boom" + std::to_string(i) + ".wav");
  f.push_back({ "sound\\fx\\guns", fx });
  return f;
}

// archives by name > what the game reads from them now
std::map<std::string, std::string> mix(const std::map<std::string, std::string> &bsas, bool keep_speaker, uint64_t seed, int *moved = 0, int *borrowed = 0) {
  std::vector<VoiceArchive> a;
  std::vector<std::string> raw;
  for (auto &b : bsas) {
    MemSource src;
    src.s = b.second;
    a.push_back(VoiceArchive());
    a.back().name = b.first;
    CHECK(read_bsa(src, a.back().folders, a.back().files, &a.back().flags));
    raw.push_back(b.second);
  }
  VoiceMixer(a).mix(seed, keep_speaker);
  std::map<std::string, std::string> out;
  for (size_t i = 0 ; i < a.size() ; i++) {
    std::string s = raw[i];
    a[i].out.finish();
    for (size_t k = 1 ; k < a[i].out.loans.size() ; k++)
      CHECK(a[i].out.loans[k - 1].off + a[i].out.loans[k - 1].len <= a[i].out.loans[k].off);
    a[i].out.apply(0, &s[0], s.size(), [&](uint32_t archive, uint32_t off, char *buf, uint32_t len) {
      CHECK((uint64_t)off + len <= raw[archive].size());
      memcpy(buf, &raw[archive][off], len);
      return true;
    });
    out[a[i].name] = s;
    if (moved)
      *moved += a[i].moved;
    if (borrowed)
      *borrowed += a[i].borrowed;
  }
  return out;
}

// lines moved, lips still fit, nothing lost, fx as asked
void check_voices(const std::string &before, const std::string &after, bool same_folder, bool fx) {
  CHECK(before.size() == after.size());
  auto was = play_all(before), now = play_all(after);
  CHECK(was.size() == now.size());
  std::multiset<std::string> a, b;
  int moved = 0, fx_moved = 0, crossed = 0;
  for (auto &i : now) {
    std::string dir = i.first.substr(0, i.first.rfind('\\')), ext = i.first.substr(i.first.size() - 4);
    CHECK(i.second.size() > 4 && i.second.substr(i.second.size() - 4) == ext);
    if (ext != ".lip") {
      a.insert(was[i.first]);
      b.insert(i.second);
    }
    if (ext == ".ogg") {
      moved += i.first != i.second;
      crossed += dir != i.second.substr(0, i.second.rfind('\\'));
      std::string lip = i.first.substr(0, i.first.size() - 3) + "lip",
                  want = i.second.substr(0, i.second.size() - 3) + "lip";
      if (now.count(lip) && now.count(want))
        CHECK(now[lip] == want);
    } else if (ext == ".wav")
      fx_moved += i.first != i.second;
  }
  for (auto &s : b) // only real recordings
    CHECK(a.count(s));
  CHECK(moved > 100);
  CHECK(same_folder ? crossed == 0 : crossed > 40);
  CHECK(fx ? fx_moved > 20 : fx_moved == 0);
}

std::string make_esm() {
  std::string infos, terms, notes, quests;
  for (int i = 0 ; i < 300 ; i++) {
    std::string t = "Line number " + std::to_string(i) + std::string(i % 37, '.');
    infos += rec("INFO", sub("DATA", "ab") + sub("NAM1", zs(t)) + sub("NAM1", zs("And " + t)) + sub("NAM2", zs("editor note")));
  }
  infos += rec("INFO", sub("NAM1", zs("Hello %s, keep me")));
  infos += rec("INFO", sub("NAM1", zs("I'm compressed, keep me")), 0x00040000);
  for (int i = 0 ; i < 50 ; i++) {
    std::string body(70000 + i, 'a' + i % 26); // > 64k needs XXXX
    terms += rec("TERM", sub("EDID", zs("term")) + "XXXX" + u16(4) + u32(body.size() + 1) + "DESC" + u16(0) + zs(body) + sub("ITXT", zs("Open door " + std::to_string(i))));
    notes += rec("NOTE", sub("DATA", std::string(1, i % 2 ? 1 : 3)) + sub("TNAM", i % 2 ? zs("Dear diary " + std::to_string(i)) : "\x01\x02\x03" + std::string(1, 0)));
    quests += rec("QUST", sub("EDID", zs("MQ" + std::to_string(10 + i))) + sub("NNAM", zs("Find thing " + std::to_string(10 + i))));
  }
  return rec("TES4", sub("HEDR", "123456789012")) + group("GMST", rec("GMST", sub("DATA", zs("no touching"))))
         + group("DIAL", rec("DIAL", sub("FULL", zs("Who are you?"))) + group("wxyz", "") + group("abcd", infos))
         + group("TERM", terms) + group("NOTE", notes) + group("QUST", quests);
}

void check_texts(const std::string &before, const std::string &after) {
  CHECK(before.size() == after.size());
  MemSource a, b;
  a.s = before;
  b.s = after;
  TextSpots x, y;
  CHECK(read_esm(a, x) && read_esm(b, y)); // still a valid file
  CHECK(x[TEXT_LINE].size() == 600 && x[TEXT_PROMPT].size() == 1);
  CHECK(x[TEXT_DOCUMENT].size() == 75 && x[TEXT_QUEST].size() == 50);
  std::string masked_a = before, masked_b = after;
  for (int k = 0 ; k < TEXT_KINDS ; k++) {
    CHECK(x[k].size() == y[k].size());
    std::set<std::string> known;
    for (auto &s : x[k])
      known.insert(s.text);
    int changed = 0;
    for (size_t i = 0 ; i < x[k].size() ; i++) {
      CHECK(x[k][i].off == y[k][i].off && x[k][i].text.size() == y[k][i].text.size());
      changed += x[k][i].text != y[k][i].text;
      std::string t = y[k][i].text;
      CHECK(known.count(t) || known.count(trim(t))); // real text, padded
      masked_a.replace(x[k][i].off, x[k][i].text.size(), x[k][i].text.size(), '?');
      masked_b.replace(x[k][i].off, x[k][i].text.size(), x[k][i].text.size(), '?');
    }
    if (x[k].size() > 10)
      CHECK(changed > (int)x[k].size() * 3 / 4);
  }
  CHECK(masked_a == masked_b); // nothing else changed
}

void test_tags() {
  for (const char *s : { "raceHispanicMO6", "raceHispanicM06", "CG02CakeSpeech", "VendorContainer", "Raider01", "my_thing", "DeadBodyMale01" })
    CHECK(is_internal(s));
  for (const char *s : { "RadAway", "MacCready", "BlamCo", "Dad", "Stimpak", "Vault 101", "GNR", "Laser Pistol", "T-51b", "Mister Handy", "Yes", "iguana", "" })
    CHECK(!is_internal(s));

  auto dial = [](int type, std::string id, std::string text) {
    return rec("DIAL", sub("EDID", zs(id)) + sub("FULL", zs(text)) + sub("DATA", std::string(1, (char)type) + std::string(1, 0)));
  };
  std::vector<std::string> tagged = { "But, I'm sick. Really. <Lie.>", "<Lie> I never saw that before", "[Intelligence] So that is how it works",
                                      "Fine then [Lie] I will do it", "I'm 100% sure of that. <Lie.>" };
  std::string recs;
  for (int i = 0 ; i < 60 ; i++)
    recs += dial(0, "T" + std::to_string(i), "Option " + std::to_string(i) + std::string(i % 30, 'x'));
  for (auto &t : tagged)
    recs += rec("INFO", sub("RNAM", zs(t)));
  recs += rec("INFO", sub("RNAM", zs("<Say nothing.>")));
  size_t shuffled = recs.size();
  recs += dial(1, "Conv", "Talk with Amata") + dial(0, "GREETING", "GREETING") + dial(0, "x", "CG04ButchHelp")
          + rec("INFO", sub("RNAM", zs("I want %s, &sPlace; now"))) + rec("INFO", sub("RNAM", zs("1 < 2, you know")));
  std::string head = rec("TES4", sub("HEDR", "123456789012"));
  int gone = 0;
  for (int seed = 0 ; seed < 50 ; seed++) {
    MemSource src;
    src.s = head + group("DIAL", recs);
    TextSpots spots;
    CHECK(read_esm(src, spots) && spots[TEXT_PROMPT].size() == 66);
    Overlay o;
    shuffle_text(spots[TEXT_PROMPT], Rng(seed, "p"), o);
    o.finish();
    std::string after = src.s;
    o.apply(0, &after[0], after.size());
    size_t from = head.size() + 24 + shuffled;
    CHECK(after.substr(from) == src.s.substr(from)); // not for shuffling
    for (const char *no : { "Talk with", "CG04", "%s" })
      CHECK(after.find(no) >= from);
    auto line = [&](int i) { // the text now in the place of tagged[i]
      size_t at = src.s.find(tagged[i]);
      return after.substr(at, tagged[i].size());
    };
    CHECK(trim(line(0)).find(" <Lie.>") == trim(line(0)).size() - 7 && line(0).find("sick") == std::string::npos);
    CHECK(line(0).find("  ") == std::string::npos || line(0).find("  ") > line(0).find(">"));
    CHECK(line(1).find("<Lie> ") == 0 && line(1).find("I never") == std::string::npos);
    CHECK(line(2).find("[Intelligence] ") == 0 && line(2).find("how it works") == std::string::npos);
    CHECK(trim(line(3)).find(" [Lie]") == trim(line(3)).size() - 6);
    CHECK(line(4).find("<Lie.>") != std::string::npos);

    TextSpots whole; // text_tags=1
    CHECK(read_esm(src, whole, true) && whole[TEXT_PROMPT].size() == 66);
    Overlay w;
    shuffle_text(whole[TEXT_PROMPT], Rng(seed, "p"), w);
    w.finish();
    after = src.s;
    w.apply(0, &after[0], after.size());
    CHECK(after.substr(from) == src.s.substr(from));
    for (int i = 0 ; i < 5 ; i++) {
      gone += line(i).find_first_of("<[") == std::string::npos;
      CHECK(line(i) != tagged[i]);
    }
  }
  CHECK(gone > 100);
}

void test_choices() {
  for (const char *s : { "Yes", "OK", "[Exit]", "Go back.", "Return to Main Menu", "Cancel", "Leave it alone.", "Never mind.", "> Back" })
    CHECK(is_control(s));
  for (const char *s : { "Backflip", "\"Yeah? Up yours too, buddy!\"", "Yes, blow it up", "Leave him there and tell everyone about it", "Open door", "" })
    CHECK(!is_control(s));
  std::string mesg, term;
  for (int i = 0 ; i < 10 ; i++) {
    std::string box = sub("EDID", zs("GOAT")) + sub("DESC", zs("Question")) + sub("DNAM", u32(1)), t = sub("DESC", zs("Welcome"));
    for (int j = 0 ; j < 4 ; j++) {
      box += sub("ITXT", zs("Answer " + std::to_string(i) + std::to_string(j) + std::string(20 + i * j, 'a'))) + sub("CTDA", "condition");
      t += sub("ITXT", zs("Term " + std::to_string(i) + std::to_string(j) + std::string(i + j, 't'))) + sub("ANAM", "x");
    }
    mesg += rec("MESG", box + sub("ITXT", zs("Cancel")));
    term += rec("TERM", t + sub("ITXT", zs("Exit")));
  }
  MemSource src;
  src.s = rec("TES4", sub("HEDR", "123456789012")) + group("MESG", mesg) + group("TERM", term);
  for (int seed = 0 ; seed < 50 ; seed++) {
    TextSpots a, b;
    CHECK(read_esm(src, a) && a[TEXT_CHOICE].size() == 40 && a[TEXT_TERMINAL].size() == 40);
    Overlay o;
    TextSpots work;
    read_esm(src, work);
    CHECK(shuffle_text(work[TEXT_CHOICE], Rng(seed, "c"), o) > 36);
    CHECK(shuffle_text(work[TEXT_TERMINAL], Rng(seed, "t"), o) > 34);
    o.finish();
    MemSource now;
    now.s = src.s;
    o.apply(0, &now.s[0], now.s.size());
    CHECK(read_esm(now, b) && b[TEXT_CHOICE].size() == 40 && b[TEXT_TERMINAL].size() == 40);
    for (int k : { TEXT_CHOICE, TEXT_TERMINAL }) {
      std::set<std::string> seen;
      for (size_t i = 0 ; i < 40 ; i++) {
        if (i % 4 == 0)
          seen.clear();
        CHECK(b[k][i].off == a[k][i].off && b[k][i].text.find(k == TEXT_CHOICE ? "Answer" : "Term") == 0);
        CHECK(a[k][i].text.size() < (k == TEXT_CHOICE ? 32u : 10u) || seen.insert(trim(b[k][i].text)).second); // the shortest have little choice
      }
    }
  }
}

void test_few_lines() { // people who have no other line of the same length
  Folders f = { { "sound\\voice\\x\\maleuniquebutchkid", {} }, { "sound\\voice\\x\\malechild01", {} },
                { "sound\\voice\\x\\maleadult01", {} }, { "sound\\voice\\x\\robot", {} } };
  auto line = [&](int who, std::string n, int len) {
    f[who].second.push_back(n + std::string(len - n.size(), 'y') + ".ogg");
    f[who].second.push_back(n + std::string(len - n.size(), 'y') + ".lip");
  };
  line(0, "sweetroll", 60);
  line(0, "bully", 140);
  line(3, "beep", 60);
  line(3, "looooong", 230);
  for (int i = 0 ; i < 40 ; i++) {
    line(1, "k" + std::to_string(i), 50 + i * 3);
    line(2, "a" + std::to_string(i), 50 + i * 3);
  }
  for (int same = 0 ; same < 2 ; same++)
    for (int seed = 0 ; seed < 50 ; seed++) {
      int moved = 0;
      auto now = play_all(mix({ { "a", make_bsa(f) } }, same, seed, &moved)["a"]);
      CHECK(moved == 84); // all of them
      for (auto &i : now) {
        CHECK(i.first != i.second);
        CHECK(i.second.size() * 10 <= i.first.size() * 13);
        if (i.first.find(".ogg") != std::string::npos)
          CHECK(now[i.first.substr(0, i.first.size() - 3) + "lip"] == i.second.substr(0, i.second.size() - 3) + "lip");
        if (same && i.first.find("butchkid") != std::string::npos)
          CHECK(i.second.find("malechild01") != std::string::npos);
        if (same && i.first.find("adult") != std::string::npos)
          CHECK(i.second.find("adult") != std::string::npos);
      }
    }
}

// lines from several archives, also if one is compressed or has a recording twice
void test_mixed_voices() {
  auto folders = [](const std::string &esm, int lines) {
    Folders f;
    for (std::string v : { "maleadult01", "femaleadult01" }) {
      f.push_back({ "sound\\voice\\" + esm + "\\" + v, {} });
      for (int i = 0 ; i < lines ; i++) {
        std::string n = std::to_string(i) + std::string(i % 50, 'y');
        f.back().second.push_back(n + ".ogg");
        if (i % 7)
          f.back().second.push_back(n + ".lip");
      }
    }
    return f;
  };
  std::map<std::string, std::string> bsas = { { "game", make_bsa(folders("fallout3.esm", 200)) }, { "pitt", make_bsa(folders("thepitt.esm", 90)) },
                                              { "zeta", make_bsa(folders("zeta.esm", 60)) } };
  bsas["zeta"][12] |= BSA_COMPRESSED;
  { // two lines with the same recording
    MemSource src;
    src.s = bsas["pitt"];
    std::vector<std::string> dirs;
    std::vector<BsaFile> files;
    CHECK(read_bsa(src, dirs, files));
    bsas["pitt"].replace(files[1].rec, 8, bsas["pitt"].substr(files[3].rec, 8));
  }
  for (int same = 0 ; same < 2 ; same++) {
    int moved = 0, borrowed = 0;
    auto now = mix(bsas, same, 5, &moved, &borrowed);
    CHECK(moved > 680 && borrowed > 300);
    CHECK(now == mix(bsas, same, 5) && now != mix(bsas, same, 6));
    for (auto &b : now) {
      std::map<std::string, int> from;
      MemSource src;
      src.s = b.second;
      std::vector<std::string> dirs;
      std::vector<BsaFile> files;
      CHECK(read_bsa(src, dirs, files));
      for (auto &f : files) {
        std::string at = dirs[f.folder] + "\\" + f.name, what = b.second.substr(f.data, f.size & BSA_SIZE);
        CHECK(what.compare(0, 12, "sound\\voice\\") == 0 && what.substr(what.size() - 4) == at.substr(at.size() - 4));
        CHECK(what.size() <= at.size() * 5 / 4 + 1);
        // still the way it was in its own archive
        bool compressed = !(f.size & BSA_FLIP) != !(b.first == "zeta");
        CHECK(compressed == (what.find("zeta.esm") != std::string::npos));
        CHECK(!same || (at.find("female") != std::string::npos) == (what.find("female") != std::string::npos));
        from[what.substr(12, 4)]++;
      }
      CHECK(from["fall"] > 20 && from["thep"] > 10 && from["zeta"] > 5);
    }
  }
  { // files that start with their name don't mix with others
    auto odd = bsas;
    odd["zeta"][13] |= BSA_NAMES >> 8;
    auto now = play_all(mix(odd, false, 1)["game"]);
    for (auto &i : now)
      CHECK(i.second.find("zeta") == std::string::npos);
  }
}

void test_files() {
  std::string bsa = make_bsa(voice_folders()), esm = make_esm();
  CreateDirectoryA("Data", 0);
  put_file("Data\\Fallout - Voices.bsa", bsa);
  Folders dlc(1, { "sound\\voice\\thepitt.esm\\maleadult01", {} });
  for (int i = 0 ; i < 40 ; i++)
    dlc[0].second.push_back("dlcline" + std::to_string(i) + ".ogg");
  put_file("Data\\ThePitt - Main.bsa", make_bsa(dlc));
  put_file("Data\\Fallout3.esm", esm);
  put_file("Data\\broken.bsa", bsa.substr(0, 900));
  put_file("Data\\broken.esm", esm.substr(0, esm.size() - 9));
  put_file("Data\\other.txt", esm);

  for (int same = 0 ; same < 2 ; same++) { // overlay only
    check_voices(bsa, mix({ { "a", bsa } }, same, 1)["a"], same, false);
  }

  { // a long line must not land in a short one's place
    Folders f(1, { "sound\\voice\\a", {} });
    for (int i = 0 ; i < 200 ; i++) {
      std::string n = "x" + std::to_string(i) + std::string(i * 5, 'y'); // content is the path
      f[0].second.push_back(n + ".ogg");
      if (i % 2)
        f[0].second.push_back(n + ".lip");
    }
    auto now = play_all(mix({ { "a", make_bsa(f) } }, false, 1)["a"]);
    for (auto &i : now)
      if (i.first.find(".ogg") != std::string::npos) {
        bool ends = i.first.size() < 50 || i.first.size() > 980; // nothing near them
        CHECK(i.first != i.second && i.second.size() <= i.first.size() * 2);
        CHECK(ends || (i.second.size() * 4 <= i.first.size() * 5 && i.first.size() * 4 <= i.second.size() * 5));
        std::string a = i.first.substr(0, i.first.size() - 3) + "lip", b = i.second.substr(0, i.second.size() - 3) + "lip";
        CHECK(now.count(a) == now.count(b));
        CHECK(!now.count(a) || now[a] == b);
      }
  }

  Ini ini;
  ini.parse("sound_effects=1");
  Config c;
  c.read(ini);
  install_file_hooks(c, 42);
  CHECK(fh.active);
  std::string whole = game_read("Data\\Fallout - Voices.bsa", 1 << 20);
  CHECK(whole.size() == bsa.size() && whole.find("thepitt.esm") != std::string::npos); // borrowed
  CHECK(game_read("DATA\\fallout - voices.bsa", 1 << 20) == whole);
  CHECK(game_read("Data\\ThePitt - Main.bsa", 1 << 20).find("fallout3.esm") != std::string::npos);
  int fx_moved = 0;
  for (auto &i : play_all(whole))
    fx_moved += i.first.find("\\fx\\") != std::string::npos && i.first != i.second;
  CHECK(fx_moved > 20);
  std::string text = game_read("DATA\\Fallout3.esm", 1 << 24);
  check_texts(esm, text);
  for (uint32_t step : { 1u, 7u, 512u, 4096u }) {
    if (step > 1) // a call per byte of 3.5 MB takes a while
      CHECK(game_read("Data\\Fallout3.esm", step) == text);
    CHECK(game_read("Data\\Fallout - Voices.bsa", step) == whole);
  }
  CHECK(game_read("Data\\Fallout - Voices.bsa", 100, true) == whole);
  CHECK(game_read("Data\\broken.bsa", 512) == bsa.substr(0, 900));
  CHECK(game_read("Data\\broken.esm", 512) == esm.substr(0, esm.size() - 9));
  CHECK(game_read("Data\\other.txt", 4096) == esm); // reused handles don't leak changes
  CHECK(read_file("Data\\other.txt") == esm);
  CHECK(fh.open.empty());
  CHECK(read_file(ARB_LOG).find("voice: sound\\voice\\") != std::string::npos);
}

void put_file(const char *name, const std::string &data);
void test_dump() {
  auto rid = [](std::string r, uint32_t id) { return r.replace(12, 4, u32(id)); };
  std::string quests = rid(rec("QUST", sub("EDID", zs("CG01")) + sub("SCRI", u32(0x77)) + sub("INDX", u16(10)) + sub("SCTX", "set x to 1\r\nSetStage CG01 20")), 0x55)
                       + rec("QUST", sub("EDID", zs("MS11")) + sub("SCTX", "nothing here")),
              scripts = rid(rec("SCPT", sub("EDID", zs("babyscript")) + sub("SCTX", "timer stuff")), 0x77)
                        + rec("SCPT", sub("EDID", zs("other")) + sub("SCTX", "not this")),
              infos = rec("INFO", sub("QSTI", u32(0x55)) + sub("NAM1", zs("come here")))
                      + rec("INFO", sub("QSTI", u32(0x56)) + sub("NAM1", zs("go away"))),
              cells = rec("CELL", sub("EDID", zs("Vault101a"))) + group("xxxx", rec("REFR", sub("EDID", zs("CribGate"))) + rec("REFR", sub("NAME", "zzzz")) + rec("ACHR", sub("NAME", u32(0xABC))))
                      + rec("CELL", sub("EDID", zs("Megaton"))) + group("yyyy", rec("REFR", sub("EDID", zs("BombRef"))));
  MemSource src; // dialogue comes before the quests here, order must not matter
  src.s = rec("TES4", sub("HEDR", "123456789012")) + group("DIAL", infos) + group("CELL", cells) + group("SCPT", scripts) + group("QUST", quests);
  SceneDump d;
  CHECK(d.read(src));
  for (const char *yes : { "EDID: CG01", "SetStage CG01 20", "INDX: 0A00", "timer stuff", "come here", "Vault101a", "CribGate", "ACHR", "NAME: BC0A0000" })
    CHECK(d.out.find(yes) != std::string::npos);
  for (const char *no : { "MS11", "not this", "go away", "7A7A7A7A", "Megaton", "BombRef" })
    CHECK(d.out.find(no) == std::string::npos);
  SceneDump every;
  every.all = true;
  CHECK(every.read(src));
  for (const char *yes : { "EDID: CG01", "MS11", "not this", "Megaton", "BombRef" })
    CHECK(every.out.find(yes) != std::string::npos);
  CHECK(every.out.find("come here") == std::string::npos); // talk without a script
  put_file("Data\\dump.txt", src.s);
  PlainFile file("Data\\dump.txt"); // the same through a real file
  SceneDump f;
  CHECK(f.read(file) && f.out == d.out);
  src.s.resize(src.s.size() - 5);
  SceneDump bad;
  CHECK(!bad.read(src));
}

void test_child_clothes() {
  auto rid = [](std::string r, uint32_t id) { return r.replace(12, 4, u32(id)); };
  MemSource src;
  src.s = rec("TES4", sub("HEDR", "123456789012")) + group("WEAP", rid(rec("WEAP", sub("EDID", zs("KIDGun"))), 1))
          + group("ARMO", rid(rec("ARMO", sub("EDID", zs("KIDSuit"))), 2) + rid(rec("ARMO", sub("EDID", zs("Suit"))), 3)
                          + rid(rec("ARMO", sub("EDID", zs("kidHat")) + sub("FULL", zs("Hat"))), 4))
          + group("BOOK", "");
  CHECK((child_clothes(src) == std::set<uint32_t>{ 2, 4 }));
  src.s.resize(src.s.size() / 2); // broken files don't matter
  child_clothes(src);
  src.s = "x";
  CHECK(child_clothes(src).empty());
}

// ---- fake game ----

struct World {
  std::map<uint32_t, Ptr> forms;
  std::vector<MapEntry*> buckets;
  GameMap map, *map_ptr;
  uint32_t next_id = 0x100;

  Ptr add(int type, const char *name = 0, uint32_t id = 0) {
    Ptr p = (Ptr)calloc(1, 0x600);
    at<uint32_t>(p, 0) = vtable_of(type);
    at<uint8_t>(p, F_TYPE) = type;
    at<uint32_t>(p, F_ID) = id ? id : next_id++;
    if (name) {
      GameStr &s = at<GameStr>(p, name_at(type));
      s.data = strdup(name);
      s.len = strlen(name);
    }
    forms[id_of(p)] = p;
    return p;
  }
  void push(Ptr owner, uint32_t off, void *data) {
    Node *n = &at<Node>(owner, off);
    if (n->data) {
      while (n->next)
        n = n->next;
      n = n->next = (Node*)calloc(1, sizeof(Node));
    }
    n->data = data;
  }
  void item(Ptr owner, uint32_t off, Ptr form, int count = 1) { push(owner, off, new ItemCount{ count, form }); }
  void entry(Ptr list, Ptr form) {
    struct E { Ptr form; uint32_t rest[2]; };
    push(list, LIST_ENTRIES, new E{ form, { 1, 0 } });
  }
  void publish() {
    buckets.assign(37, 0);
    for (auto &f : forms) {
      MapEntry *&b = buckets[f.first % 37];
      b = new MapEntry{ b, f.first, f.second };
    }
    map = { 0, 37, buckets.data(), (uint32_t)forms.size() };
    map_ptr = &map;
    addr.game_alloc = (uint32_t)malloc;
    addr.all_forms = (uint32_t)&map_ptr;
  }
};

std::vector<Ptr> forms_in(Ptr owner, uint32_t off, bool list = false) {
  std::vector<Ptr> v;
  each(owner, off, [&](void *&e) { v.push_back(list ? *(Ptr*)e : ((ItemCount*)e)->form); });
  return v;
}

struct Scene {
  World w;
  std::vector<Ptr> npcs, conts, lists, creas, lvlc, lvln, weathers;
  Ptr player, caps, quest_gun, scripted, laser, child, dad, dog, gear_list;
  std::vector<Ptr> kids;
  Ptr kid_list, both_list, unworn;
  Setting jump = { 0, {}, "fJumpHeightMin" };

  Scene() {
    static char race[0x100], kid_race[0x100];
    at<uint32_t>(kid_race, RACE_FLAGS) = RACE_CHILD;
    player = w.add(T_NPC, "Dog", ID_PLAYER_BASE);
    at<float>(player, NPC_HEIGHT) = 1;
    caps = w.add(T_MISC, "Bottle Cap", ID_CAPS);
    std::vector<Ptr> guns, things, ammo, suits, hats;
    for (int i = 0 ; i < 30 ; i++) {
      std::string n = std::to_string(i);
      guns.push_back(w.add(T_WEAP, ("Gun " + n).c_str()));
      at<uint8_t>(guns[i], WEAP_TYPE) = i % 10;
      things.push_back(w.add(T_MISC, ("Thing " + n).c_str()));
      ammo.push_back(w.add(T_AMMO, ("Ammo " + n).c_str()));
      suits.push_back(w.add(T_ARMO, ("Suit " + n).c_str()));
      at<uint32_t>(suits[i], ARMO_SLOTS) = 0x4;
      hats.push_back(w.add(T_ARMO, ("Hat " + n).c_str()));
      at<uint32_t>(hats[i], ARMO_SLOTS) = 0x400;
    }
    quest_gun = w.add(T_WEAP, "Quest Gun");
    at<uint32_t>(quest_gun, F_FLAGS) = FLAG_QUEST_ITEM;
    scripted = w.add(T_MISC, "Scripted Thing");
    at<uint32_t>(scripted, script_at(T_MISC)) = 1;
    laser = w.add(T_WEAP, "Robot Laser");
    at<uint8_t>(laser, WEAP_FLAGS1) = WEAP_EMBEDDED;

    gear_list = w.add(T_LVLI);
    for (int i = 0 ; i < 10 ; i++) {
      w.entry(gear_list, guns[i]);
      Ptr l = w.add(T_LVLI);
      w.entry(l, things[i]);
      w.entry(l, ammo[i]);
      lists.push_back(l);
    }
    for (int i = 0 ; i < 30 ; i++) {
      Ptr n = w.add(T_NPC, ("Person " + std::to_string(i)).c_str());
      at<void*>(n, NPC_RACE) = race;
      at<float>(n, NPC_HEIGHT) = 1;
      at<uint32_t>(n, ACTOR_FLAGS) = i < 10 ? ACTOR_ESSENTIAL : 0;
      at<uint32_t>(n, script_at(T_NPC)) = i >= 10 && i < 13;
      w.item(n, ACTOR_ITEMS, guns[i]);
      w.item(n, ACTOR_ITEMS, suits[i]);
      w.item(n, ACTOR_ITEMS, hats[i]);
      w.item(n, ACTOR_ITEMS, things[i]);
      w.item(n, ACTOR_ITEMS, gear_list);
      npcs.push_back(n);
      Ptr c = w.add(T_CONT, ("Box " + std::to_string(i)).c_str());
      w.item(c, CONT_ITEMS, guns[i]);
      w.item(c, CONT_ITEMS, things[i]);
      w.item(c, CONT_ITEMS, i % 2 ? caps : ammo[i], 50);
      w.item(c, CONT_ITEMS, quest_gun);
      w.item(c, CONT_ITEMS, scripted);
      conts.push_back(c);
      Ptr cr = w.add(T_CREA, ("Beast " + std::to_string(i)).c_str());
      at<float>(cr, CREA_SCALE) = 1;
      w.item(cr, ACTOR_ITEMS, laser);
      w.item(cr, ACTOR_ITEMS, guns[i]);
      creas.push_back(cr);
    }
    dad = w.add(T_NPC, "Dad"); // no flag or script, only the name
    at<void*>(dad, NPC_RACE) = race;
    at<float>(dad, NPC_HEIGHT) = 1;
    w.item(dad, ACTOR_ITEMS, suits[1]);
    child = w.add(T_NPC, "Kid");
    at<void*>(child, NPC_RACE) = kid_race;
    w.item(child, ACTOR_ITEMS, suits[0]);
    kid_list = w.add(T_LVLI); // only children use it
    both_list = w.add(T_LVLI);
    w.entry(both_list, suits[2]);
    w.item(npcs[20], ACTOR_ITEMS, both_list);
    for (int i = 0 ; i < 10 ; i++) {
      std::string n = std::to_string(i);
      Ptr k = w.add(T_NPC, ("Child " + n).c_str()), suit = w.add(T_ARMO, ("Kidsuit " + n).c_str()),
          hat = w.add(T_ARMO, ("Kidhat " + n).c_str());
      at<uint32_t>(suit, ARMO_SLOTS) = 0x4;
      at<uint32_t>(hat, ARMO_SLOTS) = 0x400;
      at<void*>(k, NPC_RACE) = kid_race;
      w.item(k, ACTOR_ITEMS, suit);
      w.item(k, ACTOR_ITEMS, i ? hat : hats[0]); // a hat for all ages
      w.item(k, ACTOR_ITEMS, guns[i]);
      w.item(k, ACTOR_ITEMS, kid_list);
      w.item(k, ACTOR_ITEMS, both_list);
      w.entry(kid_list, suit);
      kids.push_back(k);
      if (!i)
        unworn = hat;
    }
    dog = w.add(T_CREA, "Dogmeat");
    at<uint32_t>(dog, script_at(T_CREA)) = 1;
    for (int i = 0 ; i < 10 ; i++) {
      lvlc.push_back(w.add(T_LVLC));
      lvln.push_back(w.add(T_LVLN));
      for (int k = 0 ; k < 3 ; k++) {
        w.entry(lvlc[i], creas[i * 3 + k]);
        w.entry(lvln[i], npcs[i * 3 + k]);
      }
      if (i)
        w.entry(lvlc[i], lvlc[0]); // nested list
      w.entry(lvlc[i], dog);
      Ptr we = w.add(T_WTHR);
      for (uint32_t v : { 0x18, 0x2C, 0x38, 0x44, 0x50, 0xA0 })
        at<uint32_t>(we, v) = 0xD00000 + v;
      at<uint32_t>(we, 0xE0) = i;
      for (int time = 0 ; time < 4 ; time++)
        at<uint32_t>(we, 0xE0 + 3 * 16 + time * 4) = i == 9 ? 0 : 0x00505050; // the last one is space
      at<uint32_t>(we, 0x2F0) = i;
      at<uint32_t>(we, 0x200) = i; // unknown part, stays
      weathers.push_back(we);
    }
    jump.v.f = 100;
    use();
  }
  void use() { // the game sees this one
    static MapEntry *b[1], e;
    e = { 0, 0, &jump };
    b[0] = &e;
    static char gs[0x120];
    at<GameMap>(gs, 0x10C) = { 0, 1, b, 1 };
    static void *gsp = gs;
    addr.settings = (uint32_t)&gsp;
    w.publish();
  }
};

std::string describe(Scene &s) {
  std::string d;
  for (auto &f : s.w.forms) {
    Ptr p = f.second;
    d += std::to_string(f.first) + " " + (name_of(p) ? name_of(p)->data : "") + ":";
    int t = type_of(p);
    std::vector<Ptr> v;
    if (t == T_NPC || t == T_CREA) v = forms_in(p, ACTOR_ITEMS);
    if (t == T_CONT) v = forms_in(p, CONT_ITEMS);
    if (t == T_LVLI || t == T_LVLC || t == T_LVLN) v = forms_in(p, LIST_ENTRIES, true);
    for (Ptr i : v)
      d += " " + std::to_string(id_of(i));
    if (t == T_NPC || t == T_CREA)
      d += " " + std::to_string(at<float>(p, NPC_HEIGHT)) + std::to_string(at<float>(p, CREA_SCALE)) + std::string((char*)p + ACTOR_SPECIAL, 7) + std::string((char*)p + NPC_SKILLS, 14);
    if (t == T_WTHR)
      d += std::to_string(at<uint32_t>(p, 0xE0));
    d += "\n";
  }
  return d + std::to_string(s.jump.v.f);
}

std::string randomize(Scene &s, const char *ini_text, const char *seed) {
  s.use(); // there may be newer scenes
  st.kid_clothes = { id_of(s.unworn) };
  Ini ini;
  ini.parse(ini_text);
  st.cfg.read(ini);
  st.seed = hash_str(seed);
  st.active = true;
  st.applied = st.no_data = false;
  apply_forms();
  CHECK(st.applied);
  return describe(s);
}

#define ALL_OFF "text_names=0\nloot=0\nnpc_weapons=0\nnpc_armor=0\nenemy_types=0\nnpc_size=0\ncreature_size=0\nnpc_special=0\nnpc_skills=0\nweather=0\njump_height=0\n"

void test_forms() {
  std::string plain;
  {
    Scene s;
    plain = describe(s);
    CHECK(randomize(s, ALL_OFF, "a") == plain); // all off changes nothing
    // each toggle works alone
    for (const char *on : { "text_names", "loot", "npc_weapons", "npc_armor", "enemy_types", "npc_size",
                            "creature_size", "npc_special", "npc_skills", "weather", "jump_height" }) {
      Scene one;
      std::string got = randomize(one, (std::string(ALL_OFF) + on + "=1").c_str(), "a");
      CHECK(got != plain);
      if (got == plain)
        printf("  %s did nothing\n", on);
    }
  }
  {
    Scene a, b, c;
    std::string x = randomize(a, "", "a");
    CHECK(x == randomize(b, "", "a")); // same seed, same game
    CHECK(x != randomize(c, "", "b"));
  }
  Scene s;
  randomize(s, "safe_story=1\ntext_names=0", "a");
  CHECK(std::string(name_of(s.player)->data) == "Dog" && at<float>(s.player, NPC_HEIGHT) == 1);
  int changed = 0;
  CHECK(at<float>(s.dad, NPC_HEIGHT) == 1 && at<uint8_t>(s.dad, ACTOR_SPECIAL) == 0);
  CHECK(std::string(name_of(forms_in(s.dad, ACTOR_ITEMS)[0])->data) == "Suit 1");
  for (Ptr n : s.npcs) {
    auto v = forms_in(n, ACTOR_ITEMS);
    CHECK(v.size() == (n == s.npcs[20] ? 6 : 5));
    CHECK(Items::gear_kind(v[0]) == ITEM_WEAPON && Items::gear_kind(v[1]) == ITEM_BODY && Items::gear_kind(v[2]) == ITEM_HEAD);
    CHECK(v[4] == s.gear_list);
    float h = at<float>(n, NPC_HEIGHT);
    CHECK(h >= 0.6f && h <= 1.5f);
    if (in_story(n)) { // as they were
      int i = std::find(s.npcs.begin(), s.npcs.end(), n) - s.npcs.begin();
      CHECK(i < 13 && h == 1 && at<uint8_t>(n, ACTOR_SPECIAL) == 0);
      CHECK(std::string(name_of(v[0])->data) == "Gun " + std::to_string(i));
      CHECK(std::string(name_of(v[1])->data) == "Suit " + std::to_string(i));
      continue;
    }
    for (int i = 0 ; i < 7 ; i++)
      CHECK(at<uint8_t>(n, ACTOR_SPECIAL + i) >= 1 && at<uint8_t>(n, ACTOR_SPECIAL + i) <= 10);
  }
  for (Ptr c : s.conts) {
    auto v = forms_in(c, CONT_ITEMS);
    CHECK(v[3] == s.quest_gun && v[4] == s.scripted);
    CHECK(v[2] == s.caps || type_of(v[2]) == T_AMMO);
    CHECK(type_of(v[0]) != T_AMMO && v[0] != s.quest_gun && v[0] != s.laser && v[0] != s.scripted);
    changed += type_of(v[0]) != T_WEAP;
  }
  CHECK(changed > 10); // guns became other things
  for (Ptr c : s.creas)
    CHECK(forms_in(c, ACTOR_ITEMS)[0] == s.laser);
  auto name = [](Ptr p) { return std::string(name_of(p)->data); };
  int other = 0;
  for (size_t i = 0 ; i < s.kids.size() ; i++) { // children only wear what children wear
    auto v = forms_in(s.kids[i], ACTOR_ITEMS);
    CHECK(name(v[0]).find("Kidsuit") == 0);
    CHECK(name(v[1]).find("Kidhat") == 0 || name(v[1]) == "Hat 0");
    CHECK(type_of(v[2]) == T_WEAP && v[3] == s.kid_list && v[4] == s.both_list);
    other += name(v[0]) != "Kidsuit " + std::to_string(i);
  }
  CHECK(other > 4);
  for (Ptr p : forms_in(s.kid_list, LIST_ENTRIES, true))
    CHECK(name(p).find("Kidsuit") == 0);
  CHECK(name(forms_in(s.both_list, LIST_ENTRIES, true)[0]) == "Suit 2");
  for (Ptr n : s.npcs) // and adults don't
    for (Ptr p : forms_in(n, ACTOR_ITEMS))
      CHECK(!name_of(p) || type_of(p) != T_ARMO || name(p).find("Kid") == std::string::npos);
  for (Ptr g : forms_in(s.gear_list, LIST_ENTRIES, true))
    CHECK(Items::gear_kind(g) == ITEM_WEAPON);
  for (size_t i = 0 ; i < s.lvlc.size() ; i++) {
    auto v = forms_in(s.lvlc[i], LIST_ENTRIES, true);
    CHECK(type_of(v[0]) == T_CREA && v.back() == s.dog);
    CHECK(i == 0 || v[3] == s.lvlc[0]); // lists stay, or they could loop
    CHECK(type_of(forms_in(s.lvln[i], LIST_ENTRIES, true)[0]) == T_NPC);
  }
  std::set<uint32_t> looks;
  for (size_t i = 0 ; i < s.weathers.size() ; i++) {
    Ptr p = s.weathers[i];
    looks.insert(at<uint32_t>(p, 0xE0));
    CHECK(at<uint32_t>(p, 0xE0) == at<uint32_t>(p, 0x2F0) && at<uint32_t>(p, 0x200) == i);
  }
  CHECK(looks.size() == s.weathers.size());
  CHECK(at<uint32_t>(s.weathers[9], 0xE0) == 9); // it's too dark for other places
  CHECK(s.jump.v.f >= 100 && s.jump.v.f <= 300);

  // names: same names, other places
  Scene n;
  std::vector<Ptr> roaches, james;
  for (int i = 0 ; i < 6 ; i++)
    roaches.push_back(n.w.add(T_CREA, i == 3 ? "radroach " : "Radroach"));
  Ptr glowing = n.w.add(T_CREA, "Glowing Radroach"), book = n.w.add(T_BOOK, "Same"), gun = n.w.add(T_NOTE, "Same");
  james.push_back(n.w.add(T_NPC, "James"));
  james.push_back(n.w.add(T_NPC, "Dad"));
  randomize(n, ALL_OFF "text_names=1", "a");
  auto now = [](Ptr p) { return std::string(name_of(p)->data); };
  for (Ptr p : roaches) {
    CHECK(now(p) == now(roaches[0]) && now(p) != "Radroach");
    CHECK(p == roaches[0] || name_of(p)->data != name_of(roaches[0])->data); // own copies
  }
  CHECK(now(glowing) != now(roaches[0]) && now(book) == now(gun) && now(book) != "Same");
  CHECK(now(james[0]) == now(james[1]) && now(james[0]) == now(n.dad));
  std::set<std::string> names;
  for (Ptr p : n.npcs) names.insert(name_of(p)->data);
  for (Ptr p : n.creas) names.insert(name_of(p)->data);
  names.insert(name_of(n.child)->data);
  for (Ptr p : n.kids) names.insert(name_of(p)->data);
  names.insert(name_of(n.dad)->data);
  names.insert(name_of(n.dog)->data);
  CHECK(names.size() >= 70 && !names.count("Dog"));

  // without safe_story everyone changes
  Scene all;
  randomize(all, "text_names=0", "a");
  CHECK(at<float>(all.dad, NPC_HEIGHT) >= 0.85f && at<float>(all.dad, NPC_HEIGHT) <= 1.1f);
  CHECK(at<float>(all.dad, NPC_HEIGHT) != 1 && at<uint8_t>(all.npcs[0], ACTOR_SPECIAL) != 0);

  // things made while playing are gone after a load, don't use them
  Scene tmp;
  Ptr gone = tmp.w.add(T_MISC, "Gone", 0xFF000001);
  tmp.w.publish();
  randomize(tmp, "", "a");
  CHECK(std::string(name_of(gone)->data) == "Gone");
  for (Ptr c : tmp.conts)
    for (Ptr i : forms_in(c, CONT_ITEMS))
      CHECK(i != gone);

  // wrong layouts must be left alone
  // ranges: the defaults are what it always was
  {
    Scene x, y, z;
    CHECK(randomize(x, "", "r") == randomize(y, "npc_special_min=1\nnpc_special_max=10\nnpc_skills_min=5\nnpc_skills_max=100", "r"));
    randomize(z, "npc_special_min=9\nnpc_special_max=7\nnpc_skills_min=200\nnpc_skills_max=-5", "r"); // swapped, out of range
    std::set<int> special, skills;
    for (int k = 0 ; k < 30 ; k++) {
      for (int i = 0 ; i < 7 ; i++) special.insert(at<uint8_t>(z.npcs[k], ACTOR_SPECIAL + i));
      for (int i = 0 ; i < 14 ; i++) skills.insert(at<uint8_t>(z.npcs[k], NPC_SKILLS + i));
    }
    CHECK((special == std::set<int>{ 7, 8, 9 }) && *skills.begin() < 10 && *skills.rbegin() <= 100 && *skills.rbegin() > 90);
  }
  Scene bad;
  for (auto &f : bad.w.forms)
    if (type_of(f.second) != T_CONT)
      at<uint32_t>(f.second, 0) = 0x1234;
  std::string before = describe(bad);
  CHECK(randomize(bad, "", "a") == before);
}

// ---- fake running game ----

float values[80];
float __thiscall fake_get(void*, uint32_t av) { return values[av]; }
void __thiscall fake_set(void*, uint32_t av, float v) { values[av] = v; }
Ptr fake_ctrl;
Ptr __thiscall fake_controller(void*) { return fake_ctrl; }

int frames = 0;
void __fastcall real_frame(void *self) { frames += (int)self; }

std::vector<uint8_t> saved;
bool reading;
bool fake_write(uint32_t type, uint32_t, const void *b, uint32_t n) { saved.assign((uint8_t*)b, (uint8_t*)b + n); return true; }
bool fake_next(uint32_t *type, uint32_t *v, uint32_t *n) {
  if (saved.empty() || !reading) return false;
  reading = false;
  *type = REC_STATS; *v = 1; *n = saved.size();
  return true;
}
uint32_t fake_read(void *b, uint32_t n) { memcpy(b, saved.data(), n); return n; }

// settings that change while the game runs
std::string change(Scene &s, std::string ini) {
  write_file(ARB_INI, ini.c_str(), CREATE_ALWAYS);
  before_load();
  return describe(s);
}

void test_reload() {
  std::string plain, full, some;
  const char *part = "loot=0\nnpc_size=0\nweather=0\nenemy_types=0\ntext_names=0\nnpc_armor=0\n";
  { Scene s; plain = describe(s); }
  { Scene s; full = randomize(s, "", "a"); }
  { Scene s; some = randomize(s, part, "a"); }
  CHECK(full != plain && some != plain && some != full);

  Scene s;
  CHECK(randomize(s, "", "a") == full);
  for (int i = 0 ; i < 3 ; i++) { // off and on doesn't pile up
    CHECK(change(s, ALL_OFF) == plain);
    CHECK(change(s, "loot=1\n") == full);
    CHECK(change(s, part) == some);
    CHECK(change(s, "enabled=0\n") == plain);
    CHECK(change(s, "enabled=1\n") == full);
  }
  // one by one, always the same as if the game started like that
  for (const char *off : { "text_names", "loot", "npc_weapons", "npc_armor", "enemy_types", "npc_size", "creature_size",
                           "npc_special", "npc_skills", "weather", "jump_height" }) {
    std::string ini = std::string(off) + "=0\n", fresh;
    { Scene other; fresh = randomize(other, ini.c_str(), "a"); }
    Scene mine;
    CHECK(fresh != full && randomize(mine, "", "a") == full);
    CHECK(change(mine, ini) == fresh && change(mine, "loot=1\n") == full);
  }
}

void test_reload_files() {
  Scene s;
  std::string plain = describe(s), full = randomize(s, "", "a");
  // files that are gone, empty, cut off or nonsense
  CHECK(change(s, "loot=1\n") == full);
  DeleteFileA(ARB_INI);
  before_load();
  CHECK(describe(s) == full);
  CHECK(change(s, "") == full);
  CHECK(change(s, "# only this\n") == full && change(s, "=\n=5\n\x01\x02 what") == full);
  CHECK(change(s, "npc_size_min=abc\nnpc_size_max=\ngravity_m") == full);
  CHECK(change(s, "jump_height_min=nan\njump_height_max=1e99\nlo").size() > 0);
  CHECK(change(s, ALL_OFF) == plain);

  // text and sounds need a restart, the rest of the file works
  int voices = st.cfg.voice_lines;
  change(s, "voice_lines=0\nlog_voices=0\nseed=other\nloot=0");
  CHECK(st.cfg.voice_lines == voices && !st.cfg.log_voices && !st.cfg.loot && st.seed == hash_str("a"));
  CHECK(read_file(ARB_LOG).find("restart the game for: voice_lines seed") != std::string::npos);

  // a save changed some of it in the meantime
  CHECK(change(s, "loot=1\n") == full);
  Ptr list = s.lists[0], box = s.conts[0], npc = s.npcs[15];
  Ptr first = forms_in(box, CONT_ITEMS)[0];
  s.w.entry(list, s.caps); // a script adds something
  Node *n = &at<Node>(box, CONT_ITEMS); // read from the file again: new memory, old value
  ItemCount *was = (ItemCount*)n->data, *fresh = new ItemCount(*was);
  { Scene o; int k = 0; for (auto &f : o.w.forms) if (f.first == id_of(box)) fresh->form = forms_in(f.second, CONT_ITEMS)[0]; }
  s.use();
  fresh->form = s.w.forms[id_of(fresh->form)];
  memset(was, 0xDD, sizeof(*was));
  n->data = fresh;
  at<float>(npc, NPC_HEIGHT) = 3; // the save's own
  st.applied_key = "";
  Ptr orig = fresh->form;
  change(s, std::string(ALL_OFF) + "x=1");
  CHECK(forms_in(box, CONT_ITEMS)[0] == orig && at<float>(npc, NPC_HEIGHT) == 3);
  CHECK(at<uint32_t>(was, 4) == 0xDDDDDDDD); // freed memory was not touched
  change(s, "loot=1\ny=1");
  CHECK(forms_in(box, CONT_ITEMS)[0] == first); // same seed, same thing
  { // everybody else has what they always had
    Scene o;
    randomize(o, "", "a");
    for (size_t i = 0 ; i < s.conts.size() ; i++)
      for (int k = 0 ; k < 5 ; k++)
        CHECK(id_of(forms_in(s.conts[i], CONT_ITEMS)[k]) == id_of(forms_in(o.conts[i], CONT_ITEMS)[k]));
    for (size_t i = 1 ; i < s.lists.size() ; i++)
      CHECK(id_of(forms_in(s.lists[i], LIST_ENTRIES, true)[0]) == id_of(forms_in(o.lists[i], LIST_ENTRIES, true)[0]));
  }
  DeleteFileA(ARB_INI);
}

void test_running() {
  // the frame hook on a real 'call' in a piece of code: mov ecx, 1; call; ret
  uint8_t *code = (uint8_t*)VirtualAlloc(0, 64, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
  code[0] = 0xB9; *(uint32_t*)(code + 1) = 1; code[5] = 0xE8;
  *(uint32_t*)(code + 6) = (uint32_t)real_frame - (uint32_t)(code + 10);
  code[10] = 0xC3;
  CHECK(hook_call((uint32_t)code, (uint32_t)real_frame, (uint32_t)frame_hook, "test") == 0); // not a call
  CHECK(hook_call((uint32_t)code + 5, (uint32_t)test_forms, (uint32_t)frame_hook, "test") == 0); // wrong target
  CHECK(hook_call(0x10, 1, 2, "test") == 0);
  ((void (*)())code)();
  CHECK(frames == 1);
  st.frame_next = hook_call((uint32_t)code + 5, (uint32_t)real_frame, (uint32_t)frame_hook, "test");
  CHECK(st.frame_next == (uint32_t)real_frame);

  static uint32_t actor_vt[0x400], values_vt[8], proc_vt[0x200];
  static uint8_t player[0x700], proc[0x100], ctrl[0x500], phantom[0x20], object[0x20], phys[2][0x40];
  static Ptr player_ptr = player;
  Scene s;
  Ptr inside = s.w.add(T_CELL), outside = s.w.add(T_CELL), space = s.w.add(T_WRLD);
  at<Ptr>(outside, CELL_WORLD) = space;
  addr.player = (uint32_t)&player_ptr;
  at<void*>(player, 0) = actor_vt;
  at<void*>(player, ACTOR_VALUES) = values_vt;
  actor_vt[VT_SET_ACTOR_VALUE / 4] = (uint32_t)fake_set;
  values_vt[VT_BASE_VALUE / 4] = (uint32_t)fake_get;
  proc_vt[VT_CHAR_CONTROLLER / 4] = (uint32_t)fake_controller;
  at<void*>(player, ACTOR_PROCESS) = proc;
  at<void*>(proc, 0) = proc_vt;
  fake_ctrl = ctrl;
  at<void*>(ctrl, CTRL_PHANTOM) = phantom;
  at<float>(ctrl, CTRL_GRAVITY) = 1;
  at<void*>(phantom, HAVOK_OBJECT) = object;
  for (int i = 0 ; i < 2 ; i++)
    at<float>(phys[i], WORLD_GRAVITY + 8) = -68.6f;
  at<void*>(object, OBJECT_WORLD) = phys[0];
  for (int i = 0 ; i < 7 ; i++) values[AV_STRENGTH + i] = i == 0 ? 10 : 5;
  for (int i = 0 ; i < 14 ; i++) values[AV_BARTER + i] = 10 + i;

  static FOSESerializationInterface save = {};
  save.WriteRecord = fake_write;
  save.GetNextRecordInfo = fake_next;
  save.ReadRecordData = fake_read;
  st.save = &save;
  st.cfg.read(Ini());
  st.cfg.safe_story = 1;
  st.applied = true;
  auto run = [&](int n) { while (n--) ((void (*)())code)(); };

  run(100); // main menu, no cell
  at<Ptr>(player, REF_CELL) = inside;
  run(100);
  CHECK(frames == 201); // the game's own frame still ran each time
  CHECK(values[AV_STRENGTH] == 10 && !pl.stats_done); // still in the vault
  CHECK(at<float>(phys[0], WORLD_GRAVITY + 8) == -68.6f); // childhood has normal gravity
  st.cfg.safe_story = 0;
  run(20);
  st.cfg.safe_story = 1;
  float g1 = at<float>(phys[0], WORLD_GRAVITY + 8);
  CHECK(g1 != -68.6f && g1 <= -68.6f * 0.49f && g1 >= -68.6f * 1.51f);
  st.cfg.safe_story = 0;
  run(100);
  st.cfg.safe_story = 1;
  CHECK(at<float>(phys[0], WORLD_GRAVITY + 8) == g1); // doesn't pile up
  st.cfg.gravity = 0; // off and on again
  run(20);
  CHECK(at<float>(phys[0], WORLD_GRAVITY + 8) == -68.6f && at<float>(ctrl, CTRL_GRAVITY) == 1);
  st.cfg.gravity = 1;
  st.cfg.safe_story = 0;
  run(20);
  st.cfg.safe_story = 1;
  CHECK(at<float>(phys[0], WORLD_GRAVITY + 8) == g1);

  at<Ptr>(player, REF_CELL) = outside;
  at<void*>(object, OBJECT_WORLD) = phys[1];
  run(20);
  CHECK(at<float>(phys[1], WORLD_GRAVITY + 8) != g1);
  CHECK(pl.stats_done && pl.been_outside);
  float total = 0, skills = 0;
  for (int i = 0 ; i < 7 ; i++) {
    total += values[AV_STRENGTH + i];
    CHECK(values[AV_STRENGTH + i] >= 1 && values[AV_STRENGTH + i] <= 10);
  }
  for (int i = 0 ; i < 14 ; i++) skills += values[AV_BARTER + i];
  CHECK(total == 40 && skills == 14 * 10 + 91);

  at<Ptr>(player, REF_CELL) = inside; // back where we were
  at<void*>(object, OBJECT_WORLD) = phys[0];
  run(20);
  CHECK(at<float>(phys[0], WORLD_GRAVITY + 8) == g1);

  // with a range: new numbers in it, and all of it gets used
  {
    std::vector<float> had(values, values + 64);
    Ptr was = at<Ptr>(player, REF_CELL);
    Config c;
    Ini ini;
    ini.parse("player_special_min=4\nplayer_special_max=6\nplayer_skills_max=9\nplayer_skills_min=\n");
    c.read(ini);
    CHECK(c.player_special_roll && c.player_skills_roll);
    std::set<int> special, skills;
    for (int seed = 0 ; seed < 40 ; seed++) {
      values[AV_VARIABLE10] = 0;
      change_player_stats(player, c, seed);
      for (int i = 0 ; i < 7 ; i++) special.insert((int)values[AV_STRENGTH + i]);
      for (int i = 0 ; i < 14 ; i++) skills.insert((int)values[AV_BARTER + i]);
    }
    CHECK((special == std::set<int>{ 4, 5, 6 }) && (skills == std::set<int>{ 5, 6, 7, 8, 9 }));
    std::copy(had.begin(), had.end(), values);
    at<Ptr>(player, REF_CELL) = was;
    pl.stats_done = true;
    Config plain;
    plain.read(Ini());
    CHECK(!plain.player_special_roll && !plain.player_skills_roll);
    Ini one;
    one.parse("npc_skills_max=3\ngravity_min=2\nnpc_size_min=1.4\nnpc_size_max=0.8\n");
    plain.read(one);
    CHECK(plain.npc_skills_r.lo == 3 && plain.npc_skills_r.hi == 3 && plain.gravity_r.lo == 2 && plain.gravity_r.hi == 2);
    CHECK(plain.npc_size_r.lo == 0.8f && plain.npc_size_r.hi == 1.4f);
  }

  // once per character: survives save + load, a save from before rolls again
  on_save(0);
  pl.stats_done = pl.been_outside = false;
  reading = true;
  on_load(0);
  CHECK(pl.stats_done && pl.been_outside);
  on_new_game(0);
  CHECK(!pl.stats_done && !pl.been_outside);
  // FOSE has nothing for this save, but the character was changed already
  std::vector<float> had(values, values + 64);
  Ptr where = at<Ptr>(player, REF_CELL);
  at<Ptr>(player, REF_CELL) = outside;
  run(20);
  CHECK(pl.stats_done && std::vector<float>(values, values + 64) == had);
  at<Ptr>(player, REF_CELL) = where;
  on_new_game(0);

  // a character without a name must not crash (skip_intro)
  static uint8_t base[0x200];
  CHECK(character_name() == "");
  at<Ptr>(player, REF_BASE) = base;
  CHECK(character_name() == "");
  at<const char*>(base, name_at(T_NPC)) = "";
  CHECK(character_name() == "");
  at<const char*>(base, name_at(T_NPC)) = "Dog";
  CHECK(character_name() == "Dog");

  // not gravity? hands off
  pl.been_outside = true;
  at<float>(phys[0], WORLD_GRAVITY) = 3;
  at<float>(phys[0], WORLD_GRAVITY + 8) = 7;
  run(20);
  CHECK(at<float>(phys[0], WORLD_GRAVITY + 8) == 7);

  // data that shows up while the menu is running gets picked up once stable
  st.applied = false;
  addr.all_forms = 0x10;
  run(120);
  CHECK(!st.applied);
}

// ---- childhood ----

uint32_t fake_now;
World *vault;
std::vector<std::pair<uint32_t, int> > stages; // in the order they were set
bool __thiscall fake_stage(void *q, uint32_t stage) {
  uint32_t id = id_of((Ptr)q);
  stages.push_back({ id, (int)stage });
  at<uint8_t>(q, QUEST_STAGE) = stage;
  if (stage == 100 && id != Q_GOAT) // starts the next one
    at<uint8_t>(vault->forms[id == Q_BIRTH ? Q_BABY : id == Q_BABY ? Q_PARTY : Q_GOAT], QUEST_STAGE) = 5;
  return true;
}
void __cdecl fake_pos(void *ref, int axis, float v) { at<float>(ref, REF_POS + 4 * (axis - 'X')) = v; }

void test_scenes() {
  auto play = [](int skip, int seconds) {
    for (int i = 0 ; i < seconds * 10 ; i++) {
      fake_now += 100;
      watch_scenes(skip);
    }
  };
  auto stage = [](uint32_t q) -> uint8_t& { return at<uint8_t>(vault->forms[q], QUEST_STAGE); };
  scene.clock = [] { return fake_now; };
  addr.stage_fn = (uint32_t)fake_stage;
  addr.set_pos = (uint32_t)fake_pos;
  addr.open_state = 0x10; // not in this exe, so it is not called
  World w;
  vault = &w;
  for (uint32_t q : { Q_BIRTH, Q_BABY, Q_PARTY, Q_GOAT })
    w.add(T_QUST, 0, q);
  Ptr dad = w.add(T_ACHR, 0, ID_BABY_DAD);
  for (uint32_t m : { 0x000457C2, 0x000457C0, 0x000401BA, 0x0003A180 })
    at<float>(w.add(T_REFR, 0, m), REF_POS) = m;
  w.publish();

  play(2, 60); // nothing going on
  CHECK(stages.empty());
  stage(Q_BIRTH) = 9; // too early
  play(2, 30);
  CHECK(stages.empty());
  stage(Q_BIRTH) = 10;
  play(0, 60); // off
  CHECK(stages.empty());
  play(1, 30); // only birth
  CHECK(stages.size() == 1 && stages[0].first == Q_BIRTH && stages[0].second == 100);
  play(2, 30); // the rest, in order
  std::vector<std::pair<uint32_t, int> > want = { { Q_BIRTH, 100 }, { Q_BABY, 100 }, { Q_PARTY, 10 }, { Q_PARTY, 100 }, { Q_GOAT, 100 } };
  CHECK(stages == want);
  play(2, 60); // and then it's over
  CHECK(stages.size() == 5);

  stages.clear();
  for (uint32_t q : { Q_BABY, Q_PARTY, Q_GOAT })
    stage(q) = 0;
  stage(Q_BIRTH) = 10;
  play(3, 60); // to the party and no further
  want = { { Q_BIRTH, 100 }, { Q_BABY, 100 } };
  CHECK(stages == want && stage(Q_PARTY) == 5);

  stages.clear();
  stage(Q_BABY) = 10; // waits for you, not for dad
  play(0, 300);
  CHECK(stages.empty());
  stage(Q_BABY) = 14;
  for (int i = 1 ; i <= 10 ; i++) { // still walking
    at<float>(dad, REF_POS) = i * 20;
    play(0, 1);
  }
  CHECK(at<float>(dad, REF_POS) == 200);
  play(0, 2); // a short break is fine
  CHECK(at<float>(dad, REF_POS) == 200 && stages.empty());
  play(0, 4);
  CHECK(at<float>(dad, REF_POS) == 0x000457C2 && stages.empty());
  play(0, 10); // and if that didn't help either
  CHECK(stages.size() == 1 && stages[0].second == 16);
  play(0, 5); // close to the next marker: takes his time to talk
  CHECK(at<float>(dad, REF_POS) == 0x000457C2 && stages.size() == 1);
  stage(Q_BABY) = 20; // he made it
  play(0, 100);
  CHECK(at<float>(dad, REF_POS) == 0x000457C2 && stages.size() == 1);
}

// ---- people who stop walking, and playing scenes ----

std::vector<uint32_t> started; // quests set to running
void __thiscall fake_run(void *q, bool on) { started.push_back(id_of((Ptr)q)); at<uint8_t>(q, QUEST_FLAGS) |= on; }
void *__thiscall fake_trip(void *t) { memset(t, 0xEE, 0x34); return t; }
std::vector<Ptr> trips;
void __thiscall fake_travel(void*, void *trip) { trips.push_back((Ptr)trip); }

void test_rescue() {
  World w;
  vault = &w;
  static Node steps;
  Ptr cell = w.add(T_CELL), other = w.add(T_CELL), world = w.add(T_WRLD), out1 = w.add(T_CELL), out2 = w.add(T_CELL);
  at<Ptr>(out1, CELL_WORLD) = at<Ptr>(out2, CELL_WORLD) = world;
  // broken steel is the third file here. another mod has a quest with the same number
  Ptr steel = w.add(T_QUST, 0, 0x030011AD), odd = w.add(T_QUST, 0, 0x050011AD);
  at<const char*>(steel, QUEST_EDITOR_NAME) = "DLC03BS3";
  at<const char*>(odd, QUEST_EDITOR_NAME) = "Something";
  w.add(T_QUST, 0, 0x04005846); // no name, but the only one
  w.publish();
  CHECK(load_order(M_GAME) == 0 && load_order(M_STEEL) == 3 && load_order(M_LOOKOUT) == 4 && load_order(M_PITT) == -1);
  find_walks();
  uint32_t ours = 0, steels = 0;
  for (auto &i : walks) {
    CHECK(i.mod < M_COUNT && i.id && i.id < 0x1000000 && *i.name);
    ours += i.mod == M_GAME;
    steels += i.mod == M_STEEL || i.mod == M_LOOKOUT;
  }
  CHECK(ours > 40 && rescue.walks.size() == ours + steels);

  Ptr marker = w.add(T_REFR), man = w.add(T_ACHR), pack = w.add(0x49, 0, rescue.walks.begin()->first), third = w.add(T_ACRE);
  static uint8_t proc[0x40], loc[0x10], pm[0x40], menus[MENU_COUNT];
  static Ptr people[3];
  people[0] = third; // not in the near part of the list
  people[1] = man;
  at<Ptr*>(pm, PM_ACTORS) = people;
  at<uint32_t>(pm, PM_BEGIN) = 1;
  at<uint32_t>(pm, PM_END) = 3; // the last is empty
  addr.actors = (uint32_t)pm;
  addr.menus = (uint32_t)menus;
  addr.set_pos = (uint32_t)fake_pos;
  menus[MENU_HUD - MENU_FIRST] = 1;
  at<Ptr>(man, ACTOR_PROCESS) = proc;
  at<Ptr>(proc, PROCESS_PACKAGE) = pack;
  at<uint8_t>(pack, PACK_TYPE) = PACK_TRAVEL;
  at<Ptr>(pack, PACK_LOCATION) = loc;
  at<Ptr>(loc, LOC_REF) = marker;
  at<Ptr>(man, REF_CELL) = at<Ptr>(marker, REF_CELL) = cell;
  at<float>(marker, REF_POS) = 1000;
  at<float>(marker, REF_POS + 8) = 30;
  auto x = [&]() -> float& { return at<float>(man, REF_POS); };
  auto run = [](int seconds) { for (int i = 0 ; i < seconds * 10 ; i++) { fake_now += 100; watch_walks(); } };
  auto fresh = [&] { rescue.actors.clear(); x() = at<float>(man, REF_POS + 8) = 0; };

  for (int i = 0 ; i < 40 ; i++) { x() += 20; run(1); } // walks
  CHECK(x() == 800);
  run(15); // a break
  CHECK(x() == 800);
  menus[MENU_HUD - MENU_FIRST + 5] = 1;
  run(100); // you talk to him
  CHECK(x() == 800);
  menus[MENU_HUD - MENU_FIRST + 5] = 0;
  run(7);
  CHECK(x() == 1000 && at<float>(man, REF_POS + 8) == 30);
  x() = 700; // slides back: twice, no more
  run(17);
  CHECK(x() == 1000);
  x() = 700;
  run(100);
  CHECK(x() == 700 && rescue.actors.size() == 1);
  at<Ptr>(proc, PROCESS_PACKAGE) = marker; // does something else now
  run(1);
  CHECK(rescue.actors.empty());
  at<Ptr>(proc, PROCESS_PACKAGE) = pack;

  fresh(); // runs in circles
  for (int i = 0 ; i < 85 ; i++) { x() = i % 2 * 50; run(1); }
  CHECK(x() != 1000);
  for (int i = 0 ; i < 10 && x() != 1000 ; i++) { x() = i % 2 * 50; run(1); }
  CHECK(x() == 1000);

  // who must be left alone
  auto stays = [&] { fresh(); run(60); return x() == 0; };
  CHECK(!stays());
  at<uint32_t>(man, LIFE_STATE) = 2; CHECK(stays()); at<uint32_t>(man, LIFE_STATE) = 0;
  at<uint32_t>(man, F_FLAGS) = FLAG_DISABLED; CHECK(stays()); at<uint32_t>(man, F_FLAGS) = 0;
  at<Ptr>(marker, REF_CELL) = other; CHECK(stays());
  at<Ptr>(marker, REF_CELL) = 0; CHECK(stays());
  at<Ptr>(marker, REF_CELL) = out1; at<Ptr>(man, REF_CELL) = out2; CHECK(!stays()); // both outside
  at<Ptr>(marker, REF_CELL) = at<Ptr>(man, REF_CELL) = cell;
  at<uint32_t>(loc, LOC_RADIUS) = 1200; CHECK(stays()); at<uint32_t>(loc, LOC_RADIUS) = 0;
  at<uint8_t>(loc, LOC_TYPE) = 1; CHECK(stays()); at<uint8_t>(loc, LOC_TYPE) = 0;
  at<uint8_t>(pack, PACK_TYPE) = 5; CHECK(stays()); at<uint8_t>(pack, PACK_TYPE) = PACK_TRAVEL;
  at<uint32_t>(pack, F_ID) = 0x123; CHECK(stays()); at<uint32_t>(pack, F_ID) = rescue.walks.begin()->first;
  at<Ptr>(proc, PROCESS_PACKAGE) = 0; CHECK(stays()); at<Ptr>(proc, PROCESS_PACKAGE) = pack;
  at<uint32_t>(pm, PM_END) = 5000; CHECK(stays());
  addr.actors = 0x10; CHECK(stays());
  rescue.actors.clear();
}

std::vector<void*> enabled;
void __cdecl fake_enable(void *p) { enabled.push_back(p); }

int controls = 0, kills = 0, ghost = -1;
bool kill_works = false;
void __thiscall fake_controls(void*, bool off, uint8_t which) { controls = off ? controls | which : controls & ~which; }
void __thiscall fake_ghost(void*, bool on) { ghost = on; }
void __thiscall fake_kill(void *actor, void *killer, float damage) {
  CHECK(!killer && damage == 0);
  kills++;
  if (kill_works)
    at<uint32_t>(actor, LIFE_STATE) = 2;
}

void test_sky() {
  Scene s;
  randomize(s, "loot=0", "a");
  s.use();
  static uint8_t sky[0x138], player[0x700];
  static Ptr sky_ptr;
  Ptr cell = s.w.add(T_CELL), world = s.w.add(T_WRLD);
  at<Ptr>(player, REF_CELL) = cell;
  sky_ptr = sky;
  addr.sky = (uint32_t)&sky_ptr;
  auto lines = [] {
    std::string text = read_file(ARB_LOG);
    int n = 0;
    for (size_t at = 0 ; (at = text.find("sky in ", at)) != std::string::npos ; at++)
      n++;
    return n;
  };
  int before = lines();
  at<Ptr>(sky, 0x10) = s.weathers[0];
  at<float>(sky, 0xEC) = 13;
  for (uint32_t ms : { 0, 6000 })
    log_sky(player, ms);
  CHECK(lines() == before); // indoors
  at<Ptr>(cell, CELL_WORLD) = world;
  for (uint32_t ms : { 7000, 8000, 12500, 13000, 20000 })
    log_sky(player, ms);
  CHECK(lines() == before + 1);
  at<float>(sky, 0xEC) = 23;
  for (uint32_t ms : { 21000, 27000 })
    log_sky(player, ms);
  CHECK(lines() == before + 2);
  at<Ptr>(sky, 0x10) = 0;
  log_sky(player, 40000);
  sky_ptr = 0;
  log_sky(player, 50000);
  CHECK(lines() == before + 2);
}

void test_play() {
  World w;
  vault = &w;
  static uint8_t player[0x700], proc_none[4];
  static Ptr player_ptr = player;
  addr.player = (uint32_t)&player_ptr;
  addr.stage_fn = (uint32_t)fake_stage;
  addr.quest_run = (uint32_t)fake_run;
  addr.travel_new = (uint32_t)fake_trip;
  addr.travel = (uint32_t)fake_travel;
  addr.console = 0x10; // not there
  at<Ptr>(player, REF_CELL) = w.add(T_CELL);
  for (auto &c : childhood)
    w.add(T_QUST, 0, c.quest);
  Ptr geck = w.add(T_QUST, 0, 0x14E8E), trigger = w.add(T_REFR, 0, 0x22FC1), cell = w.add(T_CELL, 0, 0x18527);
  Ptr lookout = w.add(T_QUST, 0, 0x02005846), hall = w.add(T_REFR, 0, 0x0200359F), house = w.add(T_CELL, 0, 0x02002881);
  Ptr beacon = w.add(T_REFR, 0, 0x7C709), world = w.add(T_WRLD, 0, WASTELAND), field = w.add(T_CELL);
  w.add(T_QUST, 0, 0x01000802);
  at<Ptr>(field, CELL_WORLD) = world;
  at<Ptr>(beacon, REF_CELL) = field;
  at<float>(beacon, REF_POS) = 1000;
  at<float>(trigger, REF_POS + 4) = 77;
  at<float>(trigger, REF_ANGLE + 8) = 3;
  static uint8_t info[2] = { 30, 1 };
  at<Node>(geck, QUEST_STAGES) = { info, 0 };
  at<uint8_t>(geck, QUEST_STAGE) = 200;
  at<uint8_t>(geck, QUEST_FLAGS) = 0x40 | QUEST_COMPLETED;
  w.publish();
  auto stage = [&](uint32_t q) -> uint8_t& { return at<uint8_t>(w.forms[q], QUEST_STAGE); };
  auto run = [](int seconds) { for (int i = 0 ; i < seconds * 10 ; i++) { fake_now += 100; watch_scenes(0); watch_play(); } };
  typedef std::vector<std::pair<uint32_t, int> > Steps;

  // the command: two bytes for how many, two for the length, then the text
  auto type = [](const char *text) {
    std::string d("....", 4); // starts at an offset
    d += std::string(text ? "\1\0" : "\0\0", 2);
    if (text)
      d += std::string(1, (char)strlen(text)) + '\0' + text;
    d += std::string(8, 0x55);
    double result = 9;
    uint32_t offset = 4;
    CHECK(cmd_play_scene(0, (const uint8_t*)d.data(), 0, 0, 0, 0, &result, &offset) && result == 0 && offset == 4);
  };
  stages.clear();
  play.want = -1;
  type(0); type("nonsense"); type("pitt"); // no pitt here
  CHECK(play.want == -1);
  type("GECK");
  CHECK(play.want == scene_named("geck") && play.want >= 0);
  CHECK(play_scene_command()->param_count == 1 && play_scene_command()->params[0].optional);

  // the childhood is over: straight to the scene
  for (auto &c : childhood) stage(c.quest) = c.end;
  run(1);
  CHECK(stages.empty()); // still loading
  run(10);
  CHECK((stages == Steps{ { 0x14E8E, 10 }, { 0x14E8E, 15 }, { 0x14E8E, 30 } }));
  CHECK(started == std::vector<uint32_t>{ 0x14E8E } && info[1] == 0 && at<uint8_t>(geck, QUEST_FLAGS) == (0x40 | QUEST_RUNNING));
  CHECK(trips.size() == 1 && at<Ptr>(trips[0], 0) == 0 && at<Ptr>(trips[0], 4) == cell && at<float>(trips[0], 0xC) == 77
        && at<float>(trips[0], 0x1C) == 3 && at<uint8_t>(trips[0], 0x20) == 1 && at<Ptr>(trips[0], 0x2C) == 0);
  CHECK(play.want == -1);

  type("mansion"); run(5);
  CHECK(trips.size() == 2 && at<Ptr>(trips[1], 4) == house && stage(0x02005846) == 140);
  type("abduction"); run(5);
  CHECK(trips.size() == 3 && at<Ptr>(trips[2], 0) == world && at<Ptr>(trips[2], 4) == 0 && at<float>(trips[2], 8) == 1200);

  // a childhood scene again: that one and all after it are new
  stages.clear();
  started.clear();
  type("party"); run(5);
  CHECK((stages == Steps{ { Q_PARTY, 0 } }) && stage(Q_BABY) == 100 && stage(Q_GOAT) == 0 && stage(Q_ESCAPE) == 0);
  CHECK(play.want == -1);

  // from a new game: ends what comes before, and the last one starts it
  for (auto &c : childhood) stage(c.quest) = 0;
  stage(Q_BIRTH) = 10;
  stages.clear();
  type("goat"); run(60);
  CHECK((stages == Steps{ { Q_BIRTH, 100 }, { Q_BABY, 100 }, { Q_PARTY, 10 }, { Q_PARTY, 100 } }));
  CHECK(play.want == -1 && stage(Q_GOAT) == 5);

  // and all of it for a scene from later
  stages.clear();
  type("geck"); run(30);
  CHECK((stages == Steps{ { Q_GOAT, 100 } }));
  stage(Q_ESCAPE) = 0; run(10); // the "3 years later" video
  CHECK(stages.size() == 1 && play.want >= 0);
  stage(Q_ESCAPE) = 2; run(1);
  CHECK(stages.size() == 1);
  run(2); // before amata talks to you, all at once
  CHECK((stages == Steps{ { Q_GOAT, 100 }, { Q_ESCAPE, 3 }, { Q_ESCAPE, 4 }, { Q_ESCAPE, 200 } }));
  run(10);
  CHECK((stages == Steps{ { Q_GOAT, 100 }, { Q_ESCAPE, 3 }, { Q_ESCAPE, 4 }, { Q_ESCAPE, 200 }, { 0x14E8E, 10 }, { 0x14E8E, 15 }, { 0x14E8E, 30 } }));

  // amata is talking to you, and the end of 'escape!' removes her: not now (crashed in v27)
  static uint8_t talk[MENU_COUNT];
  addr.menus = (uint32_t)talk;
  stages.clear();
  stage(Q_ESCAPE) = 4;
  talk[0x3F1 - MENU_FIRST] = 1;
  type("geck"); run(60);
  CHECK(stages.empty() && play.want >= 0);
  talk[0x3F1 - MENU_FIRST] = 0;
  run(20);
  CHECK((stages == Steps{ { Q_ESCAPE, 200 }, { 0x14E8E, 10 }, { 0x14E8E, 15 }, { 0x14E8E, 30 } }));
  stages.clear();
  stage(Q_ESCAPE) = 3; run(2); // just woke up when the command came
  type("geck"); run(3);
  CHECK((stages.size() >= 2 && stages[0] == std::make_pair((uint32_t)Q_ESCAPE, 4) && stages[1] == std::make_pair((uint32_t)Q_ESCAPE, 200)));
  run(10);
  stages.clear();
  talk[0x3F1 - MENU_FIRST] = 1; // the same for the scene itself
  type("geck"); run(60);
  CHECK(stages.empty());
  talk[0x3F1 - MENU_FIRST] = 0;
  run(1);
  CHECK(stages.empty());
  run(5);
  CHECK(stages.size() == 3);

  // from the .ini, each time a save is loaded
  stages.clear();
  Ini ini;
  ini.parse("play_scene = Geck");
  st.cfg.read(ini);
  play_from_ini(); run(5);
  play_from_ini(); run(5);
  CHECK(stages.size() == 6);
  st.cfg.play_scene = "";
  type("geck"); play_from_ini(); run(5); // loading a save calls it off
  CHECK(stages.size() == 6);

  // every scene has what it needs
  std::set<std::string> names;
  for (auto &s : play_scenes) {
    CHECK(names.insert(s.name).second && *s.what && !s.childhood == (s.set[0].quest || s.marker));
    CHECK(!s.marker == !s.place && (s.childhood < CHILDHOOD));
  }
  // the purifier: what its door and the quest before it would have done
  {
    static struct { uint32_t id, next; double value; } vars[2] = { { WATERS_DEATH_SCENE, 0, 0 }, { WATERS_NO_FIGHTING, 0, 0 } };
    static Node list[2] = { { &vars[0], &list[1] }, { &vars[1], 0 } };
    static uint8_t script[0x10];
    at<Node*>(script, 0xC) = list;
    Ptr waters = w.add(T_QUST, 0, Q_WATERS), before = w.add(T_QUST, 0, Q_TRANQUILITY);
    Ptr dad = w.add(T_ACHR, 0, ID_WATERS_DAD), base = w.add(T_NPC);
    w.add(T_REFR, 0, 0x88225);
    w.add(T_CELL, 0, 0x18520);
    w.publish();
    at<uint8_t>(before, QUEST_FLAGS) = QUEST_RUNNING;
    addr.set_controls = (uint32_t)fake_controls;
    addr.kill = (uint32_t)fake_kill;
    addr.set_ghost = (uint32_t)fake_ghost;
    type("purifier"); run(5); // no variables: you must not be left without fists
    CHECK(controls == 0 && at<uint8_t>(before, QUEST_STAGE) == 200 && at<uint8_t>(before, QUEST_FLAGS) == QUEST_COMPLETED);
    at<Ptr>(waters, QUEST_VARS) = script;
    type("purifier"); run(5);
    CHECK(controls == 8 && vars[1].value == 1 && vars[0].value == 0 && at<uint8_t>(waters, QUEST_STAGE) == 75);

    // and dad has to die
    auto wait = [](int seconds) { for (int i = 0 ; i < seconds * 10 ; i++) { fake_now += 100; watch_dad_die(); } };
    uint32_t &life = at<uint32_t>(dad, LIFE_STATE);
    at<Ptr>(dad, REF_BASE) = base;
    at<uint32_t>(base, ACTOR_FLAGS) = 0x92;
    wait(200);
    CHECK(kills == 0); // not his time yet
    vars[0].value = 1;
    wait(55);
    CHECK(kills == 0);
    life = 6; // knocked out, that can't be killed
    wait(30);
    CHECK(kills == 0);
    life = 0;
    kill_works = true;
    wait(20);
    CHECK(kills == 1 && ghost == 0 && life == 2 && at<uint32_t>(base, ACTOR_FLAGS) == 0x90);
    life = 0; kill_works = false;
    wait(300);
    CHECK(kills == 4); // three more, then it gives up
    vars[0].value = 0; wait(1); vars[0].value = 1;
    life = 2; wait(300); // died the normal way
    at<uint8_t>(waters, QUEST_STAGE) = 80; life = 0; wait(300);
    CHECK(kills == 4);
    trips.resize(9);
    stages.resize(6);
  }

  // liberty prime: who he waits for must be in the citadel, and some brotherhood outside
  {
    size_t from = stages.size();
    for (uint32_t q : { 0x14E87, 0x1D493, 0x14E8F, 0x14E91 }) w.add(T_QUST, 0, q);
    Ptr first = w.add(T_ACHR, 0, 0x5FD2C), second = w.add(T_ACHR, 0, 0x5FD29);
    w.add(T_REFR, 0, 0xAB478);
    w.publish();
    at<uint32_t>(first, F_FLAGS) = FLAG_DISABLED;
    addr.enable = (uint32_t)fake_enable;
    type("liberty"); run(5);
    CHECK((Steps(stages.begin() + from, stages.end()) == Steps{ { 0x14E87, 210 }, { 0x1D493, 150 }, { 0x14E8F, 60 }, { 0x14E91, 10 }, { 0x14E91, 20 }, { 0x14E91, 30 } }));
    CHECK(stage(0x14E8F) == 200 && !(at<uint8_t>(w.forms[0x14E8F], QUEST_FLAGS) & QUEST_RUNNING) && stage(0x14E91) == 30);
    CHECK(enabled == std::vector<void*>{ first }); // the other one is there already
    CHECK(at<Ptr>(trips.back(), 0) == world);
    (void)second;
    trips.resize(9);
    stages.resize(6);
  }

  // an unknown exe: nothing happens
  addr.stage_fn = 0x10;
  type("geck"); run(5);
  CHECK(stages.size() == 6 && trips.size() == 9);
}

// ---- the menu of a new game ----

std::vector<std::string> box; // text and buttons of the last one
void (__cdecl *box_done)();
int box_click = -1, boxes = 0;
bool box_works = true;
uint8_t box_menus[MENU_COUNT];
bool __cdecl fake_box(const char *text, int a, const char *title, void (__cdecl *done)(), int b, int c, ...) {
  CHECK(a == 0 && title && b == 0 && c == 0x17);
  boxes++;
  if (!box_works)
    return false;
  box = { text };
  va_list args;
  va_start(args, c);
  while (const char *button = va_arg(args, const char*))
    box.push_back(button);
  va_end(args);
  box_done = done;
  box_menus[0] = 1;
  return true;
}
int8_t __cdecl fake_box_result() { return box_click; }

void test_menu() {
  CHECK(set_in_ini("# loot=5\r\nLoot = 1\r\nx=2", "loot", "0") == "# loot=5\r\nLoot =0\r\nx=2");
  CHECK(set_in_ini("a=1", "loot", "0") == "a=1\r\nloot=0\r\n" && set_in_ini("", "loot", "0") == "loot=0\r\n");
  CHECK(set_in_ini("loot=1", "loot", "0") == "loot=0" && set_in_ini("loot_x=1\n", "loot", "0") == "loot_x=1\nloot=0\r\n");
  std::set<std::string> keys;
  int next = 0;
  for (auto &p : pages) {
    CHECK(p.first == next && p.end > p.first && p.end - p.first + 3 <= MENU_BUTTONS);
    next = p.end;
  }
  CHECK(next == TOGGLES);
  for (auto &t : toggles) { // the key and the setting belong together, and it works without a restart
    Config off;
    Ini ini;
    ini.parse(std::string(t.key) + "=0\n");
    off.read(ini);
    CHECK(keys.insert(t.key).second && off.*t.value == 0);
    ini.vals[t.key] = "1";
    off.read(ini);
    CHECK(off.*t.value == 1);
    for (auto &r : restart_only)
      CHECK(r.value != t.value);
  }

  static uint8_t player[0x700];
  static Ptr player_ptr;
  Scene s;
  Ptr birth = s.w.add(T_QUST, 0, Q_BIRTH), cell = s.w.add(T_CELL);
  for (int i = 1 ; i < CHILDHOOD ; i++)
    s.w.add(T_QUST, 0, childhood[i].quest);
  const char *mine = "# mine\ngravity=0\nplayer_special=0\nplayer_skills=0\n";
  write_file(ARB_INI, mine, CREATE_ALWAYS);
  std::string plain = describe(s), first = randomize(s, mine, "a");
  s.use();
  vault = &s.w;
  player_ptr = player;
  addr.player = (uint32_t)&player_ptr;
  addr.box = (uint32_t)fake_box;
  addr.box_result = (uint32_t)fake_box_result;
  addr.menus = (uint32_t)box_menus;
  addr.stage_fn = (uint32_t)fake_stage;
  st.save = 0;
  st.ini_text = read_file(ARB_INI);
  menu.shown = false;
  menu.state = MENU_IDLE;
  play.want = -1;
  pl = decltype(pl)();
  auto run = [](int n) { while (n--) { fake_now += 16; tick(); } };
  auto click = [&](const std::string &what) {
    int found = -1;
    for (size_t i = 1 ; i < box.size() ; i++)
      if (box[i].compare(0, what.size(), what) == 0)
        found = i - 1;
    CHECK(found >= 0);
    box_click = found;
    box.clear();
    box_done(); // the game calls this, then the box closes
    run(3);
    CHECK(box.empty());
    box_menus[0] = 0;
    run(3);
  };
  auto start = [&] { // main menu, then a new game
    at<Ptr>(player, REF_CELL) = 0;
    at<uint8_t>(birth, QUEST_STAGE) = 0;
    box_menus[0] = 0;
    run(20);
    at<Ptr>(player, REF_CELL) = cell;
    at<uint8_t>(birth, QUEST_STAGE) = 5;
    boxes = 0;
    box.clear();
  };

  start();
  box_menus[MENU_LOADING - MENU_FIRST] = 1;
  run(100);
  CHECK(boxes == 0); // still loading
  box_menus[MENU_LOADING - MENU_FIRST] = 0;
  run(20);
  CHECK(boxes == 1 && box.size() == 10 && box[1] == "Gravity: off" && box[2] == "Weather: on");
  run(1000);
  CHECK(boxes == 1 && menu.state == MENU_WAIT); // takes their time
  click("Gravity"); CHECK(box[1] == "Gravity: on");
  click("Names"); CHECK(box[5] == "Names: off");
  click("Next"); CHECK(box[1] == "NPC's size: on" && box.size() == 9);
  click("Enemy types");
  click("Next");
  click("Loot"); CHECK(box[3] == "Loot: off");
  click("Next"); CHECK(box[1] == "Gravity: on"); // around, and nothing got lost
  CHECK(describe(s) == first && st.cfg.loot); // not before they are done
  int before = boxes;
  click("Start");
  CHECK(boxes == before && menu.state == MENU_IDLE);
  CHECK(st.cfg.gravity && !st.cfg.loot && !st.cfg.enemy_types && !st.cfg.text_names && st.cfg.npc_size);
  std::string file = read_file(ARB_INI);
  CHECK(file.find("# mine\ngravity=1\n") == 0 && file.find("loot=0") != std::string::npos && file.find("npc_size") == std::string::npos);
  std::string second = describe(s);
  CHECK(second != first && second != plain);
  run(500);
  CHECK(boxes == before); // once
  before_load();
  CHECK(describe(s) == second); // a save has the same settings
  at<uint8_t>(birth, QUEST_STAGE) = 40;
  run(100);
  CHECK(boxes == before);

  start(); // all off, and it shows what the file says
  run(20);
  CHECK(box[1] == "Gravity: on" && box[5] == "Names: off");
  click("Turn all off");
  CHECK(box[1] == "Gravity: off" && box[2] == "Weather: off");
  click("Turn all on"); click("Turn all off"); click("Start");
  CHECK(describe(s) == plain);

  start(); // closed without an answer
  run(20);
  box_menus[0] = 0;
  run(1000);
  CHECK(menu.state == MENU_IDLE && boxes == 1 && describe(s) == plain);

  start(); // back to the main menu while it's open
  run(20);
  CHECK(menu.state == MENU_WAIT);
  start();
  CHECK(menu.state == MENU_IDLE);
  run(20);
  CHECK(boxes == 1 && menu.state == MENU_WAIT);
  box_menus[0] = 0;
  before_load(); // or a save
  CHECK(menu.state == MENU_IDLE);

  start(); // skip_intro waits for the menu
  stages.clear();
  st.cfg.skip_intro = 1;
  run(20);
  at<uint8_t>(birth, QUEST_STAGE) = 10;
  run(600);
  CHECK(stages.empty());
  click("Start");
  st.cfg.skip_intro = 1;
  run(600);
  CHECK(stages.size() == 1 && stages[0].second == 100);

  box_works = false; // the game says no
  start();
  run(100);
  CHECK(boxes == 1 && menu.state == MENU_IDLE);
  box_works = true;
  write_file(ARB_INI, "new_game_menu=0\n", CREATE_ALWAYS);
  start();
  run(100);
  CHECK(boxes == 0);
  write_file(ARB_INI, "enabled=0\n", CREATE_ALWAYS);
  start();
  run(100);
  CHECK(boxes == 0 && describe(s) == plain);
  write_file(ARB_INI, "loot=1\n", CREATE_ALWAYS); // can't write: counts until a save is loaded
  start();
  run(20);
  HANDLE locked = CreateFileA(ARB_INI, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
  click("Weather"); click("Start");
  CHECK(!st.cfg.weather && read_file(ARB_INI) == "loot=1\n");
  CloseHandle(locked);
  addr.box = 0x10; // unknown exe
  start();
  run(100);
  CHECK(menu.state == MENU_IDLE);
}

int main() {
  test_core();
  test_files();
  test_few_lines();
  test_mixed_voices();
  test_sky();
  test_tags();
  test_choices();
  test_dump();
  test_child_clothes();
  test_forms();
  test_reload();
  test_reload_files();
  test_running();
  test_scenes();
  test_rescue();
  test_play();
  test_menu();
  printf("%d checks, %d failed\n", checks, failed);
  return failed != 0;
}
