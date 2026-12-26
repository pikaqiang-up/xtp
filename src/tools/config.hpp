#pragma once
#include <bits/stdc++.h>
#include <ftxui/ftxui.hpp>
#include <nlohmann/json.hpp>
using namespace std;
using json = nlohmann::json;
using Color = ftxui::Color;
namespace fs = filesystem;
class Config {
public:
  // 主题颜色：只影响界面强调色与焦点高亮颜色
  struct ThemeColor {
    string name;
    Color color;
  };

  // 可视化配色：音频频谱颜色，支持纯色（单色）与渐变色（多段插值）
  struct VisualPalette {
    string name;
    vector<Color> colors;

    bool isSolid() const { return colors.size() == 1; }
    bool isGradient() const { return colors.size() > 1; }
    Color colorAt(float t) const {
      if (colors.empty()) return Color::Default;
      if (colors.size() == 1) return colors[0];
      if (t < 0.0f) t = 0.0f;
      if (t > 1.0f) t = 1.0f;
      const float scaled = t * static_cast<float>(colors.size() - 1);
      const size_t index = static_cast<size_t>(scaled);
      if (index >= colors.size() - 1) return colors.back();
      const float local = scaled - static_cast<float>(index);
      return Color::Interpolate(local, colors[index], colors[index + 1]);
    }
  };

  static const vector<ThemeColor> &themeColors() {
    static const vector<ThemeColor> list = {
        {"Green", Color::Green},
        {"Cyan", Color::CyanLight},
        {"Blue", Color::BlueLight},
        {"Purple", Color::MediumPurple1},
        {"Pink", Color::MagentaLight},
        {"Red", Color::RedLight},
        {"Orange", Color::Orange1},
        {"Yellow", Color::YellowLight},
        {"White", Color::White},
    };
    return list;
  }

  static const vector<VisualPalette> &visualPalettes() {
    static const vector<VisualPalette> list = {
        // 纯色
        {"Green", {Color::GreenLight}},
        {"Cyan", {Color::CyanLight}},
        {"Blue", {Color::BlueLight}},
        {"Purple", {Color::MediumPurple1}},
        {"Pink", {Color::MagentaLight}},
        {"Red", {Color::RedLight}},
        {"Orange", {Color::Orange1}},
        {"Yellow", {Color::YellowLight}},
        {"White", {Color::White}},
        // 渐变
        {"Aurora", {Color::CyanLight, Color::GreenLight, Color::YellowLight}},
        {"Ocean", {Color::BlueLight, Color::CyanLight, Color::White}},
        {"Sunset",
         {Color::LightPink3, Color::LightPink1, Color::LightGoldenrod1}},
        {"Ember",
         {Color::LightSalmon3, Color::LightSalmon1, Color::LightGoldenrod1}},
        {"Neon", {Color::MagentaLight, Color::BlueViolet, Color::CyanLight}},
        {"Twilight",
         {Color::BlueViolet, Color::LightPink1, Color::LightGoldenrod1}},
        {"Forest", {Color::Green3, Color::GreenLight, Color::YellowLight}},
        {"Rainbow",
         {Color::RedLight, Color::Orange1, Color::YellowLight,
          Color::GreenLight, Color::CyanLight, Color::BlueLight,
          Color::MagentaLight}},
    };
    return list;
  }

private:
  json default_conf = json::parse(R"({
    "default_playlist": 1,
    "theme_color": "Green",
    "visual_palette": "Aurora",
    "autoplay": false,
    "splash_seconds": 10
  })");
  fs::path config_path;
  json config_json;

  string jsonString(const string &key) const {
    auto it = config_json.find(key);
    if (it != config_json.end() && it->is_string()) {
      return it->get<string>();
    }
    return "";
  }

  // 旧版 color_scheme 同时承担主题色和频谱渐变，迁移时映射到对应的旧渐变
  static string legacyVisualPalette(const string &legacy_theme) {
    if (legacy_theme == "Cyan") return "Ocean";
    if (legacy_theme == "Pink") return "Sunset";
    if (legacy_theme == "Orange") return "Ember";
    return "Aurora";
  }

  string readThemeColorName() const {
    string name = jsonString("theme_color");
    if (name.empty()) {
      name = jsonString("color_scheme");
    }
    for (const auto &item : themeColors()) {
      if (item.name == name) return name;
    }
    return "Green";
  }

  string readVisualPaletteName() const {
    string name = jsonString("visual_palette");
    for (const auto &item : visualPalettes()) {
      if (item.name == name) return name;
    }
    return legacyVisualPalette(jsonString("color_scheme"));
  }

  static Color themeColorValue(const string &name) {
    for (const auto &item : themeColors()) {
      if (item.name == name) return item.color;
    }
    return Color::Green;
  }

