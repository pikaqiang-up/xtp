#pragma once
#include "helper_overlayer_page.hpp"
#include "playing_page.hpp"
#include "playlist_page.hpp"
#include "settings_page.hpp"
#include "welcome_page.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <ftxui/ftxui.hpp>
#include <thread>
#include <utility>
#include <vector>

using namespace ftxui;

// 页面管理器：负责播放页与歌单页之间的切换
class ViewPageManager {
public:
  enum class Page {
    Playing = 0,
    Playlist = 1,
    Settings = 2,
    Splash = 3,
  };

private:
  int active_page_ = static_cast<int>(Page::Splash);
  std::atomic<int> visible_page_{static_cast<int>(Page::Splash)};
  Audio &audio_;
  Config &config_;
  ViewPagePlaying playing_page_;
  ViewPagePlaylist playlist_page_;
  ViewPageSettings settings_page_;
  ViewPageHelperOverlayer helper_page_;
  ViewPageWelcome welcome_page_;
  ftxui::App *app_ = nullptr;
  Component root_;
  bool theme_visible_ = false;
  int theme_section_ = 0; // 0：主题颜色，1：可视化配色
  int theme_selected_ = 0;
  int palette_selected_ = 0;

  Component makeThemeModal() {
    return Renderer([this] {
      const auto &colors = Config::themeColors();
      const auto &palettes = Config::visualPalettes();
      const bool color_section = (theme_section_ == 0);
      const int total = color_section ? static_cast<int>(colors.size())
                                      : static_cast<int>(palettes.size());
      const int selected =
          color_section ? theme_selected_ : palette_selected_;
      constexpr int kMaxVisibleRows = 10;
      int start = 0;
      if (total > kMaxVisibleRows) {
        start = std::clamp(selected - kMaxVisibleRows / 2, 0,
                           total - kMaxVisibleRows);
      }
      const int end = std::min(total, start + kMaxVisibleRows);

      Elements lines;
      Element color_tab =
          text(string(color_section ? "● " : "○ ") + "主题颜色");
      color_tab = color_section
                      ? (color_tab | bold | color(config_.theme_color))
                      : (color_tab | dim);
      Element palette_tab =
          text(string(color_section ? "○ " : "● ") + "可视化配色");
      palette_tab =
          color_section
              ? (palette_tab | dim)
              : (palette_tab | bold | color(config_.visualColorAt(0.5f)));
      lines.push_back(hbox({std::move(color_tab), text("    "),
                            std::move(palette_tab), filler(),
                            text("←/→ 切换分类") | dim}));
      lines.push_back(separator());

      if (color_section) {
        lines.push_back(hbox({text("颜色") | bold | size(WIDTH, EQUAL, 18),
                              text("预览") | bold}));
        for (int i = start; i < end; ++i) {
          const auto &item = colors[i];
          const bool focused = (i == selected);
          const bool current = item.name == config_.theme_color_name;
          const string marker = focused ? "▶ " : "  ";
          const string current_tag = current ? "  ✓ 当前" : "";
          Element name_el = text(marker + item.name + current_tag) | bold |
                            color(item.color) | size(WIDTH, EQUAL, 18);
          Elements swatches;
          for (int s = 0; s < 12; ++s) {
            swatches.push_back(text("█") | color(item.color));
          }
          Element bar_el = hbox(std::move(swatches));
          if (focused) {
            bar_el = bar_el | bold;
          }
          lines.push_back(hbox({std::move(name_el), std::move(bar_el)}));
        }
      } else {
        lines.push_back(hbox({
            text("配色") | bold | size(WIDTH, EQUAL, 18),
            text("类型") | bold | size(WIDTH, EQUAL, 8),
            text("频谱预览") | bold,
        }));
        for (int i = start; i < end; ++i) {
          const auto &palette = palettes[i];
          const bool focused = (i == selected);
          const bool current = palette.name == config_.visual_palette_name;
          const string marker = focused ? "▶ " : "  ";
          const string current_tag = current ? "  ✓ 当前" : "";
          const Color label_color =
              palette.colorAt(palette.isSolid() ? 0.0f : 0.5f);
          Element name_el = text(marker + palette.name + current_tag) | bold |
                            color(label_color) | size(WIDTH, EQUAL, 18);
          Element kind_el = text(palette.isSolid() ? "纯色" : "渐变") | dim |
                            size(WIDTH, EQUAL, 8);
          Elements swatches;
          for (int s = 0; s < 12; ++s) {
            const float t = static_cast<float>(s) / 11.0f;
            swatches.push_back(text("█") | color(palette.colorAt(t)));
          }
          lines.push_back(hbox({std::move(name_el), std::move(kind_el),
                                hbox(std::move(swatches))}));
        }
      }

      if (total > kMaxVisibleRows) {
        string pager = "  " + to_string(selected + 1) + "/" + to_string(total);
        if (start > 0) pager += "  ↑ 更多";
        if (end < total) pager += "  ↓ 更多";
        lines.push_back(text(pager) | dim | hcenter);
      }
      lines.push_back(separator());
      lines.push_back(text("当前主题颜色：" + config_.theme_color_name +
                           "  ·  可视化配色：" + config_.visual_palette_name) |
                      dim);
      lines.push_back(
          text("↑/↓ 选择   ←/→ 切换分类   Enter 应用   Esc / q 取消") |
          dim | hcenter);
      return window(text("主题设置"), vbox(std::move(lines))) |
             bgcolor(Color::Black) | size(WIDTH, LESS_THAN, 60) | center;
    });
  }

public:
  ViewPageManager(Audio &audio, Config &config, PlayLists &playlists)
      : audio_(audio),
        config_(config),
        playing_page_(audio, config),
        playlist_page_(audio, config, playlists, [this] { switchTo(Page::Playing); }),
        settings_page_(config, playlists),
        helper_page_(config),
        welcome_page_(config) {
      if (config_.splash_seconds <= 0) {
        active_page_ = static_cast<int>(Page::Playing);
        visible_page_.store(active_page_);
        startAutoplayIfNeeded();
      }
      Component tabs = Container::Tab(
          {playing_page_.load(), playlist_page_.load(), settings_page_.load(),
           welcome_page_.load()},
          &active_page_);
      Component dimmed_tabs =
          tabs | Tools::DimWhen([this] {
            return helper_page_.isVisible() || theme_visible_;
          });
      Component theme_modal = makeThemeModal();
      root_ = Modal(Modal(dimmed_tabs, helper_page_.load(),
                          helper_page_.visiblePtr()),
                    theme_modal, &theme_visible_) |
              CatchEvent([this](Event e) {
      // 开屏：到时后自动进入播放页；任意键提前跳过；q 退出
      if (active_page_ == static_cast<int>(Page::Splash)) {
        if (e == Event::Custom) {
          if (welcome_page_.finished()) {
            finishSplash();
          }
          return true;
        }
        if (e == Event::Character('q') || e == Event::Character('Q')) {
          requestQuit();
          return true;
        }
        finishSplash();
        return true;
      }
      // 歌曲播放结束：在界面线程按当前播放模式自动切歌/循环
      if (e == Event::Custom) {
        audio_.handleTrackFinished();
        return false;
      }
      // ?：打开/关闭快捷键帮助（搜索输入中不拦截，让 ? 作为普通字符输入）
      const bool typing_in_search =
          active_page_ == static_cast<int>(Page::Playlist) &&
          playlist_page_.isSearchInputActive();
      if (e == Event::Character('?') && !typing_in_search) {
        helper_page_.toggle();
        return true;
      }
      // t：打开/关闭主题设置弹层（搜索输入中不拦截）
      if ((e == Event::Character('t') || e == Event::Character('T')) &&
          !typing_in_search && !helper_page_.isVisible()) {
        if (!theme_visible_) {
          theme_section_ = 0;
          theme_selected_ = config_.themeIndex();
          palette_selected_ = config_.visualPaletteIndex();
        }
        theme_visible_ = !theme_visible_;
        return true;
      }
      if (theme_visible_) {
        if (e == Event::ArrowLeft || e == Event::ArrowRight ||
            e == Event::Tab || e == Event::TabReverse) {
          theme_section_ = 1 - theme_section_;
          return true;
        }
        if (e == Event::ArrowUp || e == Event::ArrowDown) {
          const int dir = (e == Event::ArrowUp) ? -1 : 1;
          if (theme_section_ == 0) {
            const int n = static_cast<int>(Config::themeColors().size());
            theme_selected_ = (theme_selected_ + dir + n) % n;
          } else {
            const int n = static_cast<int>(Config::visualPalettes().size());
            palette_selected_ = (palette_selected_ + dir + n) % n;
          }
          return true;
        }
        if (e == Event::Return) {
          if (theme_selected_ != config_.themeIndex()) {
            config_.setThemeColor(theme_selected_);
          }
          if (palette_selected_ != config_.visualPaletteIndex()) {
            config_.setVisualPalette(palette_selected_);
          }
          theme_visible_ = false;
          return true;
        }
        if (e == Event::Escape || e == Event::Character('q') ||
            e == Event::Character('Q')) {
          theme_visible_ = false;
          return true;
        }
        if (e.is_mouse() && e.mouse().button == Mouse::Left &&
            e.mouse().motion == Mouse::Pressed) {
          theme_visible_ = false;
        }
        return true;
      }
      // 帮助弹层可见时交给弹层自行处理关闭与事件屏蔽
      if (helper_page_.isVisible()) {
        return false;
      }
      // q/Q：退出播放器（播放页、设置页；歌单页有搜索/输入框不拦截）
      if ((e == Event::Character('q') || e == Event::Character('Q')) &&
          active_page_ != static_cast<int>(Page::Playlist)) {
        requestQuit();
        return true;
      }
      // F1：播放页；F2：歌单页；F3：设置页
      if (e == Event::F1) {
        switchTo(Page::Playing);
        return true;
      }
      if (e == Event::F2) {
        switchTo(Page::Playlist);
        return true;
      }
      if (e == Event::F3) {
        switchTo(Page::Settings);
        return true;
      }
      return false;
    });
  }

