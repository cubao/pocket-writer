#include "fixtures.h"
#include "test_framework.h"

using namespace writer;

TEST(storage, names_and_limits) {
  for (auto name : {"中文笔记.txt", "A long name (2).md", "draft.TXT", "1_2-3.MD"}) ASSERT(validName(name));
  for (auto name : {"",
                    "a",
                    ".txt",
                    "a.",
                    "a .txt",
                    "../a.txt",
                    ".git",
                    "a.md.pw-new",
                    "a.md.pw-trash",
                    "notes/a.txt",
                    "A\\b.md",
                    "CON.txt",
                    "LPT1.MD",
                    ".env.txt",
                    "a*.txt",
                    "a\tb.txt",
                    "a\nb.md",
                    "带😀.md",
                    "\xc0\x80.txt",
                    "ABC~1.TXT"})
    ASSERT(!validName(name));
  ASSERT(!validName(std::string(kMaxName, 'a') + ".txt"));
  ASSERT(!validName(std::string_view("bad\0.txt", 8)));
  ASSERT_EQ(validate(std::string(szvim::Editor::kMaxText, 'x')), Error::Ok);
  ASSERT_EQ(validate(std::string(szvim::Editor::kMaxText + 1, 'x')), Error::TooLarge);
  ASSERT_EQ(validate(std::string(kMaxBytes + 1, 'x')), Error::TooLarge);
  ASSERT_EQ(validate(std::string_view("x\0y", 3)), Error::InvalidText);
  for (auto s : {"a\rb", "a\r", "\xc0\x80", "\x01", "\r\n\n"}) ASSERT_EQ(validate(s), Error::InvalidText);
  for (auto s : {"", "\xef\xbb\xbf", "中文\tEnglish\n", "a\r\nb\r\n", "\xef\xbb\xbf中文\r\n𠮷", "no EOL"}) {
    Format style;
    ASSERT_EQ(validate(s, &style), Error::Ok);
    Buffer buffer;
    ASSERT_EQ(pack(unpack(s, style), style, buffer), Error::Ok);
    ASSERT_EQ(buffer.view(), s);
  }
  ASSERT_EQ(digest(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(storage, replace_only_matching_version) {
  test::Fixture f;
  auto& d = f.docs;
  ASSERT_EQ(d.put("新稿.txt", "第一稿", ""), Error::Ok);
  ASSERT_EQ(d.put("新稿.txt", "第二稿", ""), Error::Conflict);
  ASSERT_EQ(d.put("新稿.TXT", "第二稿", ""), Error::Conflict);
  ASSERT_EQ(d.put("新稿.txt", "第二稿", digest("第一稿")), Error::Ok);
  ASSERT_EQ(d.put("新稿.txt", "旧版本", digest("第一稿")), Error::Conflict);
  ASSERT_EQ(d.put("新稿.txt", "\x01", digest("第二稿")), Error::InvalidText);
  ASSERT_EQ(f.tmp.get("新稿.txt"), "第二稿");
  ASSERT(!f.files.exists("新稿.txt.pw-old"));
  ASSERT(!f.files.exists("新稿.txt.pw-new"));
  Buffer bytes;
  ASSERT_EQ(d.get("../新稿.txt", bytes), Error::InvalidName);
  ASSERT_EQ(d.get("no-such.md", bytes), Error::NotFound);
  ASSERT_EQ(d.put("empty.md", "", ""), Error::Ok);
  ASSERT_EQ(d.get("empty.md", bytes), Error::Ok);
  ASSERT_EQ(bytes.view(), "");
}

TEST(storage, fail_writes_and_recover_interrupted_rename) {
  test::Fixture f;
  std::vector<FileInfo> list;
  f.tmp.put("a.txt", "original");
  for (int i = 0; i < 4; ++i) {
    f.files.failWrite = (i == 0);
    f.files.truncate = (i == 1);
    f.files.failPublish = (i >= 2);
    f.files.failRestore = (i == 3);
    ASSERT_EQ(f.docs.put("a.txt", "changed", digest("original")), Error::Io);
    if (i == 3) ASSERT_EQ(f.tmp.get("a.txt.pw-old"), "original");
    f.files.failRestore = false;
    ASSERT_EQ(f.docs.list(list), Error::Ok);
    ASSERT_EQ(list.size(), 1u);
    ASSERT_EQ(f.tmp.get("a.txt"), "original");
    ASSERT(!f.files.exists("a.txt.pw-old"));
    ASSERT(!f.files.exists("a.txt.pw-new"));
  }
  f.files.failPublish = false;
  f.files.failCleanup = true;
  ASSERT_EQ(f.docs.put("a.txt", "done", digest("original")), Error::Ok);
  ASSERT_EQ(f.tmp.get("a.txt.pw-old"), "original");
  f.files.failCleanup = false;
  ASSERT_EQ(f.docs.list(list), Error::Ok);
  ASSERT_EQ(f.tmp.get("a.txt"), "done");
  ASSERT(!f.files.exists("a.txt.pw-old"));
}

TEST(storage, rename_trash_restore) {
  test::Fixture f;
  f.tmp.put("only.txt", "1");
  f.tmp.put("cover.png", "2");
  f.tmp.put("new.txt.pw-new", "partial");
  f.tmp.put("old.txt.pw-old", "restore me");
  f.tmp.put("old.txt.pw-new", "also partial");
  std::vector<FileInfo> list;
  ASSERT_EQ(f.docs.list(list), Error::Ok);
  ASSERT_EQ(list.size(), 2u);
  ASSERT_EQ(list.front().name, "old.txt");
  ASSERT_EQ(f.tmp.get("old.txt"), "restore me");
  ASSERT(!f.files.exists("new.txt"));
  ASSERT_EQ(f.docs.rename("only.txt", "old.txt"), Error::Conflict);
  ASSERT_EQ(f.docs.rename("only.txt", "two.md"), Error::Ok);
  ASSERT_EQ(f.docs.trash("two.md"), Error::Ok);
  ASSERT(!f.files.exists("two.md"));
  ASSERT_EQ(f.tmp.get("two.md.pw-trash"), "1");
  ASSERT_EQ(f.docs.restore("two.md"), Error::Ok);
  ASSERT_EQ(f.tmp.get("two.md"), "1");
  ASSERT_EQ(f.docs.restore("../../one.md"), Error::InvalidName);
}

TEST(storage, bounded_directory_and_no_symlink_access) {
  test::Fixture f;
  test::Temp elsewhere;
  elsewhere.put("private.txt", "private");
  std::filesystem::create_symlink(elsewhere.path / "private.txt", f.tmp.path / "link.txt");
  Buffer bytes;
  ASSERT_EQ(f.docs.get("link.txt", bytes), Error::Io);
  ASSERT_EQ(f.docs.put("link.txt", "new", ""), Error::Conflict);
  ASSERT_EQ(elsewhere.get("private.txt"), "private");
  for (size_t i = 0; i < kMaxFiles; ++i) f.tmp.put(std::to_string(i) + ".md", "");
  ASSERT_EQ(f.docs.put("excess.md", "extra", ""), Error::Full);
  ASSERT_EQ(f.docs.rename("0.md", "ok.md"), Error::Ok);
  std::vector<FileInfo> list;
  ASSERT_EQ(f.docs.list(list), Error::Ok);
  ASSERT_EQ(list.size(), kMaxFiles);
  f.tmp.put("extra.md", "");
  ASSERT_EQ(f.docs.list(list), Error::Full);
}

TEST(storage, streamed_boundary_and_corrupt_readback) {
  struct Corrupt : writer::HostFiles {
    using HostFiles::HostFiles;
    size_t largest = 0;
    bool inject = false;
    Error stream(const std::string& name, const Receiver& receiver) override {
      size_t index = 0;
      return HostFiles::stream(name, [&](size_t total, std::string_view part) {
        largest = std::max(largest, part.size());
        if (inject && name == "large.md.pw-new" && index++ == 2) {
          std::string altered(part);
          altered[0] = 'z';
          return receiver(total, altered);
        }
        return receiver(total, part);
      });
    }
  };
  test::Temp tmp;
  Corrupt storage(tmp.path);
  Documents docs(storage);
  std::string original(511, 'a');
  original += "汉字";
  original += std::string(4000, 'b');
  tmp.put("large.md", original);
  std::string hash;
  ASSERT_EQ(storage.version("large.md", hash), Error::Ok);
  ASSERT_EQ(hash, digest(original));
  Buffer encoded;
  ASSERT_EQ(encoded.allocate(kMaxBytes), Error::Ok);
  auto* reserved = encoded.data.get();
  szvim::Text maximum(szvim::Editor::kMaxText, U'𠮷');
  ASSERT_EQ(pack(maximum, {true, false}, encoded), Error::Ok);
  ASSERT_EQ(encoded.size, kMaxBytes);
  storage.inject = true;
  ASSERT_EQ(docs.put("large.md", encoded.view(), hash), Error::Io);
  ASSERT_EQ(tmp.get("large.md"), original);
  storage.inject = false;
  ASSERT_EQ(docs.put("large.md", encoded.view(), hash), Error::Ok);
  ASSERT_EQ(tmp.get("large.md"), encoded.view());
  ASSERT_EQ(storage.largest, 512u);
  ASSERT_EQ(pack(U"short", {}, encoded), Error::Ok);
  ASSERT_EQ(encoded.data.get(), reserved);
  ASSERT_EQ(encoded.view(), "short");
}

TEST(storage, file_moves_preserve_source_and_reuse_the_workspace_buffer) {
  test::Fixture f;
  Buffer scratch;
  ASSERT_EQ(scratch.allocate(kMaxBytes), Error::Ok);
  auto* reserved = scratch.data.get();
  const std::string body = "\xef\xbb\xbf第一行\r\n第二行\r\n";
  f.tmp.put("original.txt", body);
  f.files.truncate = true;
  ASSERT_EQ(f.docs.rename("original.txt", "copy.md", &scratch), Error::Io);
  ASSERT_EQ(f.tmp.get("original.txt"), body);
  ASSERT(!f.files.exists("copy.md"));
  ASSERT_EQ(f.docs.trash("original.txt", &scratch), Error::Io);
  ASSERT_EQ(f.tmp.get("original.txt"), body);
  ASSERT(!f.files.exists("original.txt.pw-trash"));
  f.files.truncate = false;
  ASSERT_EQ(f.docs.trash("original.txt", &scratch), Error::Ok);
  ASSERT_EQ(f.docs.restore("original.txt", &scratch), Error::Ok);
  ASSERT_EQ(f.docs.rename("original.txt", "copy.md", &scratch), Error::Ok);
  ASSERT_EQ(f.tmp.get("copy.md"), body);
  ASSERT(scratch.data.get() == reserved);
}
