#pragma once
#include "../playlists/playlists.hpp"
#include "../tools/config.hpp"
#include "../tools/tools.hpp"
#include <algorithm>
#include <ftxui/ftxui.hpp>
#include <vector>

using namespace std;
using namespace ftxui;

// 设置页：查看并修改 config.json 中的默认歌单、自动播放、开屏动画、主题颜色与可视化配色
class ViewPageSettings {
private:
  enum ItemIndex {
    kItemDefaultPlaylist = 0,
    kItemAutoplay = 1,
    kItemSplash = 2,
    kItemThemeColor = 3,
    kItemVisualPalette = 4,
  };

  static constexpr int kSidebarWidth = 32;
  static constexpr int kPlaylistNameColumnWidth = 26;
  static constexpr int kPlaylistNameWidth = kPlaylistNameColumnWidth - 10;
  static constexpr int kColorNameColumnWidth = 20;
  static constexpr int kPaletteKindColumnWidth = 8;
  static constexpr int kSwatchCount = 12;
  static constexpr size_t kPlaylistScrollSlot = 400000;

  Config &config_;
  PlayLists &playlists_;
  vector<string> item_labels_ = {"默认歌单", "自动播放", "开屏动画",
                                 "主题颜色", "可视化配色"};
  int selected_ = 0;
  int focused_panel_ = 0; // 0：左侧配置项，1：右侧具体配置

  vector<string> right_entries_;
  int right_selected_ = 0;
  int right_focused_entry_ = 0;
  int prepared_panel_ = -1;
  vector<PlayLists::PlaylistTable> playlist_tables_;
  vector<size_t> playlist_song_counts_;

  Component item_menu_;
  Component right_menu_;
  Component sidebar_;
  Component right_panel_;
  Component root_;

  static string playlistLabel(const PlayLists::PlaylistTable &playlist) {
    return playlist.name.empty() ? "未命名歌单" : playlist.name;
  }

  int currentDefaultPlaylistIndex() {
    const vector<PlayLists::PlaylistTable> tables = playlists_.getPlaylistTable();
    for (int i = 0; i < static_cast<int>(tables.size()); ++i) {
      if (tables[i].id == config_.default_playlist) {
        return i;
      }
    }
    return 0;
  }

  void resetRightSelection() {
    if (selected_ == kItemDefaultPlaylist) {
      right_selected_ = currentDefaultPlaylistIndex();
    } else if (selected_ == kItemAutoplay) {
      right_selected_ = config_.autoplay ? 0 : 1;
    } else if (selected_ == kItemSplash) {
      right_selected_ = 0;
    } else if (selected_ == kItemThemeColor) {
      right_selected_ = config_.themeIndex();
    } else {
      right_selected_ = config_.visualPaletteIndex();
    }
    right_focused_entry_ = right_selected_;
  }

  void prepareRightPanel() {
    if (prepared_panel_ != selected_) {
      prepared_panel_ = selected_;
      resetRightSelection();
    }
    if (selected_ == kItemDefaultPlaylist) {
      playlist_tables_ = playlists_.getPlaylistTable();
      right_entries_.clear();
      playlist_song_counts_.clear();
      right_entries_.reserve(playlist_tables_.size());
      playlist_song_counts_.reserve(playlist_tables_.size());
      for (const auto &table : playlist_tables_) {
        right_entries_.push_back(playlistLabel(table));
        playlist_song_counts_.push_back(
            playlists_.getSongsInPlaylist(table.id).size());
      }
    } else if (selected_ == kItemAutoplay) {
      playlist_tables_.clear();
      playlist_song_counts_.clear();
      right_entries_ = {"开启", "关闭"};
    } else if (selected_ == kItemSplash) {
      playlist_tables_.clear();
      playlist_song_counts_.clear();
      right_entries_ = {"显示时长"};
    } else if (selected_ == kItemThemeColor) {
      playlist_tables_.clear();
      playlist_song_counts_.clear();
      const auto &colors = Config::themeColors();
      right_entries_.clear();
      right_entries_.reserve(colors.size());
      for (const auto &color : colors) {
        right_entries_.push_back(color.name);
      }
    } else {
      playlist_tables_.clear();
      playlist_song_counts_.clear();
      const auto &palettes = Config::visualPalettes();
      right_entries_.clear();
      right_entries_.reserve(palettes.size());
      for (const auto &palette : palettes) {
        right_entries_.push_back(palette.name);
      }
    }

    if (right_entries_.empty()) {
      right_selected_ = -1;
      right_focused_entry_ = -1;
    } else {
      const int last = static_cast<int>(right_entries_.size()) - 1;
      right_selected_ = std::clamp(right_selected_, 0, last);
      right_focused_entry_ = std::clamp(right_focused_entry_, 0, last);
    }
  }

