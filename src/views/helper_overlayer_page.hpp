#pragma once
#include "../tools/config.hpp"
#include <ftxui/ftxui.hpp>
#include <string>
#include <utility>
#include <vector>

using namespace std;
using namespace ftxui;

// 快捷键帮助浮动页：按 ? 打开，按 ? 或 Esc 关闭。
class ViewPageHelperOverlayer {
private:
  static constexpr int kOverlayWidth = 70;

  struct Category {
    string name;
    vector<pair<string, string>> rows;
  };

  Config &config_;
  bool visible_ = false;
  Component root_;

  static const vector<Category> &categories() {
    static const vector<Category> list = {
        {"全局",
         {
             {"←/→", "在页面内切换焦点"},
             {"↑/↓", "上下移动选择"},
             {"Enter", "确认/播放选中的歌曲"},
             {"F1 - F3", "播放页/歌单页/设置页"},
             {"q", "退出播放器（搜索输入时先按 Esc）"},
             {"?", "打开/关闭本帮助"},
             {"t", "主题设置弹层：↑/↓ 选择，←/→ 切换分类，Enter 应用，Esc 取消"},
         }},
        {"播放页",
         {
             {"空格", "暂停/继续播放"},
             {"+/-", "倍速切换（1.0x/1.5x/2.0x）"},
             {",/.", "快退/快进 5 秒"},
             {"m", "播放模式：顺序/列表循环/单曲循环/随机"},
             {"F/R", "动画帧录制/回放"},
             {"鼠标拖动", "拖动底部进度条跳转到任意位置"},
         }},
        {"歌单页",
         {
             {"Tab/Shift+Tab", "切换分类（歌单/专辑/艺术家）"},
             {"Enter/Esc", "进入/返回歌曲列表"},
             {"J/K", "歌单内调整歌曲顺序"},
             {"a/r", "全选/反选歌曲"},
             {"w", "歌曲操作：加入歌单/删除/播放/移除"},
             {"/", "搜索歌名/歌手/专辑"},
         }},
        {"设置页",
         {
             {"←/→ h/l", "在配置项和具体配置间切换焦点"},
             {"↑/↓ j/k", "上下选择配置项或具体配置"},
             {"Enter", "进入具体配置 / 应用选中的配置"},
             {"←/→ 或 -/+", "调整开屏动画显示秒数（0 关闭）"},
             {"Esc", "从具体配置返回配置项"},
         }},
    };
    return list;
  }

  bool handleEvent(Event event) {
    if (!visible_) {
      return false;
    }
    if (event == Event::Escape || event == Event::Character('?')) {
      visible_ = false;
      return true;
    }
    return true;
  }

  Element render() {
    Elements table;
    table.push_back(hbox({text("快捷键") | bold | size(WIDTH, EQUAL, 10),
                          text("功能") | bold}));
    table.push_back(separator());
    for (const auto &category : categories()) {
      table.push_back(text("【" + category.name + "】") | bold |
                      color(config_.theme_color));
      for (const auto &row : category.rows) {
        table.push_back(hbox({
            text(row.first) | bold | color(config_.theme_color) |
                size(WIDTH, EQUAL, 20),
            paragraph(row.second) | xflex,
        }));
      }
    }

    Elements rows;
    rows.push_back(vbox(std::move(table)));
    rows.push_back(separator());
    rows.push_back(text("?/Esc 关闭") | dim);
    return window(text("快捷键帮助") | bold | color(config_.theme_color),
                  vbox(std::move(rows))) |
           size(WIDTH, EQUAL, kOverlayWidth);
  }

public:
  explicit ViewPageHelperOverlayer(Config &config) : config_(config) {
    // 使用可聚焦的 Renderer 重载，Modal 才会把键盘事件转发给内部 CatchEvent
    root_ = Renderer([this](bool) { return render(); }) |
            CatchEvent([this](Event event) { return handleEvent(event); });
  }

  void open() { visible_ = true; }

  void close() { visible_ = false; }

  void toggle() { visible_ = !visible_; }

  bool isVisible() const { return visible_; }

  const bool *visiblePtr() const { return &visible_; }

  Component load() { return root_; }
};
