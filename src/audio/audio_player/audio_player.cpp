#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
extern "C" {
#include <cavacore.h>
}
#include "audio_player.h"
#include "time_stretch.hpp"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif
using namespace std;
#ifdef _WIN32
static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring w((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], len);
    return w;
}
#endif
// 按输出声道数和采样率打开解码器；两个为 0 时使用文件原始参数
static ma_result openDecoder(const string& file, ma_uint32 outputChannels,
                             ma_uint32 outputSampleRate, ma_decoder* dec) {
    ma_decoder_config cfg =
        ma_decoder_config_init(ma_format_f32, outputChannels, outputSampleRate);
#ifdef _WIN32
    std::wstring widePath = utf8ToWide(file);
    return ma_decoder_init_file_w(widePath.c_str(), &cfg, dec);
#else
    return ma_decoder_init_file(file.c_str(), &cfg, dec);
#endif
}
struct AudioPlayer::Impl {
    static constexpr ma_uint32 kDecodeChunkFrames = 4096;

    ma_decoder dec{};
    ma_device dev{};
    cava_plan* plan = nullptr;
    vector<double> in;    // 喂 cava数据
    vector<double> out;   // ca算出
    vector<float> bars;   // 界面
    mutex m;
    uint32_t pos = 0;
    float speed = 1.0f;
    ma_uint32 source_rate = 0;
    ma_uint32 source_channels = 0;
    string file;
    bool loaded = false;
    bool playing = false;
    std::atomic<bool> finished{false};
    TimeStretcher stretch;
    vector<float> decode_buf;
    ma_uint64 source_length_frames = 0;
    int64_t stream_start_frame = 0;
    int64_t rendered_frames = 0;

    static void onAudio(ma_device* d, void* output, const void*, ma_uint32 frames) {
        Impl* s = (Impl*)d->pUserData;
        const int ch = (int)s->source_channels;
        float* buf = (float*)output;
        const int totalOut = (int)frames * ch;
        std::fill(buf, buf + totalOut, 0.0f);
        if (s->finished.load()) return;

        // 从解码器取原始 PCM -> WSOLA 变速不变调 -> 输出缓冲
        int written = 0;
        const int want = (int)frames;
        while (written < want) {
            int got = s->stretch.pullOutput(buf + (size_t)written * ch,
                                            want - written);
            written += got;
            if (written >= want) break;
            if (s->stretch.finished()) break;

            ma_uint64 readFrames = 0;
            ma_result r = ma_decoder_read_pcm_frames(
                &s->dec, s->decode_buf.data(), kDecodeChunkFrames, &readFrames);
            if (readFrames > 0) {
                s->stretch.pushInput(s->decode_buf.data(), (int)readFrames);
            }
            if (r != MA_SUCCESS || readFrames < kDecodeChunkFrames) {
                s->stretch.finishInput();
            }
        }
        if (s->stretch.finished()) s->finished.store(true);
        if (written == 0) return;

        // f -> double -> ca，使用实际播放的输出驱动可视化
        int total = min(written * ch, (int)s->in.size());
        if (total > 0) {
            for (int i = 0; i < total; i++) s->in[i] = buf[i];
            cava_execute(s->in.data(), total, s->out.data(), s->plan);
        }

        s->m.lock();
        if (total > 0) {
            for (int i = 0; i < (int)s->bars.size(); i++) {
                double v = s->out[i];
                s->bars[i] = v < 0 ? 0 : v > 1 ? 1 : (float)v;
            }
        }
        s->rendered_frames += written;
        double sourceFrame = (double)s->stream_start_frame +
                             (double)s->rendered_frames * (double)s->speed;
        if (s->source_length_frames > 0 &&
            sourceFrame > (double)s->source_length_frames) {
            sourceFrame = (double)s->source_length_frames;
        }
        s->pos = (uint32_t)(sourceFrame * 1000.0 / s->source_rate);
        s->m.unlock();
    }
};
AudioPlayer::AudioPlayer() : impl_(new Impl()) {}
AudioPlayer::~AudioPlayer() {
    stop();
    if (impl_->plan) { cava_destroy(impl_->plan); free(impl_->plan); }
    if (impl_->loaded) ma_decoder_uninit(&impl_->dec);
}
bool AudioPlayer::load(const string& file, int numBars) {
    stop();
    impl_->finished.store(false);
    // 清上首
    if (impl_->plan) { cava_destroy(impl_->plan); free(impl_->plan); impl_->plan = nullptr; }
    if (impl_->loaded) { ma_decoder_uninit(&impl_->dec); impl_->loaded = false; }
    // 始终按文件原始采样率/声道数解码，变速不变调交给 TimeStretcher
    if (openDecoder(file, 0, 0, &impl_->dec) != MA_SUCCESS) return false;
    const ma_uint32 native_rate = impl_->dec.outputSampleRate;
    const ma_uint32 native_channels = impl_->dec.outputChannels;
    // 初始ca
    impl_->plan = cava_init(numBars, native_rate, native_channels,
                            1, 0.77, 50, 10000);
    if (!impl_->plan || impl_->plan->status) {
        free(impl_->plan); impl_->plan = nullptr;
        ma_decoder_uninit(&impl_->dec);
        return false;}
    // 分缓冲
    impl_->bars.assign(impl_->plan->number_of_bars, 0.0f);
    impl_->out.assign(impl_->plan->number_of_bars * impl_->plan->audio_channels, 0.0);
    impl_->in.assign(impl_->plan->input_buffer_size, 0.0);
    impl_->decode_buf.resize(Impl::kDecodeChunkFrames * native_channels);
    impl_->pos = 0;
    impl_->source_rate = native_rate;
    impl_->source_channels = native_channels;
    impl_->file = file;
    impl_->source_length_frames = 0;
    if (ma_decoder_get_length_in_pcm_frames(&impl_->dec,
                                            &impl_->source_length_frames) != MA_SUCCESS) {
        impl_->source_length_frames = 0;
    }
    impl_->stream_start_frame = 0;
    impl_->rendered_frames = 0;
    impl_->stretch.reset((int)native_rate, (int)native_channels, impl_->speed);
    impl_->loaded = true;
    impl_->finished.store(false);
    return true;}
