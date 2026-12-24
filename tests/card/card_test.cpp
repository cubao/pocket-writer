#include <SDCardManager.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <unordered_map>

#include "sd_files.h"
#include "test_framework.h"
#include "workspace.h"

CardManager SdMan;

namespace writer::panel {
void finish() {
}
}  // namespace writer::panel

namespace {
using namespace writer;
// The interface cannot open a disk or device. Only non-zero sectors of a
// virtual 4 GiB volume are kept in this process's memory.
class RamCard final : public FsBlockDeviceInterface {
  using Sector = std::array<uint8_t, 512>;
  std::unordered_map<Sector_t, Sector> sectors_;

 public:
  bool rejectWrites = false;
  std::function<void()> afterWrite;
  bool isBusy() override { return false; }
  bool syncDevice() override { return true; }
  Sector_t sectorCount() override { return 8u * 1024 * 1024; }
  bool readSector(Sector_t sector, uint8_t* out) override {
    if (sector >= sectorCount()) return false;
    auto it = sectors_.find(sector);
    if (it == sectors_.end())
      std::memset(out, 0, 512);
    else
      std::memcpy(out, it->second.data(), 512);
    return true;
  }
  bool writeSector(Sector_t sector, const uint8_t* in) override {
    if (rejectWrites || sector >= sectorCount()) return false;
    if (std::all_of(in, in + 512, [](uint8_t b) { return !b; }))
      sectors_.erase(sector);
    else
      std::memcpy(sectors_[sector].data(), in, 512);
    if (afterWrite) afterWrite();
    return true;
  }
  bool readSectors(Sector_t sector, uint8_t* out, size_t n) override {
    for (size_t i = 0; i < n; ++i)
      if (!readSector(sector + i, out + i * 512)) return false;
    return true;
  }
  bool writeSectors(Sector_t sector, const uint8_t* in, size_t n) override {
    for (size_t i = 0; i < n; ++i)
      if (!writeSector(sector + i, in + i * 512)) return false;
    return true;
  }
};

template <class Formatter>
void exercise(int type) {
  RamCard card;
  uint8_t sector[512]{};
  ASSERT(Formatter().format(&card, sector));
  SdMan.mounted = SdMan.vol.begin(&card);
  ASSERT(SdMan.mounted);
  ASSERT_EQ(SdMan.vol.fatType(), type);
  SdFiles files;
  ASSERT(files.begin());
  Documents docs(files);
  Workspace editor(docs);
  editor.start();
  ASSERT_EQ(editor.name(), "draft.txt");
  for (auto key : {"i", "n", "i", "h", "a", "o", " ", "Escape", ":", "w", "Enter"}) editor.key(key, 1);
  ASSERT(!editor.dirty());
  Buffer data;
  ASSERT_EQ(docs.get("draft.txt", data), Error::Ok);
  ASSERT_EQ(data.view(), "你好");
  ASSERT_EQ(docs.rename("draft.txt", "早安，世界.md"), Error::Ok);
  ASSERT_EQ(docs.trash("早安，世界.md"), Error::Ok);
  ASSERT_EQ(docs.restore("早安，世界.md"), Error::Ok);
  const auto body = szvim::Encode(szvim::Text(6144, U'𠮷'), false, true);
  ASSERT_EQ(docs.put("早安，世界.md", body, digest("你好")), Error::Ok);
  ASSERT_EQ(docs.put("早安，世界.md", "conflict", digest("你好")), Error::Conflict);
  ASSERT_EQ(docs.put("dAy.txt", "mixed", ""), Error::Ok);
  ASSERT_EQ(docs.put("DAY.txt", "", ""), Error::Conflict);
  ASSERT(files.create(std::string(150, 'x') + ".txt", "unrelated"));
  ASSERT(files.move("早安，世界.md", "早安，世界.md.pw-old"));
  ASSERT(files.create("早安，世界.md.pw-new", "incomplete"));
  SdMan.vol.end();
  SdMan.mounted = SdMan.vol.begin(&card);
  ASSERT(files.begin());
  std::vector<FileInfo> entries;
  ASSERT_EQ(docs.list(entries), Error::Ok);
  ASSERT_EQ(entries.size(), 2u);
  ASSERT_EQ(entries.front().name, "dAy.txt");
  ASSERT_EQ(entries.back().name, "早安，世界.md");
  ASSERT_EQ(docs.get("早安，世界.md", data), Error::Ok);
  ASSERT_EQ(data.view(), body);
  ASSERT(!files.exists("早安，世界.md.pw-new"));
  ASSERT(!files.exists("早安，世界.md.pw-old"));
  // Refuse writes below the filesystem and then drop the cache, as with a
  // card that went read-only. The last committed bytes must still mount.
  card.rejectWrites = true;
  ASSERT(docs.put("早安，世界.md", "short", digest(body)) != Error::Ok);
  SdMan.vol.end();
  card.rejectWrites = false;
  SdMan.mounted = SdMan.vol.begin(&card);
  ASSERT(files.begin());
  ASSERT_EQ(docs.get("早安，世界.md", data), Error::Ok);
  ASSERT_EQ(data.view(), body);
  SdMan.vol.end();
  SdMan.mounted = false;
}
}  // namespace

