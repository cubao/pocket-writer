#pragma once

#include <optional>

#include "storage.h"

namespace writer {
enum class Page { Editor, Files, Menu, New, Rename, Trash, Suspended };
enum class Action { None, Keyboard, Sync, Sleep, Refresh };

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
  const char* layout() const;
  void configure(std::string_view scheme, std::string_view layout);
  std::string remap(char ascii) const;

  static constexpr uint32_t kIdleSave = 2000;
  static constexpr uint32_t kContinuousSave = 15000;
  static constexpr const char* kMenu[] = {"返回",     "保存文稿",   "文稿列表", "新建文稿",
                                          "蓝牙键盘", "Wi-Fi 同步", "全屏刷新", "保存并休眠"};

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
  size_t index_ = 0, menu_ = 0, layout_ = 0;
  std::string name_, version_, notice_, pending_, lastTrash_;
  Format style_;
  size_t saved_ = 0, resumeCursor_ = 0;
  uint32_t lastKey_ = 0, lastSave_ = 0;
  bool english_ = false, resumeEditor_ = false, saveFailed_ = false;
  bool numbers_ = true, expand_ = true;
};
}  // namespace writer
