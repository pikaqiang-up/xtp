// AIGC
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class AudioPlayer {
public:
  AudioPlayer();
  ~AudioPlayer();

  // 禁止拷贝（内部持有音频设备/解码器）
  AudioPlayer(const AudioPlayer &) = delete;
  AudioPlayer &operator=(const AudioPlayer &) = delete;

  // 加载音频文件并初始化 cavacore。
  // 可以重复调用；重新加载前会自动停止播放并释放旧资源。
  // numBars: 可视化条数量（默认 64）
  bool load(const std::string &filePath, int numBars = 64);

  // 启动播放
  bool start();

  // 停止播放并释放设备（解码器和 cava 保留，可再次 start）
  void stop();

  // 设置播放倍速（1.0 为原速；当前支持 0.5 ~ 3.0）
  // 变速不变调（WSOLA）；会保留当前播放位置；若正在播放则自动恢复播放
  bool setSpeed(float speed);

  // 获取当前播放倍速
  float getSpeed() const;

  // 跳转到指定播放位置（毫秒），保留当前播放/暂停状态
  bool seekToMs(uint32_t positionMs);

  // 当前歌曲是否已经播放到末尾（线程安全）
  bool isFinished() const;

  // ===== 线程安全的数据获取接口 =====

  // 获取可视化数据，范围 0.0f ~ 1.0f
  std::vector<float> getVisualizerBars() const;

  // 获取当前播放位置（毫秒）
  uint32_t getPositionMs() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
