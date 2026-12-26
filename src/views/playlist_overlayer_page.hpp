#pragma once
#include "../audio/audio.hpp"
#include "../tools/config.hpp"
#include "../tools/tools.hpp"
#include <bits/stdc++.h>
#include <ftxui/ftxui.hpp>

using namespace std;
using namespace ftxui;

// 歌单页选中歌曲后按 w 打开的浮动操作页。
class ViewPagePlaylistOverlayer {
private:
  enum class Mode {
    Actions,
    AddToPlaylist,
    AddPlaylist,
  };

  static constexpr int kOverlayWidth = 52;
  static constexpr size_t kOverlayScrollSlot = 400000;

  Audio &audio_;
  Config &config_;
  PlayLists &playlists_;
  function<void()> on_changed_;
  function<void()> on_play_;
  function<void(uint, const string &)> on_playlist_added_;

  bool visible_ = false;
  Mode mode_ = Mode::Actions;
  vector<PlayLists::Song> target_songs_;
  uint source_playlist_id_ = 0;
  string source_playlist_name_;
  string playlist_name_;
  string playlist_error_;

  vector<string> action_entries_;
  vector<string> playlist_entries_;
  vector<PlayLists::PlaylistTable> playlist_tables_;
  vector<string> menu_entries_;
  int menu_selected_ = 0;
  int active_component_ = 0;

  Component menu_;
  Component input_;
  Component content_;
  Component root_;

  void showActions() {
    mode_ = Mode::Actions;
    action_entries_.clear();
    action_entries_.push_back("加入歌单");
    action_entries_.push_back("删除歌曲");
    action_entries_.push_back("直接播放选中的条目");
    if (source_playlist_id_ != 0) {
      action_entries_.push_back("从当前歌单移除");
    }
    menu_entries_ = action_entries_;
    menu_selected_ = 0;
    active_component_ = 0;
  }

  void showPlaylistPicker() {
    playlist_tables_ = playlists_.getPlaylistTable();
    playlist_entries_.clear();
    for (const auto &playlist : playlist_tables_) {
      string name = playlist.name.empty() ? "未命名歌单" : playlist.name;
      if (playlist.id == source_playlist_id_) {
        name += "（当前歌单）";
      }
      playlist_entries_.push_back(std::move(name));
    }
    if (playlist_entries_.empty()) {
      playlist_entries_.push_back("暂无可加入的歌单");
    }
    mode_ = Mode::AddToPlaylist;
    menu_entries_ = playlist_entries_;
    menu_selected_ = 0;
    active_component_ = 0;
  }

  void showAddPlaylist() {
    mode_ = Mode::AddPlaylist;
    playlist_name_.clear();
    playlist_error_.clear();
    active_component_ = 1;
  }

  void close() {
    visible_ = false;
    mode_ = Mode::Actions;
    active_component_ = 0;
  }

  static string trimPlaylistName(const string &value) {
    string name = value;
    while (!name.empty() &&
           std::isspace(static_cast<unsigned char>(name.front()))) {
      name.erase(name.begin());
    }
    while (!name.empty() &&
           std::isspace(static_cast<unsigned char>(name.back()))) {
      name.pop_back();
    }
    return name;
  }

  void confirmAddPlaylist() {
    const string name = trimPlaylistName(playlist_name_);
    if (name.empty()) {
      playlist_error_ = "歌单名不能为空";
      return;
    }
    for (const auto &playlist : playlists_.getPlaylistTable()) {
      if (playlist.name == name) {
        playlist_error_ = "歌单已存在";
        return;
      }
    }
    const uint playlist_id = playlists_.getOrCreatePlaylist(name);
    if (playlist_id == 0) {
      playlist_error_ = "添加歌单失败";
      return;
    }
    close();
    if (on_playlist_added_) {
      on_playlist_added_(playlist_id, name);
    } else if (on_changed_) {
      on_changed_();
    }
  }

  void addToSelectedPlaylist() {
    if (playlist_tables_.empty() || menu_selected_ < 0 ||
        menu_selected_ >= static_cast<int>(playlist_tables_.size())) {
      return;
    }
    const uint playlist_id = playlist_tables_[menu_selected_].id;
    for (const auto &song : target_songs_) {
      playlists_.addSongToPlaylist(playlist_id, song.id);
    }
    close();
    if (on_changed_) {
      on_changed_();
    }
  }

  void deleteSelectedSongs() {
    for (const auto &song : target_songs_) {
      playlists_.deleteSong(song.id);
    }
    close();
    if (on_changed_) {
      on_changed_();
    }
  }

  void removeFromSourcePlaylist() {
    if (source_playlist_id_ == 0) {
      return;
    }
    for (const auto &song : target_songs_) {
      playlists_.removeSongFromPlaylist(source_playlist_id_, song.id);
    }
    close();
    if (on_changed_) {
      on_changed_();
    }
  }

  void playSelectedSongs() {
    vector<PlayLists::Song> songs = target_songs_;
    close();
    audio_.load(std::move(songs), true, 0);
    if (on_play_) {
      on_play_();
    }
  }

