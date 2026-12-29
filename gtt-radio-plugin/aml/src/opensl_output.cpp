/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "opensl_output.h"

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <utility>

#include "minimp3.h"

namespace gttradio {
namespace {

/* One MPEG frame never exceeds 1152 samples per channel (stereo: 4608 bytes). */
constexpr int kBuffers = 4;
constexpr int kSamplesPerBuffer = MINIMP3_MAX_SAMPLES_PER_FRAME;
constexpr int kReadChunk = 16 * 1024;

}  // namespace

struct OpenslAudioOutput::Impl {
  SLObjectItf engine_obj = nullptr;
  SLEngineItf engine = nullptr;
  SLObjectItf mix_obj = nullptr;
  SLObjectItf player_obj = nullptr;
  SLPlayItf play = nullptr;
  SLAndroidSimpleBufferQueueItf queue = nullptr;
  SLVolumeItf volume_itf = nullptr;

  FILE* fp = nullptr;
  mp3dec_t dec{};
  unsigned char in_buf[kReadChunk];
  int in_len = 0;
  int in_pos = 0;
  mp3dec_frame_info_t info{};
  int sample_rate = 0;

  int16_t pcm[kBuffers][kSamplesPerBuffer];
  int next = 0;

  std::function<void()> on_finished;
  std::mutex mutex;
  std::atomic<bool> playing{false};
  bool paused = false;
  float volume = 1.0f;

  ~Impl() { Teardown(); }

  void Teardown() {
    std::lock_guard<std::mutex> lock(mutex);
    StopLocked();
    DestroyPlayer();
    if (mix_obj != nullptr) {
      (*mix_obj)->Destroy(mix_obj);
      mix_obj = nullptr;
    }
    if (engine_obj != nullptr) {
      (*engine_obj)->Destroy(engine_obj);
      engine_obj = nullptr;
      engine = nullptr;
    }
  }