TEST(card, real_fat32) {
  exercise<FatFormatter>(32);
}
TEST(card, real_exfat) {
  exercise<ExFatFormatter>(64);
}

namespace {
// Keep each prefix of the actual sector-write stream, dropping all SdFat
// caches between attempts. This models loss of power between sector writes,
// not physical torn sectors, controller reordering or a failing flash chip.
template <class Formatter>
size_t cutPoints(int type, size_t pad, const std::string& name, const std::string& old,
                 const std::string& next, bool creating = false) {
  RamCard card;
  uint8_t sector[512]{};
  ASSERT(Formatter().format(&card, sector));
  SdFiles files;
  Documents docs(files);
  auto mount = [&](RamCard& image) {
    SdMan.mounted = SdMan.vol.begin(&image);
    ASSERT(files.begin());
  };
  mount(card);
  for (size_t i = 0; i < pad; ++i) ASSERT(files.create(std::to_string(i) + ".md", "padding"));
  if (!creating) ASSERT_EQ(docs.put(name, old, {}), Error::Ok);
  std::vector<RamCard> states{card};
  card.afterWrite = [&]() {
    states.push_back(card);
    states.back().afterWrite = {};
  };
  ASSERT_EQ(docs.put(name, next, creating ? "" : digest(old)), Error::Ok);
  card.afterWrite = {};
  SdMan.vol.end();
  size_t failures = 0;
  for (size_t i = 0; i < states.size(); ++i) {
    auto& snapshot = states[i];
    mount(snapshot);
    std::vector<FileInfo> entries;
    Buffer data;
    auto l = docs.list(entries);
    auto e = docs.get(name, data);
    bool absent = creating && e == Error::NotFound && i + 1 != states.size();
    bool complete = e == Error::Ok && (data.view() == next || (!creating && data.view() == old));
    bool ok = l == Error::Ok && entries.size() == pad + !absent && (absent || complete);
    if (i + 1 == states.size()) ok &= data.view() == next;
    // Detect dangling directory entries. Reuse free clusters then save a new
    // revision over the recovered document and mount that image once more.
    auto base = absent ? std::string() : digest(data.view());
    const std::string other(4500, 'Z');
    if (ok)
      ok = docs.put("check.txt", other, {}) == Error::Ok && docs.put(name, "继续写作", base) == Error::Ok;
    SdMan.vol.end();
    if (ok) {
      mount(snapshot);
      ok = docs.get(name, data) == Error::Ok && data.view() == "继续写作" &&
           docs.get("check.txt", data) == Error::Ok && data.view() == other;
      SdMan.vol.end();
    }
    if (!ok) {
      std::fprintf(stderr, "FAT%d pad %zu %s (%zu -> %zu) cut %zu/%zu list %d entries %zu read %d size %zu\n",
                   type, pad, name.c_str(), old.size(), next.size(), i, states.size() - 1, int(l),
                   entries.size(), int(e), data.size);
      ++failures;
    }
  }
  SdMan.mounted = false;
  ASSERT_EQ(failures, 0u);
  return states.size();
}

template <class Formatter>
void exerciseRecovery(int type) {
  const std::string old = "旧稿" + std::string(1800, 'a');
  const std::string next = "新版" + std::string(2300, 'b');
  const auto large = szvim::Encode(szvim::Text(6144, U'𠮷'), false, true);
  auto run = cutPoints<Formatter>;
  size_t cuts = run(type, 0, "测试长文件名.md", old, next, false);
  cuts += run(type, 0, "draft.txt", old, "", false);
  cuts += run(type, 0, "new.txt", "", next, true);
  cuts += run(type, 0, "empty.txt", "", next, false);
  cuts += run(type, 0, "book.md", old, large, false);
  cuts += run(type, 0, "book.md", large, next, false);
  // Exercise both sides of 512-byte directory boundaries.
  for (size_t pad = 0; pad < 16; ++pad) {
    cuts += run(type, pad, std::string(76, 'a') + ".txt", old, next, false);
  }
  std::fprintf(stderr, "%s: %zu sector boundaries recovered and re-saved\n", type == 32 ? "FAT32" : "exFAT",
               cuts);
}
}  // namespace