  void activateCurrent() {
    if (mode_ == Mode::AddToPlaylist) {
      addToSelectedPlaylist();
      return;
    }
    switch (menu_selected_) {
    case 0:
      showPlaylistPicker();
      break;
    case 1:
      deleteSelectedSongs();
      break;
    case 2:
      playSelectedSongs();
      break;
    case 3:
      removeFromSourcePlaylist();
      break;
    default:
      break;
    }
  }

  bool handleEvent(Event event) {
    if (!visible_) {
      return false;
    }
    if (event == Event::Escape) {
      if (mode_ == Mode::AddToPlaylist) {
        showActions();
      } else {
        close();
      }
      return true;
    }
    if (mode_ == Mode::AddPlaylist) {
      if (event == Event::Return) {
        confirmAddPlaylist();
        return true;
      }
      return false;
    }
    if (event == Event::Backspace) {
      if (mode_ == Mode::AddToPlaylist) {
        showActions();
      } else {
        close();
      }
      return true;
    }
    if (event == Event::Return) {
      activateCurrent();
      return true;
    }
    return false;
  }

  Component makeMenu() {
    MenuOption option = MenuOption::Vertical();
    option.focused_entry = Ref<int>(&menu_selected_);
    option.entries_option.transform = [this](const EntryState &state) {
      const size_t slot =
          kOverlayScrollSlot + static_cast<size_t>(std::max(0, state.index));
      Element label = hbox({
          text(state.active ? "› " : "  "),
          Tools::makeScrollText(state.label, kOverlayWidth - 8, false, slot),
      });
      if (state.active) {
        label = label | bold | color(config_.theme_color);
      }
      if (state.focused) {
        label = label | inverted;
      }
      return label;
    };
    return Menu(&menu_entries_, &menu_selected_, option);
  }

  Component makeInput() {
    InputOption option = InputOption::Default();
    option.multiline = false;
    option.on_change = [this] { playlist_error_.clear(); };
    return Input(&playlist_name_, "输入歌单名", option);
  }

  Element render() {
    if (mode_ == Mode::AddPlaylist) {
      string hint = " 添加歌单";
      if (!playlist_error_.empty()) {
        hint += "  " + playlist_error_;
      }
      hint += "  Enter 确认  Esc 取消";
      Element title = text(hint) | bold;
      title = title | color(playlist_error_.empty() ? config_.theme_color
                                                    : Color::Red);
      return window(title, input_->Render() | xflex) |
             size(WIDTH, EQUAL, kOverlayWidth);
    }

    const bool picking = mode_ == Mode::AddToPlaylist;
    const string count_text =
        "已选 " + to_string(target_songs_.size()) + " 首歌曲";
    Elements rows;
    if (picking) {
      rows.push_back(hbox({text("选择要加入的歌单：") | dim, filler(),
                           text(count_text) | dim}));
    } else if (source_playlist_id_ != 0 && !source_playlist_name_.empty()) {
      rows.push_back(hbox({text("当前歌单：" + source_playlist_name_) | dim,
                           filler(), text(count_text) | dim}));
    } else {
      rows.push_back(text(count_text) | dim);
    }
    rows.push_back(separator());
    rows.push_back(menu_->Render() | yframe | size(HEIGHT, LESS_THAN, 10));
    rows.push_back(separator());
    rows.push_back(text(picking ? "↑/↓ 选择  Enter 确认  Esc 返回"
                                : "↑/↓ 选择  Enter 确认  Esc 关闭") |
                   dim);
    return window(text(picking ? "加入歌单" : "歌曲操作") | bold |
                      color(config_.theme_color),
                  vbox(std::move(rows))) |
           size(WIDTH, EQUAL, kOverlayWidth);
  }

public:
  ViewPagePlaylistOverlayer(Audio &audio, Config &config, PlayLists &playlists,
                            function<void()> on_changed = {},
                            function<void()> on_play = {},
                            function<void(uint, const string &)> on_playlist_added = {})
      : audio_(audio), config_(config), playlists_(playlists),
        on_changed_(std::move(on_changed)), on_play_(std::move(on_play)),
        on_playlist_added_(std::move(on_playlist_added)) {
    menu_ = makeMenu();
    input_ = makeInput();
    content_ = Container::Tab({menu_, input_}, &active_component_);
    root_ = Renderer(content_, [this] { return render(); }) |
            CatchEvent([this](Event event) { return handleEvent(event); });
  }

  void open(const vector<PlayLists::Song> &songs, uint source_playlist_id = 0,
            const string &source_playlist_name = "") {
    if (songs.empty()) {
      return;
    }
    target_songs_ = songs;
    source_playlist_id_ = source_playlist_id;
    source_playlist_name_ = source_playlist_name;
    playlist_tables_.clear();
    playlist_entries_.clear();
    playlist_error_.clear();
    showActions();
    visible_ = true;
  }

  void openAddPlaylist() {
    target_songs_.clear();
    source_playlist_id_ = 0;
    source_playlist_name_.clear();
    playlist_tables_.clear();
    playlist_entries_.clear();
    showAddPlaylist();
    visible_ = true;
  }

  bool isVisible() const { return visible_; }

  const bool *visiblePtr() const { return &visible_; }

  Component load() { return root_; }
};
