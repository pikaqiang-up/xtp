#include "audio/audio_player.h"
#include "lyrc/lyrc.hpp"
#include <bits/stdc++.h>
#include <ftxui/ftxui.hpp>
#include <lyra/lyra.hpp>
#include <taglib/fileref.h>

using namespace std;
using namespace ftxui;
namespace fs = filesystem;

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
    if (!audio_player.load(music_list[0].path, 32)) {
      cerr << "音频加载失败" << endl;
    }
    if (!audio_player.start()) {
      cerr << "播放失败" << endl;
    }
  }

  // TUI
  // 侧边栏
  auto v_sidebar = Renderer([&] {
    Elements v_music_list_rows;
    for (size_t i = 0; i < music_list.size(); i++) {
      if (i == play_id) {
        v_music_list_rows.push_back(text(music_list[i].title) |
                                    color(Color::Green));
      } else {
        v_music_list_rows.push_back(text(music_list[i].title));
      }
    }
    return vbox(std::move(v_music_list_rows)) | frame |
           size(WIDTH, ftxui::EQUAL, 20) | border;
  });
  // 可视化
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
    // bool find_now_lyrics = false;
    // for (size_t i = 0; i < now_play.size(); i++) {
    //   if (!find_now_lyrics &&
    //       now_play[i].start_time <= audio_player.getPositionMs()) {
    //     v_lyrics_ros.push_back(text(now_play[i].lyrc) | color(Color::Green));
    //     find_now_lyrics = true;
    //   } else {
    //     v_lyrics_ros.push_back(text(now_play[i].lyrc));
    //   }
    // }
    const uint32_t pos = audio_player.getPositionMs();
    int current = -1;

    for (size_t i = 0; i < now_play.size(); ++i) {
      if (now_play[i].start_time <= pos) {
        current = static_cast<int>(i);
      } else {
        break;
      }
    }

    for (size_t i = 0; i < now_play.size(); ++i) {
      if (static_cast<int>(i) == current) {
        v_lyrics_ros.push_back(text(now_play[i].lyrc) | color(Color::Green));
      } else {
        v_lyrics_ros.push_back(text(now_play[i].lyrc));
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
                 gaugeLeft(data_progress / 100.0f)});
  });
  // 布局合并
  auto v_root = Renderer([&] {
    return window(text("xtp"),
                  vbox({hbox({v_sidebar->Render(), v_music_visible->Render(),
                              v_lyrics->Render()})|yflex,
                        v_progress_bar->Render() | size(HEIGHT, EQUAL, 1)}));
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
