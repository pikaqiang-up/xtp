// AIGC
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// 流式 WSOLA（Waveform Similarity Overlap-Add）变速不变调器。
// pushInput 输入原始 PCM，pullOutput 拉取同采样率、同声道数的变速 PCM。
// speed > 1 加速，speed < 1 减速；只改变时间轴，不改变音高。
class TimeStretcher {
public:
  void reset(int sampleRate, int channels, float speed) {
    sampleRate_ = sampleRate > 0 ? sampleRate : 44100;
    channels_ = channels > 0 ? channels : 1;
    speed_ = std::clamp(speed, 0.5f, 3.0f);

    // 20ms 合成步长、40ms 分析窗；Hann 窗在 50% 重叠下相加恒为 1。
    hop_ = std::max(1, sampleRate_ * 20 / 1000);
    frame_ = hop_ * 2;
    searchRadius_ = std::max(1, sampleRate_ * 6 / 1000);
    directMode_ = std::fabs(speed_ - 1.0f) < 1e-4f;

    window_.resize((size_t)frame_);
    for (int i = 0; i < frame_; ++i) {
      window_[i] = 0.5f * (1.0f -
                           std::cos(2.0f * 3.14159265358979323846f * i / frame_));
    }

    input_.clear();
    input_.reserve((size_t)(frame_ * 4 + searchRadius_ + 8192) * channels_);
    inputBase_ = 0;
    totalInput_ = 0;
    inputFinished_ = false;

    output_.clear();
    output_.reserve((size_t)hop_ * channels_);
    outRead_ = 0;
    carry_.assign((size_t)hop_ * channels_, 0.0f);
    frameBuf_.assign((size_t)frame_ * channels_, 0.0f);

    directPos_ = 0;
    firstFrameDone_ = false;
    generationDone_ = false;
    finished_ = false;
    carryFlushed_ = false;
    prevStart_ = 0;
    nextIdeal_ = 0.0;
  }

  void pushInput(const float *interleaved, int frames) {
    if (frames <= 0 || interleaved == nullptr) return;
    input_.insert(input_.end(), interleaved,
                  interleaved + (size_t)frames * channels_);
    totalInput_ += frames;
  }

  void finishInput() { inputFinished_ = true; }

  bool finished() const { return finished_; }

  int pullOutput(float *out, int maxFrames) {
    if (maxFrames <= 0 || out == nullptr || finished_) return 0;
    if (directMode_) return pullDirect(out, maxFrames);
    return pullWsola(out, maxFrames);
  }

private:
  int availableOutputFrames() const {
    if (outRead_ >= output_.size()) return 0;
    return (int)((output_.size() - outRead_) / channels_);
  }

  int pullDirect(float *out, int maxFrames) {
    int64_t available = totalInput_ - directPos_;
    if (available < 0) available = 0;
    const int take = (int)std::min<int64_t>(maxFrames, available);
    if (take > 0) {
      const size_t offset = (size_t)(directPos_ - inputBase_) * channels_;
      std::copy(input_.begin() + offset,
                input_.begin() + offset + (size_t)take * channels_, out);
      directPos_ += take;
      compactInput();
    }
    if (inputFinished_ && directPos_ >= totalInput_) finished_ = true;
    return take;
  }

  int pullWsola(float *out, int maxFrames) {
    int produced = 0;
    while (produced < maxFrames && !finished_) {
      if (availableOutputFrames() == 0) {
        if (generationDone_) {
          finished_ = true;
          break;
        }
        if (!generateNextFrame()) {
          if (generationDone_) finished_ = true;
          break;
        }
        if (availableOutputFrames() == 0) {
          if (generationDone_) finished_ = true;
          break;
        }
      }
      const int take = std::min(maxFrames - produced, availableOutputFrames());
      std::copy(output_.begin() + outRead_,
                output_.begin() + outRead_ + (size_t)take * channels_,
                out + (size_t)produced * channels_);
      outRead_ += (size_t)take * channels_;
      produced += take;
      if (outRead_ >= output_.size()) {
        output_.clear();
        outRead_ = 0;
        if (generationDone_) finished_ = true;
      }
    }
    return produced;
  }

