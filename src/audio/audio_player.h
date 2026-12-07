#pragma once
#include <vector>
#include <cstdint>
#include <string>
#include <memory>

class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    // 禁止拷贝（内部持有音频设备/解码器）
    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // 加载音频文件并初始化 cavacore。
    // 可以重复调用；重新加载前会自动停止播放并释放旧资源。
    // numBars: 可视化条数量（默认 64）
    bool load(const std::string& filePath, int numBars = 64);

    // 启动播放
    bool start();

    // 停止播放并释放设备（解码器和 cava 保留，可再次 start）
    void stop();

    // ===== 线程安全的数据获取接口 =====

    // 获取可视化数据，范围 0.0f ~ 1.0f
    std::vector<float> getVisualizerBars() const;

    // 获取当前播放位置（毫秒）
    uint32_t getPositionMs() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