TEST(card, cut_points_fat32) {
  exerciseRecovery<FatFormatter>(32);
}
TEST(card, cut_points_exfat) {
  exerciseRecovery<ExFatFormatter>(64);
}

namespace {
template <class Formatter>
void exerciseMoves() {
  const std::string name = std::string(76, 'x') + ".txt";
  const std::string renamed = "渡船上的笔记.md";
  const std::string bin = name + ".pw-trash";
  const std::string body = "原文" + std::string(5100, 'b');
  size_t cuts = 0;
  for (int operation : {0, 1, 2}) {
    RamCard card;
    uint8_t sector[512]{};
    ASSERT(Formatter().format(&card, sector));
    SdFiles files;
    Documents docs(files);
    auto mount = [&](RamCard& image) {
      SdMan.mounted = SdMan.vol.begin(&image);
      ASSERT(files.begin());
    };
    mount(card);
    const auto& from = operation == 2 ? bin : name;
    const auto& to = operation == 0 ? renamed : (operation == 1 ? bin : name);
    ASSERT(files.create(from, body));
    std::vector<RamCard> states{card};
    card.afterWrite = [&]() {
      states.push_back(card);
      states.back().afterWrite = {};
    };
    const auto result = operation == 0 ? docs.rename(name, renamed)
                                       : (operation == 1 ? docs.trash(name) : docs.restore(name));
    ASSERT_EQ(result, Error::Ok);
    card.afterWrite = {};
    SdMan.vol.end();
    cuts += states.size();
    for (auto& state : states) {
      mount(state);
      std::vector<FileInfo> entries;
      ASSERT_EQ(docs.list(entries), Error::Ok);
      ASSERT(!files.exists(to + ".pw-add"));
      ASSERT(files.exists(from) || files.exists(to));
      if (&state == &states.back()) ASSERT(!files.exists(from) && files.exists(to));
      // If the cut left both names, removing the old entry and allocating
      // another file must leave the destination bytes intact.
      if (files.exists(from) && files.exists(to)) ASSERT(files.remove(from));
      ASSERT_EQ(docs.put("more.txt", std::string(5600, 'z'), {}), Error::Ok);
      SdMan.vol.end();
      mount(state);
      Buffer data;
      ASSERT_EQ(files.read(files.exists(to) ? to : from, data), Error::Ok);
      ASSERT_EQ(data.view(), body);
      SdMan.vol.end();
      SdMan.mounted = false;
    }
  }
  std::fprintf(stderr, "%zu rename/trash/restore boundaries recovered\n", cuts);
}
}  // namespace

TEST(card, independent_fat32_moves) {
  exerciseMoves<FatFormatter>();
}
TEST(card, independent_exfat_moves) {
  exerciseMoves<ExFatFormatter>();
}