public:
  uint default_playlist;
  Color theme_color;
  string theme_color_name;
  string visual_palette_name;
  bool autoplay;
  int splash_seconds;

  Config(fs::path config_path) {
    this->config_path = config_path;
    if (!fs::exists(config_path)) {
      ofstream in(config_path);
      in << default_conf.dump(4);
      in.close();
    }
    ifstream out(config_path);
    config_json = json::parse(out);
    // 初始化
    default_playlist = config_json.value("default_playlist", 1);
    theme_color_name = readThemeColorName();
    theme_color = themeColorValue(theme_color_name);
    visual_palette_name = readVisualPaletteName();
    autoplay = false;
    if (config_json.contains("autoplay") &&
        config_json["autoplay"].is_boolean()) {
      autoplay = config_json["autoplay"].get<bool>();
    }
    splash_seconds = 10;
    if (config_json.contains("splash_seconds") &&
        config_json["splash_seconds"].is_number_integer()) {
      splash_seconds = config_json["splash_seconds"].get<int>();
      if (splash_seconds < 0) splash_seconds = 0;
    }
  }

  int themeIndex() const {
    int n = static_cast<int>(themeColors().size());
    for (int i = 0; i < n; ++i) {
      if (themeColors()[i].name == theme_color_name) return i;
    }
    return 0;
  }

  int visualPaletteIndex() const {
    int n = static_cast<int>(visualPalettes().size());
    for (int i = 0; i < n; ++i) {
      if (visualPalettes()[i].name == visual_palette_name) return i;
    }
    return 0;
  }

  // 选定第 idx 个主题颜色并写回 config.json
  void setThemeColor(int idx) {
    int n = static_cast<int>(themeColors().size());
    idx %= n;
    if (idx < 0) idx += n;
    theme_color_name = themeColors()[idx].name;
    theme_color = themeColors()[idx].color;
    update();
  }

  // 选定第 idx 套可视化配色并写回 config.json
  void setVisualPalette(int idx) {
    int n = static_cast<int>(visualPalettes().size());
    idx %= n;
    if (idx < 0) idx += n;
    visual_palette_name = visualPalettes()[idx].name;
    update();
  }

  // 修改默认歌单并写回 config.json
  void setDefaultPlaylist(uint id) {
    if (id == 0) return;
    default_playlist = id;
    update();
  }

  // 修改启动后是否自动播放并写回 config.json
  void setAutoplay(bool enabled) {
    if (autoplay == enabled) return;
    autoplay = enabled;
    update();
  }

  // 修改开屏动画显示秒数（0 为关闭）并写回 config.json
  void setSplashSeconds(int seconds) {
    if (seconds < 0) seconds = 0;
    if (splash_seconds == seconds) return;
    splash_seconds = seconds;
    update();
  }

  // 频谱颜色：t=0 为左端，t=1 为右端；纯色配色返回同一颜色
  Color visualColorAt(float t) const {
    const auto &palettes = visualPalettes();
    int idx = visualPaletteIndex();
    if (idx < 0 || idx >= static_cast<int>(palettes.size())) idx = 0;
    return palettes[idx].colorAt(t);
  }

  void update() {
    config_json["default_playlist"] = default_playlist;
    config_json["theme_color"] = theme_color_name;
    config_json["visual_palette"] = visual_palette_name;
    config_json["autoplay"] = autoplay;
    config_json["splash_seconds"] = splash_seconds;
    config_json.erase("color_scheme");
    ofstream out(config_path, ios::binary);
    out << config_json.dump(4);
    out.close();
  }
};