  void applyRightSelection() {
    prepareRightPanel();
    if (selected_ == kItemDefaultPlaylist) {
      if (right_selected_ < 0 ||
          right_selected_ >= static_cast<int>(playlist_tables_.size())) {
        return;
      }
      const uint id = playlist_tables_[right_selected_].id;
      if (id != config_.default_playlist) {
        config_.setDefaultPlaylist(id);
      }
    } else if (selected_ == kItemAutoplay) {
      if (right_selected_ < 0 || right_selected_ > 1) {
        return;
      }
      const bool enabled = (right_selected_ == 0);
      if (enabled != config_.autoplay) {
        config_.setAutoplay(enabled);
      }
    } else if (selected_ == kItemSplash) {
      // 开屏时长在右侧面板中通过左右方向键或 -/+ 即时调整
      return;
    } else if (selected_ == kItemThemeColor) {
      const auto &colors = Config::themeColors();
      if (right_selected_ < 0 ||
          right_selected_ >= static_cast<int>(colors.size())) {
        return;
      }
      if (colors[right_selected_].name != config_.theme_color_name) {
        config_.setThemeColor(right_selected_);
      }
    } else {
      const auto &palettes = Config::visualPalettes();
      if (right_selected_ < 0 ||
          right_selected_ >= static_cast<int>(palettes.size())) {
        return;
      }
      if (palettes[right_selected_].name != config_.visual_palette_name) {
        config_.setVisualPalette(right_selected_);
      }
    }
  }

  Element renderPlaylistEntry(const EntryState &state) const {
    if (state.index < 0 ||
        state.index >= static_cast<int>(playlist_tables_.size())) {
      return text("");
    }
    const auto &table = playlist_tables_[state.index];
    const bool current = table.id == config_.default_playlist;
    const size_t count = playlist_song_counts_[state.index];

    Element name_el =
        hbox({
            text(state.focused ? "▶ " : "  "),
            Tools::makeScrollText(playlistLabel(table), kPlaylistNameWidth,
                                  state.focused,
                                  kPlaylistScrollSlot + state.index),
            text(current ? "  ✓ 当前" : ""),
        }) |
        size(WIDTH, EQUAL, kPlaylistNameColumnWidth);
    if (state.active) {
      name_el = name_el | bold | color(config_.theme_color);
    } else if (current) {
      name_el = name_el | color(config_.theme_color);
    }
    Element meta_el = text("ID: " + to_string(table.id) + " · " +
                           to_string(count) + " 首") |
                      dim;
    return hbox({std::move(name_el), std::move(meta_el)});
  }

  Element renderAutoplayEntry(const EntryState &state) const {
    const bool is_on = (state.index == 0);
    const bool current = (is_on == config_.autoplay);
    const string name = string(state.focused ? "▶ " : "  ") +
                        (is_on ? "开启" : "关闭") +
                        (current ? "  ✓ 当前" : "");
    Element name_el =
        text(name) | bold | size(WIDTH, EQUAL, kColorNameColumnWidth);
    if (state.active || current) {
      name_el = name_el | color(config_.theme_color);
    }
    Element desc_el =
        text(is_on ? "启动后自动播放" : "启动后不自动播放") | dim;
    return hbox({std::move(name_el), std::move(desc_el)});
  }

  Element renderSplashEntry(const EntryState &state) const {
    const bool enabled = config_.splash_seconds > 0;
    const string value =
        enabled ? to_string(config_.splash_seconds) + " 秒" : "关闭（0 秒）";
    const string name = string(state.focused ? "▶ " : "  ") + "显示时长";
    Element name_el =
        text(name) | bold | size(WIDTH, EQUAL, kColorNameColumnWidth);
    if (state.active) {
      name_el = name_el | color(config_.theme_color);
    }
    Element value_el = text("◀  " + value + "  ▶");
    if (enabled) {
      value_el = value_el | bold | color(config_.theme_color);
    } else {
      value_el = value_el | bold | dim;
    }
    return hbox({std::move(name_el), std::move(value_el)});
  }