bool AudioPlayer::start() {
    if (!impl_->loaded || impl_->playing) return false;
    impl_->finished.store(false);
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format   = ma_format_f32;
    cfg.playback.channels = impl_->source_channels;
    cfg.sampleRate        = impl_->source_rate;
    cfg.dataCallback      = Impl::onAudio;
    cfg.pUserData         = impl_.get();
    if (ma_device_init(nullptr, &cfg, &impl_->dev) != MA_SUCCESS) return false;
    if (ma_device_start(&impl_->dev) != MA_SUCCESS) {
        ma_device_uninit(&impl_->dev);
        return false;}
    impl_->playing = true;
    return true;}
void AudioPlayer::stop() {
    if (impl_->playing) { ma_device_uninit(&impl_->dev); impl_->playing = false; }
}
bool AudioPlayer::setSpeed(float speed) {
    if (speed < 0.5f) speed = 0.5f;
    if (speed > 3.0f) speed = 3.0f;
    if (std::fabs(speed - impl_->speed) < 0.001f) return true;
    if (!impl_->loaded) {
        impl_->speed = speed;
        return true;
    }
    const bool was_playing = impl_->playing;
    uint32_t position = 0;
    {
        lock_guard<mutex> lk(impl_->m);
        position = impl_->pos;
    }
    if (was_playing) stop();
    const ma_uint64 target =
        (ma_uint64)((double)position / 1000.0 * impl_->source_rate);
    if (ma_decoder_seek_to_pcm_frame(&impl_->dec, target) != MA_SUCCESS) {
        if (was_playing) start();
        return false;
    }
    impl_->speed = speed;
    impl_->stream_start_frame = (int64_t)target;
    impl_->rendered_frames = 0;
    impl_->stretch.reset((int)impl_->source_rate, (int)impl_->source_channels,
                         speed);
    impl_->finished.store(false);
    {
        lock_guard<mutex> lk(impl_->m);
        impl_->pos = position;
    }
    if (was_playing) return start();
    return true;
}
float AudioPlayer::getSpeed() const {
    return impl_->speed;
}
bool AudioPlayer::seekToMs(uint32_t positionMs) {
    if (!impl_->loaded || impl_->source_rate == 0) return false;
    const bool was_playing = impl_->playing;
    if (was_playing) stop();
    // 把毫秒换算成原始采样率下的帧位置
    const ma_uint64 target =
        (ma_uint64)((double)positionMs / 1000.0 * impl_->source_rate);
    if (ma_decoder_seek_to_pcm_frame(&impl_->dec, target) != MA_SUCCESS) {
        if (was_playing) start();
        return false;
    }
    impl_->stream_start_frame = (int64_t)target;
    impl_->rendered_frames = 0;
    impl_->stretch.reset((int)impl_->source_rate, (int)impl_->source_channels,
                         impl_->speed);
    impl_->finished.store(false);
    {
        lock_guard<mutex> lk(impl_->m);
        impl_->pos = positionMs;
        for (auto &b : impl_->bars) b = 0.0f;
    }
    if (was_playing) return start();
    return true;
}
bool AudioPlayer::isFinished() const {
    return impl_->finished.load();
}
vector<float> AudioPlayer::getVisualizerBars() const {
    lock_guard<mutex> lk(impl_->m);
    return impl_->bars;
}
uint32_t AudioPlayer::getPositionMs() const {
    lock_guard<mutex> lk(impl_->m);
    return impl_->pos;
}