  bool generateNextFrame() {
    if (generationDone_) return false;

    if (!firstFrameDone_) {
      if (totalInput_ == 0 && inputFinished_) {
        generationDone_ = true;
        return false;
      }
      if (!inputFinished_ && totalInput_ < frame_) return false;
      renderFrame(0);
      firstFrameDone_ = true;
      prevStart_ = 0;
      nextIdeal_ = (double)hop_ * speed_;
      compactInput();
      return true;
    }

    if (inputFinished_ && nextIdeal_ >= (double)totalInput_) {
      return flushCarry();
    }
    if (!inputFinished_ && totalInput_ < requiredInputFrames()) return false;

    const int64_t selected = chooseFrameStart();
    renderFrame(selected);
    prevStart_ = selected;
    nextIdeal_ += (double)hop_ * speed_;
    compactInput();
    return true;
  }

  bool flushCarry() {
    if (carryFlushed_) {
      generationDone_ = true;
      return false;
    }
    carryFlushed_ = true;
    output_.assign(carry_.begin(), carry_.end());
    outRead_ = 0;
    generationDone_ = true;
    compactInput();
    return true;
  }

  int64_t requiredInputFrames() const {
    if (directMode_ || generationDone_) return totalInput_;
    if (!firstFrameDone_) return frame_;
    const int64_t ideal = (int64_t)std::llround(nextIdeal_);
    const int64_t candidateNeed = ideal + searchRadius_ + frame_;
    const int64_t templateNeed = prevStart_ + hop_ + frame_;
    return std::max(candidateNeed, templateNeed);
  }

  int64_t chooseFrameStart() {
    const int64_t ideal = (int64_t)std::llround(nextIdeal_);
    const int64_t maxStart = totalInput_ > 0 ? totalInput_ - 1 : 0;
    const int64_t lo = std::clamp<int64_t>(ideal - searchRadius_, 0, maxStart);
    const int64_t hi = std::clamp<int64_t>(ideal + searchRadius_, 0, maxStart);
    if (hi <= lo) return lo;

    const int64_t templateStart = prevStart_ + hop_;
    const int coarseStep = 4;
    int64_t bestStart = std::clamp<int64_t>(ideal, lo, hi);
    double bestScore = -1e300;

    auto evaluate = [&](int64_t candidate) {
      if (candidate < lo || candidate > hi) return;
      const double score = similarity(candidate, templateStart);
      if (score > bestScore) {
        bestScore = score;
        bestStart = candidate;
      }
    };

    evaluate(bestStart);
    for (int64_t c = lo; c <= hi; c += coarseStep) {
      if (c != bestStart) evaluate(c);
    }
    const int64_t fineLo = std::max(lo, bestStart - (coarseStep - 1));
    const int64_t fineHi = std::min(hi, bestStart + (coarseStep - 1));
    for (int64_t c = fineLo; c <= fineHi; ++c) {
      if (c != bestStart) evaluate(c);
    }
    return bestStart;
  }

