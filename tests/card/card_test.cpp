#include <SDCardManager.h>

#include <algorithm>
#include <array>
#include <cstring>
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