  void requestQuit() {
    if (audio_.is_playing) {
      audio_.toggle();
    }
    if (app_ != nullptr) {
      app_->Exit();
    }
  }

  void switchTo(Page page) {
    active_page_ = static_cast<int>(page);
    visible_page_.store(active_page_);
  }

  void startAutoplayIfNeeded() {
    if (config_.autoplay && !audio_.is_playing && !audio_.music_list.empty()) {
      audio_.toggle();
    }
  }

  void finishSplash() {
    switchTo(Page::Playing);
    startAutoplayIfNeeded();
  }

  // 刷新线程约 10fps 调用：播放页帧逻辑不因切页而停止，歌单页可选刷新
  void refreshFrames() {
    playing_page_.refreshFrames();
  }

  Component load() { return root_; }

  // 开启全屏页面循环
  void loop() {
    ftxui::App app = ftxui::App::Fullscreen();
    app_ = &app;
    welcome_page_.restart();
    std::atomic<bool> quit = false;
    std::thread refresh_thread([&] {
      int frame_tick = 0;
      while (!quit) {
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
        // 约每 100ms 采样/推进一次，约 10fps
        if (++frame_tick >= 3) {
          frame_tick = 0;
          refreshFrames();
          // 播放页需要实时刷新频谱；歌单页内容静态，不再定时重绘
          // （持续重绘会让中文输入法候选框闪烁）
        }
          if (visible_page_.load() == static_cast<int>(Page::Playing) ||
              visible_page_.load() == static_cast<int>(Page::Splash) ||
              audio_.hasFinishedTrack()) {
            app.Post(ftxui::Event::Custom);
          }
      }
    });
    app.Loop(root_);
    app_ = nullptr;
    quit = true;
    refresh_thread.join();
  }

  // 创建页面并运行页面循环
  static void run(Audio &audio, Config &config, PlayLists &playlists) {
    ViewPageManager manager(audio, config, playlists);
    manager.loop();
  }
};
