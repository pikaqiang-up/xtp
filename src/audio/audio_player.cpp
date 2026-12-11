#include <miniaudio.h>

// cavacore 是 C 库，需要 extern "C"
extern "C" {
#include <cavacore.h>
}

#include "audio_player.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

// ============ Pimpl 定义 ============
struct AudioPlayer::Impl {
    ma_decoder decoder{};
    ma_device  device{};
    cava_plan* cavaPlan = nullptr;

    int numBars = 64;
    std::vector<double> cavaInput;   // 交错 PCM 样本，预分配，回调中不分配内存
    std::vector<double> cavaOutput;  // cavacore 输出：number_of_bars * channels

    // 主线程与音频线程共享的数据，用 mutex 保护
    mutable std::mutex mtx;
    std::vector<float> bars;
    uint32_t positionMs = 0;

    bool decoderLoaded = false;
    std::atomic<bool> deviceStarted{false};

    static void dataCallback(ma_device* pDevice, void* pOutput,
                             const void* pInput, ma_uint32 frameCount);

    // 释放 cava 相关资源
    void releaseCava();

    // 释放解码器
    void releaseDecoder();

    // 清空播放状态
    void resetPlaybackState();

    // 把 cavacore 的输出写入供 UI 读取的 bars。
    // 从音频回调中分离出来，便于单独维护和测试。
    void setBars(uint32_t newPositionMs);
};

// ============ 资源清理 ============
void AudioPlayer::Impl::releaseCava() {
    if (cavaPlan) {
        // cavacore 的 cava_destroy() 只释放 plan 内部资源，不释放 plan 本身。
        cava_destroy(cavaPlan);
        std::free(cavaPlan);
        cavaPlan = nullptr;
    }

    cavaInput.clear();
    cavaOutput.clear();
}

void AudioPlayer::Impl::releaseDecoder() {
    if (decoderLoaded) {
        ma_decoder_uninit(&decoder);
        decoderLoaded = false;
    }
}

void AudioPlayer::Impl::resetPlaybackState() {
    std::lock_guard<std::mutex> lock(mtx);
    bars.clear();
    positionMs = 0;
}

void AudioPlayer::Impl::setBars(uint32_t newPositionMs) {
    std::lock_guard<std::mutex> lock(mtx);

    if (!cavaPlan) {
        return;
    }

    // cavacore 的输出布局：先左声道所有 bar，再右声道所有 bar。
    // 当前可视化只使用左声道（前 number_of_bars 个值）。
    const size_t barCount = std::min(
        {bars.size(),
         static_cast<size_t>(cavaPlan->number_of_bars),
         cavaOutput.size()});

    for (size_t i = 0; i < barCount; ++i) {
        const double value = std::clamp(cavaOutput[i], 0.0, 1.0);
        bars[i] = static_cast<float>(value);
    }

    positionMs = newPositionMs;
}

// ============ 音频数据回调（运行在音频线程） ============
void AudioPlayer::Impl::dataCallback(ma_device* pDevice, void* pOutput,
                                     const void* pInput, ma_uint32 frameCount) {
    (void)pInput;

    auto* self = static_cast<AudioPlayer::Impl*>(pDevice->pUserData);
    if (!self || !pOutput) return;

    const ma_uint32 channels = self->decoder.outputChannels;
    if (channels == 0) return;

    const size_t totalSamples = static_cast<size_t>(frameCount) * channels;

    // 先清零：当文件播放完毕时，输出静音而非残留垃圾
    std::memset(pOutput, 0, totalSamples * sizeof(float));

    if (!self->decoderLoaded || !self->cavaPlan) return;

    // 1. 从解码器读 PCM 到输出缓冲区（直接用于播放）
    ma_uint64 framesRead = 0;
    const ma_result readResult =
        ma_decoder_read_pcm_frames(&self->decoder, pOutput, frameCount, &framesRead);
    if (readResult != MA_SUCCESS || framesRead == 0) {
        // 播放结束或读取失败，位置保持不动，bars 也不再更新
        return;
    }

    const size_t samplesRead = static_cast<size_t>(framesRead) * channels;

    // 2. 把 float PCM 转成 double 交错数组，喂给 cavacore。
    // cavaInput 在 load() 中已按 cavaPlan->input_buffer_size 预分配；
    // 若本次采样数超过它，按 cava 的上限截断，避免音频线程扩容。
    const size_t samplesToProcess = std::min(samplesRead, self->cavaInput.size());
    if (samplesToProcess == 0 ||
        samplesToProcess > static_cast<size_t>(std::numeric_limits<int>::max())) {
        return;
    }

    const float* pcm = static_cast<const float*>(pOutput);
    for (size_t i = 0; i < samplesToProcess; ++i) {
        self->cavaInput[i] = static_cast<double>(pcm[i]);
    }

    // 3. cavacore 处理，输出 0~1 的条形高度。
    // 第二个参数是交错后的采样数，不是帧数。
    cava_execute(self->cavaInput.data(),
                 static_cast<int>(samplesToProcess),
                 self->cavaOutput.data(),
                 self->cavaPlan);

    // 4. 查询当前播放位置（PCM 帧 → 毫秒）
    ma_uint64 cursor = 0;
    uint32_t posMs = self->positionMs;
    if (ma_decoder_get_cursor_in_pcm_frames(&self->decoder, &cursor) == MA_SUCCESS &&
        self->decoder.outputSampleRate != 0) {
        const ma_uint64 rawPos =
            cursor * 1000ULL / self->decoder.outputSampleRate;
        posMs = rawPos > static_cast<ma_uint64>(std::numeric_limits<uint32_t>::max())
                    ? std::numeric_limits<uint32_t>::max()
                    : static_cast<uint32_t>(rawPos);
    }

    // 5. 更新共享数据。
    self->setBars(posMs);
}

