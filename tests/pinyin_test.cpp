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
                           {"houxuanci", "候选词"},
                           {"xieziji", "写字机"},
                           {"lanyajianpan", "蓝牙键盘"},
                           {"wenbenbianjiqi", "文本编辑器"},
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
  ASSERT_EQ(engine.Lookup("xxziji").front().text, "写字机");
  ASSERT_EQ(engine.Lookup("ljyajmpj").front().text, "蓝牙键盘");
  ASSERT_EQ(engine.Lookup("jmpjbuju").front().text, "键盘布局");
}

TEST(pinyin, ninth_bit_of_first_character_rank_is_preserved) {
  Engine engine;
  const auto choices = engine.Lookup("xigu");
  // 矽 in the xi block has an ordinal above 255. Its high bit shares
  // storage with 谷 without changing the reading of that second glyph.
  ASSERT(std::any_of(choices.begin(), choices.end(),
                     [](const auto& c) { return c.text == "矽谷" && c.consumed == 4; }));
}

TEST(pinyin, ambiguous_splits_respect_forced_boundaries_and_session_preferences) {
  Engine engine;
  Engine::Preedit split;
  const auto words = engine.Lookup("mingan", &split);
  ASSERT_EQ(split.boundaries, std::vector<int>({0, 3, 6}));
  ASSERT_EQ(split.boundaries, engine.Split("mingan").boundaries);
  ASSERT(words.size() >= 2);
  ASSERT_EQ(words[0].text, "敏感");
  ASSERT_EQ(words[1].text, "明暗");
  ASSERT_EQ(engine.Lookup("ming'an").front().text, "明暗");
  ASSERT_EQ(engine.Lookup("minganxing").front().text, "敏感性");
  auto options = engine.Lookup("fangan");
  ASSERT(options.size() >= 2);
  ASSERT_EQ(options[0].text, "方案");
  ASSERT_EQ(options[1].text, "反感");
  engine.LearnWord("fangan", options[1].text);
  ASSERT_EQ(engine.Lookup("fangan").front().text, "反感");
  ASSERT_EQ(engine.Lookup("fang'an").front().text, "方案");
  ASSERT_EQ(engine.Lookup("fan'gan").front().text, "反感");
}

TEST(pinyin, sentence_alternatives_are_distinct_and_preserve_pending_keys) {
  Engine engine;
  auto words = engine.Lookup("wozaixiezuoz");
  ASSERT(words.size() >= 3);
  ASSERT_EQ(words.front().text, "我在写作");
  ASSERT_EQ(words.front().consumed, 11);
  ASSERT_EQ(words[1].consumed, 11);
  for (size_t i = 0; i < words.size(); ++i) {
    ASSERT(words[i].consumed > 0 && words[i].consumed <= 11);
    for (size_t j = 0; j < i; ++j) ASSERT(words[i].text != words[j].text);
  }
  ASSERT(engine.setScheme("ziranma"));
  auto doubleWords = engine.Lookup("nihkuijxs");
  ASSERT_EQ(doubleWords.front().text, "你好世界");
  ASSERT_EQ(doubleWords.front().consumed, 8);
}

TEST(pinyin, compact_collocations_rank_both_sides_of_a_word_boundary) {
  Engine engine;
  for (auto [key, expected] : {std::pair{"baifenshu", "百分数"},
                               {"beidaxiyang", "北大西洋"},
                               {"fujiafei", "附加费"},
                               {"gongzhengshu", "公证书"}}) {
    auto choices = engine.Lookup(key);
    ASSERT(!choices.empty());
    ASSERT_EQ(choices.front().text, expected);
    ASSERT_EQ(choices.front().consumed, int(std::string_view(key).size()));
  }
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
  ASSERT(!engine.Lookup("y;").empty());
  ASSERT(engine.Lookup("y{").empty());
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