  bool EnsureEngine() {
    if (engine != nullptr) {
      return true;
    }
    if (slCreateEngine(&engine_obj, 0, nullptr, 0, nullptr, nullptr) !=
        SL_RESULT_SUCCESS) {
      engine_obj = nullptr;
      return false;
    }
    if ((*engine_obj)->Realize(engine_obj, SL_BOOLEAN_FALSE) !=
            SL_RESULT_SUCCESS ||
        (*engine_obj)->GetInterface(engine_obj, SL_IID_ENGINE, &engine) !=
            SL_RESULT_SUCCESS) {
      return false;
    }
    if ((*engine)->CreateOutputMix(engine, &mix_obj, 0, nullptr, nullptr) !=
            SL_RESULT_SUCCESS ||
        (*mix_obj)->Realize(mix_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) {
      return false;
    }
    return true;
  }

  void DestroyPlayer() {
    if (player_obj != nullptr) {
      (*player_obj)->Destroy(player_obj);
      player_obj = nullptr;
      play = nullptr;
      queue = nullptr;
      volume_itf = nullptr;
    }
    sample_rate = 0;
  }

  bool EnsurePlayer(int rate) {
    if (player_obj != nullptr && sample_rate == rate) {
      return true;
    }
    DestroyPlayer();
    if (!EnsureEngine()) {
      return false;
    }

    SLDataLocator_AndroidSimpleBufferQueue loc_bq = {
        SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, kBuffers};
    SLDataFormat_PCM format = {
        SL_DATAFORMAT_PCM,
        2,
        static_cast<SLuint32>(rate) * 1000u,
        SL_PCMSAMPLEFORMAT_FIXED_16,
        SL_PCMSAMPLEFORMAT_FIXED_16,
        SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT,
        SL_BYTEORDER_LITTLEENDIAN};
    SLDataSource src = {&loc_bq, &format};
    SLDataLocator_OutputMix loc_mix = {SL_DATALOCATOR_OUTPUTMIX, mix_obj};
    SLDataSink sink = {&loc_mix, nullptr};
    const SLInterfaceID ids[] = {SL_IID_ANDROIDSIMPLEBUFFERQUEUE, SL_IID_VOLUME};
    const SLboolean req[] = {SL_BOOLEAN_TRUE, SL_BOOLEAN_FALSE};

    if ((*engine)->CreateAudioPlayer(engine, &player_obj, &src, &sink, 2, ids,
                                     req) != SL_RESULT_SUCCESS) {
      player_obj = nullptr;
      return false;
    }
    if ((*player_obj)->Realize(player_obj, SL_BOOLEAN_FALSE) !=
            SL_RESULT_SUCCESS ||
        (*player_obj)->GetInterface(player_obj, SL_IID_PLAY, &play) !=
            SL_RESULT_SUCCESS ||
        (*player_obj)->GetInterface(player_obj, SL_IID_ANDROIDSIMPLEBUFFERQUEUE,
                                    &queue) != SL_RESULT_SUCCESS) {
      DestroyPlayer();
      return false;
    }
    (*player_obj)->GetInterface(player_obj, SL_IID_VOLUME, &volume_itf);
    if ((*queue)->RegisterCallback(queue, &Impl::QueueCallback, this) !=
        SL_RESULT_SUCCESS) {
      DestroyPlayer();
      return false;
    }
    sample_rate = rate;
    ApplyVolume();
    return true;
  }

  static void QueueCallback(SLAndroidSimpleBufferQueueItf, void* context) {
    static_cast<Impl*>(context)->OnBufferQueue();
  }

  void ApplyVolume() {
    if (volume_itf == nullptr) {
      return;
    }
    SLmillibel level = SL_MILLIBEL_MIN;
    if (volume > 0.0f) {
      const float db = 20.0f * std::log10(volume);
      level = static_cast<SLmillibel>(db * 100.0f);
      if (level > 0) {
        level = 0;
      }
    }
    (*volume_itf)->SetVolumeLevel(volume_itf, level);
  }

  void CloseFile() {
    if (fp != nullptr) {
      std::fclose(fp);
      fp = nullptr;
    }
    in_len = 0;
    in_pos = 0;
  }

  /* Decodes one frame as interleaved stereo 16-bit. False on EOF/error. */
  bool DecodeFrame(int16_t* out, int* out_samples) {
    for (;;) {
      if (fp == nullptr) {
        return false;
      }
      if (in_pos >= in_len) {
        in_len = static_cast<int>(std::fread(in_buf, 1, sizeof(in_buf), fp));
        in_pos = 0;
        if (in_len <= 0) {
          return false;
        }
      }
      int samples = mp3dec_decode_frame(&dec, in_buf + in_pos, in_len - in_pos,
                                        out, &info);
      if (info.frame_bytes > 0) {
        in_pos += info.frame_bytes;
        if (samples <= 0) {
          continue; /* ID3 tag, Xing/Info header or a skipped frame */
        }
        if (info.channels == 1) {
          for (int i = samples - 1; i >= 0; --i) {
            out[2 * i] = out[i];
            out[2 * i + 1] = out[i];
          }
        }
        *out_samples = samples;
        return true;
      }
      /* Not enough bytes for a whole frame: keep the tail and read more. */
      if (in_pos > 0) {
        std::memmove(in_buf, in_buf + in_pos, in_len - in_pos);
        in_len -= in_pos;
        in_pos = 0;
      }
      const int read = static_cast<int>(
          std::fread(in_buf + in_len, 1, sizeof(in_buf) - in_len, fp));
      if (read <= 0) {
        return false;
      }
      in_len += read;
    }
  }

  bool QueueHasRoom() {
    SLAndroidSimpleBufferQueueState state{};
    if ((*queue)->GetState(queue, &state) != SL_RESULT_SUCCESS) {
      return true; /* older implementations: assume room, Enqueue decides */
    }
    return state.count < static_cast<SLuint32>(kBuffers);
  }

  bool FillAndEnqueue() {
    if (fp == nullptr || queue == nullptr || !QueueHasRoom()) {
      return false;
    }
    int samples = 0;
    int16_t* buffer = pcm[next];
    if (!DecodeFrame(buffer, &samples)) {
      return false;
    }
    const SLuint32 bytes = static_cast<SLuint32>(samples * 2 * sizeof(int16_t));
    if ((*queue)->Enqueue(queue, buffer, bytes) != SL_RESULT_SUCCESS) {
      return false;
    }
    next = (next + 1) % kBuffers;
    return true;
  }

  void OnBufferQueue() {
    std::function<void()> finished;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (!playing.load() || paused) {
        return;
      }
      if (!FillAndEnqueue()) {
        playing.store(false);
        if (play != nullptr) {
          (*play)->SetPlayState(play, SL_PLAYSTATE_STOPPED);
        }
        CloseFile();
        finished = std::move(on_finished);
        on_finished = nullptr;
      }
    }
    if (finished) {
      finished();
    }
  }