// ============ 生命周期 ============
AudioPlayer::AudioPlayer() : impl_(std::make_unique<Impl>()) {}

AudioPlayer::~AudioPlayer() {
    stop();
    impl_->releaseCava();
    impl_->releaseDecoder();
}

// ============ 加载 ============
bool AudioPlayer::load(const std::string& filePath, int numBars) {
    // 允许重复加载：先停止并完全释放上一首的资源。
    stop();
    impl_->releaseCava();
    impl_->releaseDecoder();
    impl_->resetPlaybackState();

    if (numBars < 1) {
        return false;
    }

    // 强制解码为 f32，保证回调里能直接 static_cast<const float*>
    ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_f32, 0, 0);
    if (ma_decoder_init_file(filePath.c_str(), &decoderConfig, &impl_->decoder) != MA_SUCCESS) {
        return false;
    }

    // 初始化 cavacore。必须在 decoder 初始化之后，因为需要真实声道数和采样率。
    impl_->cavaPlan = cava_init(
        numBars,
        impl_->decoder.outputSampleRate,
        impl_->decoder.outputChannels,
        1,      // autosens
        0.77,   // noise_reduction
        50,     // low_cut_off (Hz)
        10000   // high_cut_off (Hz)
    );

    if (!impl_->cavaPlan || impl_->cavaPlan->status != 0) {
        // cava_init 的错误返回发生在内部资源分配之前，此时只能释放 plan 本身，
        // 不能调用 cava_destroy()，否则会 free 未初始化的指针。
        if (impl_->cavaPlan) {
            std::free(impl_->cavaPlan);
            impl_->cavaPlan = nullptr;
        }
        impl_->releaseDecoder();
        return false;
    }

    impl_->numBars = impl_->cavaPlan->number_of_bars;

    // bars：给 UI 使用的每帧条形数。
    {
        std::lock_guard<std::mutex> lock(impl_->mtx);
        impl_->bars.assign(static_cast<size_t>(impl_->numBars), 0.0f);
        impl_->positionMs = 0;
    }

    // cavacore 输出缓冲区大小 = bar 数 * 声道数，不能只分配 bar 数。
    const size_t outputSamples =
        static_cast<size_t>(impl_->cavaPlan->number_of_bars) *
        static_cast<size_t>(impl_->cavaPlan->audio_channels);
    impl_->cavaOutput.assign(outputSamples, 0.0);

    // 音频回调中不允许动态分配，这里按 cavacore 的输入上限预分配。
    const size_t inputSamples =
        static_cast<size_t>(std::max(impl_->cavaPlan->input_buffer_size, 0));
    impl_->cavaInput.assign(inputSamples, 0.0);

    impl_->decoderLoaded = true;
    return true;
}

// ============ 启动 ============
bool AudioPlayer::start() {
    if (!impl_->decoderLoaded || !impl_->cavaPlan || impl_->deviceStarted) {
        return false;
    }

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format   = ma_format_f32;
    config.playback.channels = impl_->decoder.outputChannels;
    config.sampleRate        = impl_->decoder.outputSampleRate;
    config.dataCallback      = Impl::dataCallback;
    config.pUserData         = impl_.get();

    if (ma_device_init(nullptr, &config, &impl_->device) != MA_SUCCESS) {
        return false;
    }
    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        ma_device_uninit(&impl_->device);
        return false;
    }
    impl_->deviceStarted = true;
    return true;
}

// ============ 停止 ============
void AudioPlayer::stop() {
    if (impl_->deviceStarted.exchange(false)) {
        ma_device_uninit(&impl_->device); // 会等待音频线程退出
    }
}

// ============ 线程安全 Getter ============
std::vector<float> AudioPlayer::getVisualizerBars() const {
    std::lock_guard<std::mutex> lock(impl_->mtx);
    return impl_->bars;
}

uint32_t AudioPlayer::getPositionMs() const {
    std::lock_guard<std::mutex> lock(impl_->mtx);
    return impl_->positionMs;
}
