#include "workspace.h"

#include <algorithm>
#include <iterator>

#include "layout.h"

namespace writer {
namespace {
std::string filename(std::string value) {
  if (!value.empty() && value.find('.') == std::string::npos) value += ".txt";
  return value;
}

bool up(const std::string& key) {
  return key == "ArrowUp" || key == "k";
}
bool down(const std::string& key) {
  return key == "ArrowDown" || key == "j";
}
}  // namespace

const char* KeyLayout::label() const {
  const std::string_view name(id);
  if (name == "qwerty") return "QWERTY";
  if (name == "dvorak") return "Dvorak";
  if (name == "dvorak4tzx") return "Dvorak (Mod)";
  if (name == "colemak") return "Colemak";
  return id;
}

std::string KeyLayout::keycaps(std::string_view logical) const {
  std::string caps;
  const std::string_view positions(chars);
  for (char ch : logical) {
    const auto pos = positions.find(ch);
    caps += pos == std::string_view::npos ? '?' : static_cast<char>(pos + 32);
  }
  return caps;
}

bool Workspace::setLayout(std::string_view value) {
  // Match shouzibilu's built-in names without allocating a copy of a long command.
  auto matches = [&value](std::string_view name) {
    return value.size() == name.size() &&
           std::equal(value.begin(), value.end(), name.begin(), [](char c, char lower) {
             return (c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c) == lower;
           });
  };
  if (matches("dvorak-mod") || matches("dvorak(mod)") || matches("dvorak (mod)") || matches("dvorak_mod") ||
      matches("dvorakmod") || matches("dvorak（mod）"))
    value = "dvorak4tzx";
  else if (matches("colmak"))
    value = "colemak";
  for (size_t i = 0; i < std::size(kLayouts); ++i) {
    if (!matches(kLayouts[i].id)) continue;
    layout_ = i;
    return true;
  }
  return false;
}

std::string Workspace::remap(char ascii) const {
  const char mapped = keyLayout().map(ascii);
  return mapped ? std::string(1, mapped) : std::string();
}

size_t Workspace::schemeIndex() const {
  const std::string_view active = scheme();
  for (size_t i = 0; i < std::size(kSchemes); ++i)
    if (active == kSchemes[i].id) return i;
  return 0;
}

void Workspace::configure(std::string_view scheme, std::string_view layout) {
  engine_.setScheme(scheme);
  if (!setLayout(layout)) setLayout(kDefaultLayout);
}

bool Workspace::report(Error error) {
  if (error == Error::Ok) return true;
  notice_ = explain(error);
  return false;
}

void Workspace::install(szvim::Text text, const std::string& name, std::string version, Format style,
                        size_t at) {
  editor_.emplace(std::move(text), english_, at);
  szvim::Options opts;
  opts.line_numbers = numbers_;
  opts.expand_tab = expand_;
  editor_->Configure(std::move(opts));
  // Never replace the editor while its Key() frame is active.
  editor_->SetFileCommandHandler([this](szvim::View cmd) { pending_ = szvim::Encode(cmd); });
  editor_->SetTabHandler([this](bool next) { pending_ = next ? ":next" : ":prev"; });
  name_ = name;
  version_ = std::move(version);
  style_ = style;
  saved_ = 0;
  saveFailed_ = false;
  page_ = Page::Editor;
  std::vector<FileInfo>().swap(files_);
  notice_.clear();
}

void Workspace::stash() {
  if (!editor_) return;
  resumeCursor_ = editor_->cursor();
  spare_ = std::move(*editor_).takeText();
  spare_.clear();
  editor_.reset();
}

bool Workspace::open(const std::string& name, size_t initialCursor) {
  if (!report(docs_.get(name, io_))) return false;
  Format format;
  if (!report(validate(io_.view(), &format))) return false;
  auto version = digest(io_.view());
  if (version.empty()) return report(Error::Io);
  const size_t at = name == name_ ? cursor() : initialCursor;
  stash();
  install(unpack(io_.view(), format, std::move(spare_)), name, std::move(version), format, at);
  return true;
}

void Workspace::start(const std::string& preferred, size_t cursor) {
  // Reserve the two document-sized blocks before starting the BLE stack.
  spare_.reserve(szvim::Editor::kMaxText);
  if (!report(io_.allocate(kMaxBytes))) return;
  if (!preferred.empty() && open(preferred, cursor)) return;
  if (!report(docs_.list(files_))) return;
  if (!files_.empty()) {
    open(files_[0].name);
    return;
  }
  if (report(docs_.put("draft.txt", "", {}))) open("draft.txt");
}

bool Workspace::save(const std::string& target) {
  if (!editor_) return false;
  bool copy = !target.empty() && target != name_;
  if (!copy && !dirty()) return true;
  const auto& dest = copy ? target : name_;
  if (!report(pack(editor_->text(), style_, io_))) {
    saveFailed_ = true;
    return false;
  }
  auto bytes = io_.view();
  auto version = digest(bytes);
  if (version.empty() || !report(docs_.put(dest, bytes, copy ? std::string_view() : version_))) {
    if (version.empty()) report(Error::Io);
    saveFailed_ = true;
    return false;
  }
  saved_ = editor_->revision();
  if (copy) name_ = dest;
  version_ = std::move(version);
  saveFailed_ = false;
  return true;
}

bool Workspace::leaveEditor() {
  if (!editor_) return true;
  if (!editor_->composition().raw.empty()) {
    notice_ =
        editor_->composition().literal() ? "请按 Enter 保留原文或按 Esc 取消" : "请先选词或按 Esc 取消拼音";
    return false;
  }
  if (!save()) return false;
  english_ = editor_->english();
  numbers_ = editor_->options().line_numbers;
  expand_ = editor_->options().expand_tab;
  return true;
}

void Workspace::select(const std::string& name) {
  index_ = 0;
  for (size_t i = 0; i < files_.size(); ++i)
    if (files_[i].name == name) index_ = i;
}

void Workspace::browse(bool discard) {
  if (!discard && !leaveEditor()) return;
  if (!report(docs_.list(files_))) {
    files_.clear();
    index_ = 0;
    return;
  }
  stash();
  prompt_.reset();
  page_ = Page::Files;
  select(name_);
}

void Workspace::cycle(bool forward) {
  if (!leaveEditor()) return;
  if (!report(docs_.list(files_)) || files_.empty()) return;
  select(name_);
  const auto size = files_.size();
  const auto next = (index_ + (forward ? 1 : size - 1)) % size;
  open(files_[next].name);
}

void Workspace::beginPrompt(Page mode) {
  if (mode != Page::New && index_ >= files_.size()) return;
  if (mode != Page::Trash) {
    szvim::Text initial = mode == Page::Rename ? szvim::Decode(files_[index_].name) : szvim::Text();
    prompt_.emplace(std::move(initial), true);
    szvim::Options options;
    options.vim = false;
    prompt_->Configure(std::move(options));
    prompt_->Key("End", engine_);
  }
  page_ = mode;
}

void Workspace::promptKey(const std::string& key) {
  if (page_ == Page::Trash) {
    if (key == "y" || key == "Y") {
      auto file = files_[index_].name;
      if (report(docs_.trash(file, &io_))) {
        lastTrash_ = file;
        if (name_ == file) {
          name_.clear();
          resumeCursor_ = 0;
        }
        notice_ = "已移入回收站，按 u 恢复";
      }
    }
    page_ = Page::Files;
    browse();
    return;
  }
  if (key == "Escape" && prompt_->composition().raw.empty()) {
    prompt_.reset();
    page_ = Page::Files;
    return;
  }
  if (key != "Enter" || !prompt_->composition().raw.empty()) {
    if (prompt_->text().size() >= kMaxName && key != "Backspace" && key != "Delete" && key != "ArrowLeft" &&
        key != "ArrowRight" && key != "Escape" && key != "Home" && key != "End") {
      report(Error::InvalidName);
      return;
    }
    prompt_->Key(key, engine_);
    return;
  }
  auto target = filename(szvim::Encode(prompt_->text()));
  if (page_ == Page::New) {
    if (!report(docs_.put(target, "", {}))) return;
    prompt_.reset();
    page_ = Page::Files;
    open(target);
    return;
  }
  auto original = files_[index_].name;
  if (!report(docs_.rename(original, target, &io_))) return;
  if (name_ == original) name_ = target;
  prompt_.reset();
  page_ = Page::Files;
  browse();
  select(target);
}

void Workspace::filesKey(const std::string& key) {
  if (key == "n") return beginPrompt(Page::New);
  if (key == "r") return beginPrompt(Page::Rename);
  if (key == "d") return beginPrompt(Page::Trash);
  if (key == "u" && !lastTrash_.empty()) {
    if (report(docs_.restore(lastTrash_, &io_))) {
      browse();
      select(lastTrash_);
      lastTrash_.clear();
    }
    return;
  }
  if (key == "Escape" && !name_.empty()) {
    open(name_);
    return;
  }
  if (files_.empty()) {
    if (key == "Enter") beginPrompt(Page::New);
    return;
  }
  if (up(key) && index_) --index_;
  if (down(key) && index_ + 1 < files_.size()) ++index_;
  if (key == "Home" || key == "g") index_ = 0;
  if (key == "End" || key == "G") index_ = files_.size() - 1;
  if (key == "PageUp") index_ -= std::min<size_t>(index_, 10);
  if (key == "PageDown") index_ = std::min(files_.size() - 1, index_ + 10);
  if (key == "Enter") open(files_[index_].name);
}

void Workspace::menuKey(const std::string& key) {
  if (up(key) && menu_) --menu_;
  if (down(key) && menu_ + 1 < std::size(kMenu)) ++menu_;
  if (key == "Escape" || key == "F1") page_ = previous_;
  if (key != "Enter") return;
  page_ = previous_;
  switch (kMenu[menu_].command) {
    case MenuItem::Back:
      break;
    case MenuItem::Save:
      if (save()) notice_ = "已保存";
      break;
    case MenuItem::Files:
      browse();
      break;
    case MenuItem::New:
      browse();
      if (page_ == Page::Files) beginPrompt(Page::New);
      break;
    case MenuItem::Keyboard:
      request(Action::Keyboard);
      break;
    case MenuItem::Sync:
      request(Action::Sync);
      break;
    case MenuItem::Layout:
      choice_ = layout_;
      page_ = Page::Layout;
      break;
    case MenuItem::Pinyin:
      choice_ = schemeIndex();
      page_ = Page::Pinyin;
      break;
    case MenuItem::Refresh:
      request(Action::Refresh);
      break;
    case MenuItem::Sleep:
      request(Action::Sleep);
      break;
  }
}

void Workspace::choiceKey(const std::string& key) {
  const bool layout = page_ == Page::Layout;
  const auto total = layout ? std::size(kLayouts) : std::size(kSchemes);
  if (up(key) && choice_) --choice_;
  if (down(key) && choice_ + 1 < total) ++choice_;
  if (key == "Escape") page_ = Page::Menu;
  if (key == "F1") page_ = previous_;
  if (key != "Enter") return;
  page_ = previous_;
  if (layout) {
    layout_ = choice_;
    notice_ = std::string("键盘布局  ") + layoutLabel();
    return;
  }
  selectScheme(kSchemes[choice_].id);
}

void Workspace::selectScheme(std::string_view id) {
  if (!id.empty() && id != scheme()) {
    if (!engine_.setScheme(id)) {
      notice_ = "未知拼音方案";
      return;
    }
    if (editor_ && !editor_->composition().raw.empty()) editor_->Recompose(engine_);
  }
  if (!editor_ || editor_->composition().raw.empty())
    notice_ = std::string("拼音方案  ") + pinyin().label + "  " + scheme();
}

void Workspace::request(Action action) {
  if (page_ == Page::Suspended) return;
  if (page_ == Page::Menu || page_ == Page::Layout || page_ == Page::Pinyin) page_ = previous_;
  if (action == Action::Sleep || action == Action::Sync) {
    if (prompt_ || page_ == Page::Trash) {
      notice_ = "请先完成文件操作";
      return;
    }
    if (!leaveEditor()) return;
    resumeEditor_ = editor_.has_value();
    resumeCursor_ = cursor();
    editor_.reset();
    io_ = {};
    szvim::Text().swap(spare_);
    std::vector<FileInfo>().swap(files_);
    page_ = Page::Suspended;
  }
  action_ = action;
}

Action Workspace::takeAction() {
  return std::exchange(action_, Action::None);
}

void Workspace::resume() {
  if (page_ != Page::Suspended) return;
  page_ = Page::Files;
  spare_.reserve(szvim::Editor::kMaxText);
  if (!report(io_.allocate(kMaxBytes))) return;
  if (resumeEditor_ && !name_.empty() && open(name_)) return;
  browse();
}

void Workspace::command(std::string cmd) {
  const auto split = cmd.find_first_of(" \t");
  const auto op = cmd.substr(0, split);
  auto arg = std::string();
  if (split != std::string::npos) {
    const auto start = cmd.find_first_not_of(" \t", split);
    if (start != std::string::npos) arg = cmd.substr(start);
  }
  if (op == ":w" || op == ":wq" || op == ":x") {
    if (!save(filename(arg))) return;
    notice_ = "已保存";
    if (op != ":w") browse();
  } else if (cmd == ":q!" || cmd == ":q") {
    if (dirty() && cmd == ":q") {
      notice_ = "有未保存的修改，请用 :wq 或 :q!";
      return;
    }
    browse(cmd == ":q!");
  } else if (op == ":e" || op == ":edit" || op == ":new") {
    if (arg.empty()) {
      browse();
      if (op == ":new" && page_ == Page::Files) beginPrompt(Page::New);
      return;
    }
    if (!leaveEditor()) return;
    auto next = filename(arg);
    if (op == ":new" && !report(docs_.put(next, "", {}))) return;
    open(next);
  } else if (cmd == ":Te" || cmd == ":Le" || cmd == ":files") {
    browse();
  } else if (cmd == ":next" || cmd == ":prev") {
    cycle(cmd == ":next");
  } else if (op == ":restore") {
    if (report(docs_.restore(filename(arg), &io_))) notice_ = "文稿已恢复";
  } else if (op == ":ime") {
    selectScheme(arg);
  } else if (op == ":layout") {
    if (arg.empty() || setLayout(arg))
      notice_ = std::string("键盘布局  ") + layoutLabel();
    else
      notice_ = "未知键盘布局";
  } else if (cmd == ":sync")
    request(Action::Sync);
  else if (cmd == ":ble")
    request(Action::Keyboard);
  else if (cmd == ":sleep")
    request(Action::Sleep);
  else if (cmd == ":refresh")
    request(Action::Refresh);
  else
    notice_ = "可用命令 :w :wq :q :e :new :Te :ime :layout :ble :sync";
}

void Workspace::key(const std::string& key, uint32_t now) {
  if (page_ == Page::Suspended || key.empty()) return;
  notice_.clear();
  if (page_ == Page::Menu) return menuKey(key);
  if (page_ == Page::Layout || page_ == Page::Pinyin) return choiceKey(key);
  if (page_ == Page::New || page_ == Page::Rename || page_ == Page::Trash) return promptKey(key);
  if (key == "F1") {
    previous_ = page_;
    page_ = Page::Menu;
    menu_ = 0;
    return;
  }
  if (page_ == Page::Files) return filesKey(key);
  if (key == "Ctrl+S") {
    if (save()) notice_ = editor_->composition().raw.empty() ? "已保存" : "已保存正文，仍有输入尚未上屏";
    return;
  }
  if (key == "Ctrl+O") return browse();
  if ((key == "PageUp" || key == "PageDown") && editor_->composition().raw.empty() &&
      (editor_->mode() == szvim::Mode::Normal || editor_->mode() == szvim::Mode::Insert))
    return movePage(*editor_, key == "PageDown");
  const auto revision = editor_->revision();
  bool wasDirty = dirty();
  editor_->Key(key, engine_);
  if (revision != editor_->revision()) {
    if (!wasDirty || saveFailed_) lastSave_ = now;
    lastKey_ = now;
    saveFailed_ = false;
  }
  if (!pending_.empty()) command(std::exchange(pending_, {}));
}

bool Workspace::tick(uint32_t now) {
  if (!dirty() || saveFailed_ || (now - lastKey_ < kIdleSave && now - lastSave_ < kContinuousSave))
    return false;
  save();
  return true;
}
}  // namespace writer
