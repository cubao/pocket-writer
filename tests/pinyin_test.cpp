#include <algorithm>
#include <cstdint>

#include "editor.h"
#include "test_framework.h"

using namespace szvim;

TEST(pinyin, phrases_and_prefixes) {
  Engine engine;
  for (auto [key, word] : {std::pair{"nihao", "你好"},
                           {"shijie", "世界"},
                           {"zhongwen", "中文"},
                           {"pinyin", "拼音"},
                           {"shurufa", "输入法"},
                           {"xi'an", "西安"},
                           {"nihaoshijie", "你好世界"},
                           {"jintian", "今天"},
                           {"xiezuo", "写作"}}) {
    auto candidates = engine.Lookup(key);
    if (candidates.empty() || candidates.front().text != word) {
      throw std::runtime_error(std::string(key) + " => " +
                               (candidates.empty() ? "-" : candidates.front().text));
    }
    ASSERT_EQ(candidates.front().consumed, static_cast<int>(std::string_view(key).size()));
  }
  auto prefix = engine.Lookup("nihaoz");
  ASSERT(!prefix.empty());
  ASSERT_EQ(prefix.front().text, "你好");
  ASSERT_EQ(prefix.front().consumed, 5);
  ASSERT(engine.Lookup(std::string(Engine::kMaxInput + 1, 'a')).empty());
  ASSERT(engine.Lookup("shi").size() <= Engine::kCandidates);
}

TEST(pinyin, wanxiang_words_and_spelling_aliases) {
  Engine engine;
  for (auto [key, word] : {std::pair{"ciku", "词库"},
                           {"ziranma", "自然码"},
                           {"wanxiangpinyin", "万象拼音"},
                           {"luewei", "略微"},
                           {"lvewei", "略微"},
                           {"nue", "虐"}}) {
    auto candidates = engine.Lookup(key);
    ASSERT(!candidates.empty());
    ASSERT_EQ(candidates.front().text, word);
    ASSERT_EQ(candidates.front().consumed, int(std::string_view(key).size()));
  }
  for (char initial : std::string_view("jqxy")) {
    auto u = engine.Lookup(std::string{initial, 'u'});
    auto v = engine.Lookup(std::string{initial, 'v'});
    ASSERT(!u.empty() && !v.empty());
    ASSERT_EQ(u.front().text, v.front().text);
  }
  engine.LearnWord("luewei", "略为");
  auto learned = engine.Lookup("lveweix");
  ASSERT_EQ(learned.front().text, "略为");
  ASSERT_EQ(learned.front().consumed, 6);
  ASSERT_EQ(engine.Lookup("lu'e").front().text, "卤鹅");
  ASSERT(engine.setScheme("ziranma"));
  ASSERT_EQ(engine.learned(), 0u);
  ASSERT_EQ(engine.Lookup("zirjma").front().text, "自然码");
  ASSERT_EQ(engine.Lookup("wjxdpnyn").front().text, "万象拼音");
  ASSERT_EQ(engine.Lookup("uurufa").front().text, "输入法");
}

TEST(pinyin, double_schemes) {
  Engine engine;
  for (auto name :
       {"xiaohe", "ziranma", "microsoft", "sogou", "smartabc", "jiajia", "ziguang", "guobiao", "shoudao"}) {
    ASSERT(engine.setScheme(name));
    ASSERT_EQ(std::string_view(engine.scheme()), name);
  }
  ASSERT(engine.setScheme("xiaohe"));
  ASSERT_EQ(engine.Lookup("nihc").front().text, "你好");
  ASSERT(engine.setScheme("ziranma"));
  ASSERT_EQ(engine.Lookup("nihk").front().text, "你好");
  ASSERT(engine.setScheme("microsoft"));
  ASSERT(engine.CanTypeSemicolon("y", 1));
  ASSERT(!engine.setScheme("unknown"));
  ASSERT(engine.setScheme("full"));
  ASSERT(!engine.CanTypeSemicolon("y", 1));
}

TEST(pinyin, utf8_validation) {
  for (auto s : {"\xc0\x80", "\x80", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe4\xb8"}) {
    ASSERT(!VisitUtf8(s, [](char32_t) { return true; }));
  }
  ASSERT_EQ(Decode(Encode(U"Text 简体字\t𠮷\n")), U"Text 简体字\t𠮷\n");
}
