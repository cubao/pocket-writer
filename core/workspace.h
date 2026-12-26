#pragma once

#include <optional>

#include "storage.h"

namespace writer {
enum class Page { Editor, Files, Menu, Layout, Pinyin, New, Rename, Trash, Suspended };
enum class Action { None, Keyboard, Sync, Sleep, Refresh };

struct MenuItem {
  enum Command { Back, Save, Files, New, Keyboard, Sync, Layout, Pinyin, Refresh, Sleep } command;
  const char* label;
};

struct KeyLayout {
  const char* id;
  const char* chars;
  const char* label() const;
  char map(char ascii) const { return ascii >= 32 && ascii <= 126 ? chars[ascii - 32] : 0; }
  std::string keycaps(std::string_view logical) const;
};

struct PinyinScheme {
  const char* id;
  const char* label;
  const char* example;  // 你好, in logical keys
};

class Workspace {
 public:
  explicit Workspace(Documents& docs) : docs_(docs) {}
  Workspace(const Workspace&) = delete;
  Workspace& operator=(const Workspace&) = delete;
  void start(const std::string& preferred = {}, size_t cursor = 0);
  void key(const std::string& key, uint32_t now);
  bool tick(uint32_t now);
  void request(Action action);
  Action takeAction();
  void resume();

  Page page() const { return page_; }
  bool dirty() const { return editor_ && editor_->revision() != saved_; }
  bool saveFailed() const { return saveFailed_ && dirty(); }
  const std::string& name() const { return name_; }
  size_t cursor() const { return editor_ ? editor_->cursor() : resumeCursor_; }
  const std::string& notice() const { return notice_; }
  void notify(std::string message) { notice_ = std::move(message); }
  const szvim::Editor* editor() const { return editor_ ? &*editor_ : nullptr; }
  const szvim::Editor* prompt() const { return prompt_ ? &*prompt_ : nullptr; }
  const std::vector<FileInfo>& files() const { return files_; }
  size_t selected() const { return index_; }
  size_t menuIndex() const { return menu_; }
  const char* scheme() const { return engine_.scheme(); }
  const PinyinScheme& pinyin() const { return kSchemes[schemeIndex()]; }
  const KeyLayout& keyLayout() const { return kLayouts[layout_]; }
  const char* layout() const { return keyLayout().id; }
  const char* layoutLabel() const { return keyLayout().label(); }
  size_t choiceIndex() const { return choice_; }
  void configure(std::string_view scheme, std::string_view layout);
  std::string remap(char ascii) const;

  static constexpr uint32_t kIdleSave = 2000;
  static constexpr uint32_t kContinuousSave = 15000;
  static constexpr const char* kDefaultLayout = "dvorak4tzx";
  static constexpr MenuItem kMenu[] = {{MenuItem::Back, "返回"},         {MenuItem::Save, "保存文稿"},
                                       {MenuItem::Files, "文稿列表"},    {MenuItem::New, "新建文稿"},
                                       {MenuItem::Keyboard, "蓝牙键盘"}, {MenuItem::Sync, "Wi-Fi 同步"},
                                       {MenuItem::Layout, "键盘布局"},   {MenuItem::Pinyin, "拼音方案"},
                                       {MenuItem::Refresh, "全屏刷新"},  {MenuItem::Sleep, "保存并休眠"}};
  static constexpr PinyinScheme kSchemes[] = {
      {"full", "全拼", "nihao"},      {"ziranma", "自然码", "nihk"}, {"xiaohe", "小鹤", "nihc"},
      {"microsoft", "微软", "nihk"},  {"sogou", "搜狗", "nihk"},     {"smartabc", "智能 ABC", "nihk"},
      {"jiajia", "拼音加加", "nihd"}, {"ziguang", "紫光", "nihq"},   {"guobiao", "国标", "nihc"},
      {"shoudao", "首道", "nihd"}};
  static constexpr KeyLayout kLayouts[] = {
#include "../assets/layouts.inc"
  };

 private:
  bool report(Error error);
  bool open(const std::string& name, size_t initialCursor = 0);
  bool save(const std::string& target = {});
  bool leaveEditor();
  void browse(bool discard = false);
  void select(const std::string& name);
  void beginPrompt(Page mode);
  void promptKey(const std::string& key);
  void filesKey(const std::string& key);
  void menuKey(const std::string& key);
  void choiceKey(const std::string& key);
  size_t schemeIndex() const;
  void selectScheme(std::string_view id);
  void command(std::string cmd);
  void cycle(bool forward);
  bool setLayout(std::string_view value);
  void stash();
  void install(szvim::Text text, const std::string& name, std::string version, Format style, size_t at);

  Documents& docs_;
  Buffer io_;
  szvim::Text spare_;
  szvim::Engine engine_;
  std::optional<szvim::Editor> editor_, prompt_;
  Page page_ = Page::Files;
  Page previous_ = Page::Files;
  Action action_ = Action::None;
  std::vector<FileInfo> files_;
  size_t index_ = 0, menu_ = 0, layout_ = 0, choice_ = 0;
  std::string name_, version_, notice_, pending_, lastTrash_;
  Format style_;
  size_t saved_ = 0, resumeCursor_ = 0;
  uint32_t lastKey_ = 0, lastSave_ = 0;
  bool english_ = false, resumeEditor_ = false, saveFailed_ = false;
  bool numbers_ = true, expand_ = true;
};
}  // namespace writer