  void StopLocked() {
    playing.store(false);
    paused = false;
    if (play != nullptr) {
      (*play)->SetPlayState(play, SL_PLAYSTATE_STOPPED);
    }
    if (queue != nullptr) {
      (*queue)->Clear(queue);
    }
    CloseFile();
    on_finished = nullptr;
  }
};

OpenslAudioOutput::OpenslAudioOutput() : impl_(new Impl()) {}

OpenslAudioOutput::~OpenslAudioOutput() = default;

const char* OpenslAudioOutput::Name() const { return "OpenSL ES (minimp3)"; }

bool OpenslAudioOutput::Available() const {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return impl_->EnsureEngine();
}

bool OpenslAudioOutput::Play(const std::string& path, float volume,
                             std::function<void()> on_finished) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->StopLocked();
  impl_->volume = volume < 0.0f ? 0.0f : (volume > 1.0f ? 1.0f : volume);

  impl_->fp = std::fopen(path.c_str(), "rb");
  if (impl_->fp == nullptr) {
    return false;
  }
  mp3dec_init(&impl_->dec);
  impl_->in_len = 0;
  impl_->in_pos = 0;

  /* First frame tells us the sample rate the OpenSL player must be built for. */
  int samples = 0;
  if (!impl_->DecodeFrame(impl_->pcm[0], &samples) ||
      !impl_->EnsurePlayer(impl_->info.hz)) {
    impl_->CloseFile();
    return false;
  }

  const SLuint32 bytes = static_cast<SLuint32>(samples * 2 * sizeof(int16_t));
  if ((*impl_->queue)->Enqueue(impl_->queue, impl_->pcm[0], bytes) !=
      SL_RESULT_SUCCESS) {
    impl_->CloseFile();
    return false;
  }
  impl_->next = 1;
  impl_->on_finished = std::move(on_finished);
  impl_->paused = false;
  impl_->playing.store(true);

  /* Pre-roll two frames so the queue cannot starve on the first callbacks. */
  impl_->FillAndEnqueue();
  impl_->FillAndEnqueue();

  (*impl_->play)->SetPlayState(impl_->play, SL_PLAYSTATE_PLAYING);
  return true;
}

void OpenslAudioOutput::Stop() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->StopLocked();
}

void OpenslAudioOutput::Pause() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->playing.load() || impl_->paused || impl_->play == nullptr) {
    return;
  }
  impl_->paused = true;
  (*impl_->play)->SetPlayState(impl_->play, SL_PLAYSTATE_PAUSED);
}

void OpenslAudioOutput::Resume() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->playing.load() || !impl_->paused || impl_->play == nullptr) {
    return;
  }
  impl_->paused = false;
  /* The queue may have drained while paused; top it up before restarting. */
  for (int i = 0; i < kBuffers; ++i) {
    if (!impl_->FillAndEnqueue()) {
      break;
    }
  }
  (*impl_->play)->SetPlayState(impl_->play, SL_PLAYSTATE_PLAYING);
}

void OpenslAudioOutput::SetVolume(float volume) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->volume = volume < 0.0f ? 0.0f : (volume > 1.0f ? 1.0f : volume);
  impl_->ApplyVolume();
}

bool OpenslAudioOutput::IsPlaying() const { return impl_->playing.load(); }

}  // namespace gttradio