  Element renderThemeColorEntry(const EntryState &state) const {
    const auto &colors = Config::themeColors();
    if (state.index < 0 ||
        state.index >= static_cast<int>(colors.size())) {
      return text("");
    }
    const auto &entry = colors[state.index];
    const bool current = entry.name == config_.theme_color_name;
    const string name = string(state.focused ? "▶ " : "  ") + entry.name +
                        (current ? "  ✓ 当前" : "");
    Element name_el = text(name) | bold | color(entry.color) |
                      size(WIDTH, EQUAL, kColorNameColumnWidth);

    Elements swatches;
    for (int s = 0; s < kSwatchCount; ++s) {
      swatches.push_back(text("█") | color(entry.color));
    }
    return hbox({std::move(name_el), hbox(std::move(swatches))});
  }

  Element renderVisualPaletteEntry(const EntryState &state) const {
    const auto &palettes = Config::visualPalettes();
    if (state.index < 0 ||
        state.index >= static_cast<int>(palettes.size())) {
      return text("");
    }
    const auto &palette = palettes[state.index];
    const bool current = palette.name == config_.visual_palette_name;
    const string name = string(state.focused ? "▶ " : "  ") + palette.name +
                        (current ? "  ✓ 当前" : "");
    const Color label_color =
        palette.colorAt(palette.isSolid() ? 0.0f : 0.5f);
    Element name_el = text(name) | bold | color(label_color) |
                      size(WIDTH, EQUAL, kColorNameColumnWidth);
    Element kind_el = text(palette.isSolid() ? "纯色" : "渐变") | dim |
                      size(WIDTH, EQUAL, kPaletteKindColumnWidth);

    Elements swatches;
    for (int s = 0; s < kSwatchCount; ++s) {
      const float t = static_cast<float>(s) / (kSwatchCount - 1);
      swatches.push_back(text("█") | color(palette.colorAt(t)));
    }
    return hbox({std::move(name_el), std::move(kind_el),
                 hbox(std::move(swatches))});
  }

  Element makeSidebar() {
    return vbox({
               text("配置项") | bold | color(config_.theme_color) | hcenter,
               separator(),
               item_menu_->Render(),
           }) |
           yframe | yflex | border;
  }

  Element makeRightPanel() {
    prepareRightPanel();
    Elements rows;
    if (selected_ == kItemDefaultPlaylist) {
      rows.push_back(hbox({
          text("默认歌单") | bold | color(config_.theme_color),
          filler(),
          text(focused_panel_ == 1 ? "Enter 应用 · Esc 返回"
                                   : "Enter 进入") | dim,
      }));
      rows.push_back(separator());
      rows.push_back(hbox({
          text("歌单") | bold | size(WIDTH, EQUAL, kPlaylistNameColumnWidth),
          text("ID / 歌曲数量") | bold,
      }));
      if (playlist_tables_.empty()) {
        rows.push_back(
            vbox({text("暂无歌单，请先在歌单页创建歌单") | dim | hcenter}) |
            yframe | yflex);
      } else {
        rows.push_back(right_menu_->Render() | yframe | yflex);
      }
    } else if (selected_ == kItemAutoplay) {
      rows.push_back(hbox({
          text("自动播放") | bold | color(config_.theme_color),
          filler(),
          text(focused_panel_ == 1 ? "Enter 应用 · Esc 返回"
                                   : "Enter 进入") | dim,
      }));
      rows.push_back(separator());
      rows.push_back(hbox({
          text("选项") | bold | size(WIDTH, EQUAL, kColorNameColumnWidth),
          text("说明") | bold,
      }));
      rows.push_back(right_menu_->Render() | yframe | yflex);
    } else if (selected_ == kItemSplash) {
      rows.push_back(hbox({
          text("开屏动画") | bold | color(config_.theme_color),
          filler(),
          text(focused_panel_ == 1 ? "←/→ 或 -/+ 调整 · Esc 返回"
                                   : "Enter 进入") | dim,
      }));
      rows.push_back(separator());
      rows.push_back(hbox({
          text("项目") | bold | size(WIDTH, EQUAL, kColorNameColumnWidth),
          text("设置") | bold,
      }));
      rows.push_back(right_menu_->Render());
      rows.push_back(text(" "));
      rows.push_back(text(" "));
      rows.push_back(text("将时长设为 0 可关闭开屏动画") | dim);
      rows.push_back(text("按键：←/→ 或 -/+ 调整，Esc 返回") | dim);
      rows.push_back(filler());
    } else if (selected_ == kItemThemeColor) {
      rows.push_back(hbox({
          text("主题颜色") | bold | color(config_.theme_color),
          filler(),
          text(focused_panel_ == 1 ? "Enter 应用 · Esc 返回"
                                   : "Enter 进入") | dim,
      }));
      rows.push_back(separator());
      rows.push_back(hbox({
          text("颜色") | bold | size(WIDTH, EQUAL, kColorNameColumnWidth),
          text("预览") | bold,
      }));
      rows.push_back(right_menu_->Render() | yframe | yflex);
    } else {
      rows.push_back(hbox({
          text("可视化配色") | bold | color(config_.theme_color),
          filler(),
          text(focused_panel_ == 1 ? "Enter 应用 · Esc 返回"
                                   : "Enter 进入") | dim,
      }));
      rows.push_back(separator());
      rows.push_back(hbox({
          text("配色") | bold | size(WIDTH, EQUAL, kColorNameColumnWidth),
          text("类型") | bold | size(WIDTH, EQUAL, kPaletteKindColumnWidth),
          text("频谱预览") | bold,
      }));
      rows.push_back(right_menu_->Render() | yframe | yflex);
    }
    return vbox(std::move(rows)) | yflex | border;
  }

