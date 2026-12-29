#pragma once
#include <bits/stdc++.h>
#include <lyra/lyra.hpp>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif
using namespace std;
class CommandLine {
private:
  string music_add_;
  // vector<string> input_paths_;
  bool show_help_ = false;
  string error_;

#ifdef _WIN32
  // Windows 下 main 的 argv 使用系统 ANSI 代码页（中文系统为 GBK），
  // 而 filesystem 等后续代码按 UTF-8 处理路径，这里统一转成 UTF-8。
  static vector<string> utf8Args() {
    vector<string> result;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) {
      return result;
    }
    result.reserve(static_cast<size_t>(argc));
    for (int i = 0; i < argc; ++i) {
      const wchar_t *w = argv[i];
      const int wlen = static_cast<int>(wcslen(w));
      const int len = WideCharToMultiByte(CP_UTF8, 0, w, wlen, nullptr, 0,
                                          nullptr, nullptr);
      string arg(len > 0 ? static_cast<size_t>(len) : 0, '\0');
      if (len > 0) {
        WideCharToMultiByte(CP_UTF8, 0, w, wlen, arg.data(), len, nullptr,
                            nullptr);
      }
      result.push_back(std::move(arg));
    }
    LocalFree(argv);
    return result;
  }
#endif

  lyra::cli makeCli() {
    return lyra::cli()
        | lyra::opt(music_add_,"add")["-a"]["-add"]("将指定文件夹的音乐加入目录")
        // | lyra::arg(input_paths_, "file or dir")("你需要播放的音频的目录或音频文件（无歌单模式）")
        | lyra::help(show_help_)("显示帮助文档");
  }

public:
  bool parse(int argc, char *argv[]) {
    music_add_.clear();
    // input_paths_.clear();
    show_help_ = false;
    error_.clear();

    auto cli = makeCli();
#ifdef _WIN32
    (void)argc;
    (void)argv;
    auto args = utf8Args();
    vector<char *> arg_ptrs;
    arg_ptrs.reserve(args.size());
    for (auto &arg : args) {
      arg_ptrs.push_back(arg.data());
    }
    int utf8_argc = static_cast<int>(arg_ptrs.size());
    auto result = cli.parse({utf8_argc, arg_ptrs.data()});
#else
    auto result = cli.parse({argc, argv});
#endif
    if (!result) {
      error_ = result.message();
      cerr << error_ << endl;
      return false;
    }
    if (show_help_) {
      cout << makeCli() << endl;
      return false;
    }
    return true;
  }
  // 拿数据
  const string &musicAdd() const { return music_add_; }
  // const vector<string> &inputPaths() const { return input_paths_; }
};