  // 比较候选帧与“上一帧自然延续”的波形，返回归一化互相关。
  double similarity(int64_t candidate, int64_t templateStart) const {
    constexpr int kStride = 4;
    double dot = 0.0;
    double energy = 0.0;

    const bool inBounds =
        templateStart >= inputBase_ &&
        templateStart + frame_ <= totalInput_ &&
        candidate >= inputBase_ && candidate + frame_ <= totalInput_;
    if (inBounds) {
      const float *tpl = input_.data() +
                         (size_t)(templateStart - inputBase_) * channels_;
      const float *cand = input_.data() +
                          (size_t)(candidate - inputBase_) * channels_;
      for (int i = 0; i < frame_; i += kStride) {
        const float *t = tpl + (size_t)i * channels_;
        const float *c = cand + (size_t)i * channels_;
        for (int ch = 0; ch < channels_; ++ch) {
          const double tv = t[ch];
          const double cv = c[ch];
          dot += tv * cv;
          energy += cv * cv;
        }
      }
    } else {
      auto sample = [&](int64_t f, int ch) -> double {
        if (f < inputBase_ || f >= totalInput_) return 0.0;
        return input_[(size_t)(f - inputBase_) * channels_ + ch];
      };
      for (int i = 0; i < frame_; i += kStride) {
        for (int ch = 0; ch < channels_; ++ch) {
          const double tv = sample(templateStart + i, ch);
          const double cv = sample(candidate + i, ch);
          dot += tv * cv;
          energy += cv * cv;
        }
      }
    }
    return energy > 1e-12 ? dot / std::sqrt(energy) : 0.0;
  }

  void renderFrame(int64_t start) {
    std::fill(frameBuf_.begin(), frameBuf_.end(), 0.0f);
    if (start < totalInput_) {
      const int64_t from = std::max(start, inputBase_);
      const int64_t end = std::min(start + frame_, totalInput_);
      if (from < end) {
        const float *src =
            input_.data() + (size_t)(from - inputBase_) * channels_;
        float *dst = frameBuf_.data() + (size_t)(from - start) * channels_;
        std::copy(src, src + (size_t)(end - from) * channels_, dst);
      }
    }

    output_.assign((size_t)hop_ * channels_, 0.0f);
    outRead_ = 0;
    for (int i = 0; i < hop_; ++i) {
      const float w0 = window_[i];
      const float w1 = window_[hop_ + i];
      const size_t idx = (size_t)i * channels_;
      const size_t in1 = (size_t)(hop_ + i) * channels_;
      for (int ch = 0; ch < channels_; ++ch) {
        output_[idx + ch] = carry_[idx + ch] + frameBuf_[idx + ch] * w0;
        carry_[idx + ch] = frameBuf_[in1 + ch] * w1;
      }
    }
  }

  void compactInput() {
    int64_t keep = inputBase_;
    if (directMode_) {
      keep = directPos_;
    } else if (firstFrameDone_ && !generationDone_) {
      const int64_t templateStart = prevStart_ + hop_;
      int64_t searchStart =
          (int64_t)std::floor(nextIdeal_) - searchRadius_ - 1;
      if (searchStart < 0) searchStart = 0;
      keep = std::min(templateStart, searchStart);
    } else if (!firstFrameDone_) {
      keep = 0;
    } else {
      keep = totalInput_;
    }
    keep = std::clamp(keep, inputBase_, totalInput_);
    if (keep <= inputBase_) return;
    const size_t dropSamples = (size_t)(keep - inputBase_) * channels_;
    if (dropSamples >= input_.size()) {
      input_.clear();
    } else {
      input_.erase(input_.begin(), input_.begin() + dropSamples);
    }
    inputBase_ = keep;
  }

  int sampleRate_ = 44100;
  int channels_ = 1;
  float speed_ = 1.0f;
  int hop_ = 882;
  int frame_ = 1764;
  int searchRadius_ = 264;
  bool directMode_ = true;

  std::vector<float> window_;
  std::vector<float> input_; // 从 inputBase_ 开始保留的原始 PCM
  int64_t inputBase_ = 0;
  int64_t totalInput_ = 0;
  bool inputFinished_ = false;

  std::vector<float> output_; // 已生成、待读取的输出 PCM
  size_t outRead_ = 0;
  std::vector<float> carry_;  // 上一帧后半段，等待与下一帧前半段相加
  std::vector<float> frameBuf_;

  int64_t directPos_ = 0;
  bool firstFrameDone_ = false;
  bool generationDone_ = false;
  bool finished_ = false;
  bool carryFlushed_ = false;
  int64_t prevStart_ = 0;
  double nextIdeal_ = 0.0;
};