  bool handleEvent(Event event) {
    if (event == Event::Tab || event == Event::TabReverse) {
      return true;
    }
    if (focused_panel_ == 0 && event == Event::Return) {
      focused_panel_ = 1;
      return true;
    }
    if (focused_panel_ == 1 && event == Event::Escape) {
      focused_panel_ = 0;
      return true;
    }
    if (focused_panel_ == 1 && selected_ == kItemSplash) {
      if (event == Event::ArrowLeft || event == Event::Character('-') ||
          event == Event::Character('_')) {
        config_.setSplashSeconds(config_.splash_seconds - 1);
        return true;
      }
      if (event == Event::ArrowRight || event == Event::Character('+') ||
          event == Event::Character('=')) {
        config_.setSplashSeconds(config_.splash_seconds + 1);
        return true;
      }
      if (event == Event::Return) {
        return true;
      }
    }
    return false;
  }

public:
  ViewPageSettings(Config &config, PlayLists &playlists)
      : config_(config), playlists_(playlists) {
    MenuOption item_option = MenuOption::Vertical();
    item_option.entries_option.transform = [this](const EntryState &state) {
      Element e = text(state.label);
      if (state.active) {
        e = e | bold | color(config_.theme_color);
      }
      if (state.focused) {
        e = e | inverted;
      }
      return e;
    };
    item_menu_ = Menu(&item_labels_, &selected_, item_option);

    MenuOption right_option = MenuOption::Vertical();
    right_option.focused_entry = Ref<int>(&right_focused_entry_);
    right_option.entries_option.transform = [this](const EntryState &state) {
      if (selected_ == kItemDefaultPlaylist) {
        return renderPlaylistEntry(state);
      }
      if (selected_ == kItemAutoplay) {
        return renderAutoplayEntry(state);
      }
      if (selected_ == kItemSplash) {
        return renderSplashEntry(state);
      }
      if (selected_ == kItemThemeColor) {
        return renderThemeColorEntry(state);
      }
      return renderVisualPaletteEntry(state);
    };
    right_option.on_enter = [this] { applyRightSelection(); };
    right_menu_ = Menu(&right_entries_, &right_selected_, right_option);

    resetRightSelection();

    sidebar_ = Renderer(item_menu_, [this] { return makeSidebar(); });
    right_panel_ = Renderer(right_menu_, [this] { return makeRightPanel(); });
    auto content_menu =
        Container::Horizontal({sidebar_, right_panel_}, &focused_panel_);
    root_ = Renderer(content_menu, [this] {
              return window(
                  text("xtp - 设置"),
                  hbox({
                      sidebar_->Render() | size(WIDTH, EQUAL, kSidebarWidth),
                      right_panel_->Render() | xflex,
                  }) | yflex);
            }) |
            CatchEvent([this](Event event) { return handleEvent(event); });
  }

  Component load() { return root_; }
};
