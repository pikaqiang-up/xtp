#include "audio/audio_player.h"
#include "lyrc/lyrc.hpp"
#include <bits/stdc++.h>
#include <ftxui/ftxui.hpp>
#include <lyra/lyra.hpp>
#include <taglib/fileref.h>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace std;
using namespace ftxui;
namespace fs = filesystem;

// AIGC
#ifdef _WIN32
// MinGW 的 argv 是系统 ANSI 编码（中文 Windows 为 GBK / CP_ACP），而
// std::filesystem::path 从 char* 构造时按 UTF-8 解析，GBK 字节里含非法
// UTF-8 序列会抛出 "Illegal byte sequence"。先转 UTF-16 再构造 path。
static fs::path fromNative(const string &s) {
  int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
  wstring w(n > 0 ? n - 1 : 0, L'\0');
  if (n > 0) MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, w.data(), n);
  return fs::path(w);
}

// path::string() 在 Windows 返回 UTF-8，但 fopen / TagLib(char*) 都按
// ANSI(CP_ACP) 解释路径，所以要转回 ANSI 字节再传给它们。
static string toNative(const fs::path &p) {
  const wstring w = p.wstring();
  int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
  string s(n > 0 ? n - 1 : 0, '\0');
  if (n > 0)
    WideCharToMultiByte(CP_ACP, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
  return s;
}
#else
static fs::path fromNative(const string &s) { return fs::path(s); }
static string toNative(const fs::path &p) { return p.string(); }
#endif

struct MusicFile {
  string path;
  string name;
  string title = "Unknown";
  string artist = "Unknown";
  string album = "Unknown";
  vector<Lyrc> lyrics;
  uint length = 0;
};

bool f_check_is_music(const fs::path &p) {
  TagLib::FileRef file(p.string().c_str());
  if (file.isNull()) {
    return false;
  } else {
    return true;
  }
}

vector<MusicFile> music_list;

void addToMusicList(const fs::path &p) {
  TagLib::FileRef file(p.string().c_str());
  if (file.isNull()) {
    return;
  }
  MusicFile t;
  t.path = p.string();
  t.name = p.filename().string();
  // 拿时长
  if (file.audioProperties()->lengthInMilliseconds()) {
    t.length = file.audioProperties()->lengthInMilliseconds();
  } else {
    return;
  }
  auto tag = file.tag();
  if (tag->title().isEmpty()) {
    t.title = t.name;
  } else {
    t.title = tag->title().to8Bit(true);
  }
  t.artist = tag->artist().to8Bit(true);
  t.album = tag->album().to8Bit(true);
  // 拿歌词
  t.lyrics = getLyrics(file);
  music_list.push_back(t);
}


int main(int argc, char *argv[]) {
  // 解析参数
  string cli_opt_music_dir;
  vector<string> cli_default_arg;
  bool cli_show_help = false;
  auto cli =
      lyra::cli() |
      lyra::arg(cli_default_arg,
                "file or dir")("你需要播放的音频的目录或音频文件") |
      lyra::opt(cli_opt_music_dir, "dir")["-d"]["--dir"]("你音乐的目录") |
      lyra::help(cli_show_help)("显示帮助文档");
  auto cli_result = cli.parse({argc, argv});
  if (!cli_result) {
    cerr << "Error:\t" << cli_result.message() << endl;
    return 0;
  }
  if (cli_show_help) {
    cout << cli << endl;
    return 0;
  }
  if (cli_default_arg.size() < 1) {
    cerr << "缺少参数" << endl;
    return 0;
  }
  // 解析文件路径
  fs::path f_music_path = cli_default_arg[0];
  if (!fs::exists(f_music_path)) {
    cerr << "路径错误" << endl;
    return 0;
  }

  if (fs::is_regular_file(f_music_path)) {
    addToMusicList(f_music_path);
  } else if (fs::is_directory(f_music_path)) {
    for (const auto &entry : fs::directory_iterator(f_music_path)) {
      if (fs::is_regular_file(entry)) {
        addToMusicList(entry.path().string());
      }
    }
  }

  // 播放
  size_t play_id = 0;
  AudioPlayer audio_player;
  if (!music_list.empty()) {
    if (!audio_player.load(music_list[0].path)) {
      cerr << "音频加载失败" << endl;
    }
    if (!audio_player.start()) {
      cerr << "播放失败" << endl;
    }
  }

  // TUI
  // 侧边栏
  vector<Component> song_select_buttons;
  for (size_t i = 0; i < music_list.size(); i++) {
    ButtonOption button_option = ButtonOption::Ascii();
    button_option.transform = [&, i](const EntryState &state) {
      Element e = text(state.label);
      if (i == play_id) {
        e = e | color(Color::Green);
      }
      if (state.focused) {
        e = e | inverted;
      }
      return e;
    };
    song_select_buttons.push_back(Button(
        music_list[i].title /* + "--" + music_list[i].artist*/,
        [&, i] {
          audio_player.stop();
          audio_player.load(music_list[i].path);
          audio_player.start();
          play_id = i;
        },
        button_option));
  }
  auto v_song_menu = Container::Vertical(std::move(song_select_buttons));
  auto v_sidebar = Renderer(v_song_menu, [&] {
    return v_song_menu->Render() | yframe | size(WIDTH, ftxui::EQUAL, 30) |
           border;
  });
  // // 可视化
  auto v_music_visible = Renderer([&] {
    Elements v_gauges;
    auto data_col = audio_player.getVisualizerBars();
    for (float i : data_col) {
      v_gauges.push_back(
          gaugeUp(i) |
          color(Color::Interpolate(i, Color::Grey100, Color::Green)) | flex);
    }
    return hbox(std::move(v_gauges));
  });
  // 歌词
  auto v_lyrics = Renderer([&] {
    const auto &now_play = music_list[play_id].lyrics;
    Elements v_lyrics_ros;
    const uint32_t pos = audio_player.getPositionMs();
    size_t current = 0;
    for (size_t i = 0; i < now_play.size(); ++i) {
      if (now_play[i].start_time <= pos) {
        current = i;
      } else {
        break;
      }
    }
    for (size_t i = 0; i < now_play.size(); i++) {
      if (i == current) {
        v_lyrics_ros.push_back(text(now_play[i].lyrc) | hcenter |
                               color(Color::Green) | focus);
      } else {
        v_lyrics_ros.push_back(text(now_play[i].lyrc) | hcenter);
      }
    }
    return vbox(std::move(v_lyrics_ros)) | frame;
  });
  // 进度条
  auto v_progress_bar = Renderer([&] {
    const auto &play_now = music_list[play_id];
    int data_progress = 0;
    if (play_now.length > 0) {
      data_progress = audio_player.getPositionMs() * 100 / play_now.length;
    }
    return hbox({text(to_string(data_progress) + "%") | size(WIDTH, EQUAL, 3),
                 gaugeRight(data_progress / 100.0f)});
  });
  // 布局合并
  auto v_root = Renderer(v_sidebar, [&] {
    return window(text("xtp"),
                  vbox({hbox({v_sidebar->Render(), v_music_visible->Render(),
                              v_lyrics->Render()}) |
                            yflex,
                        v_progress_bar->Render() | size(HEIGHT, EQUAL, 1)}));
  });
  bool song_play_toggle = true;
  v_root = v_root | CatchEvent([&](Event e) {
             if (e == Event::Character(' ')) {
               if (song_play_toggle) {
                 audio_player.stop();
                 song_play_toggle = !song_play_toggle;
               } else {
                 audio_player.start();
                 song_play_toggle = !song_play_toggle;
               }
               return true;
             }
             return false;
             ;
           });
  App v_app = App::Fullscreen();
  std::atomic<bool> quit = false;
  std::thread refresh_thread([&] {
    while (!quit) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      v_app.Post(Event::Custom);
    }
  });
  v_app.Loop(v_root);
  quit = true;
  refresh_thread.join();
  return 0;
}
