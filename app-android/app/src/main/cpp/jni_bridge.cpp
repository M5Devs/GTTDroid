/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Thin JNI bridge over gtt-core and gtt-radio-plugin/core. Every call takes a
 * file descriptor (SAF / ParcelFileDescriptor / plain file) plus an operation
 * handle that can be cancelled from Kotlin; no archive is ever loaded into
 * memory. Errors are thrown as GttNativeException(code, offset, message).
 */

#include <jni.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <new>
#include <string>
#include <vector>

#include "fd_stream.h"
#include "gtt/gtt.h"
#include "gtt/gtt_audio.h"
#include "gtt/gtt_error.h"
#include "gtt/gtt_osw.h"
#include "gtt/gtt_window.h"
#include "gtt/gtt_zip.h"
#include "gttradio/config.h"
#include "gttradio/manifest.h"
#include "gttradio/playlist.h"
#include "gttradio/scanner.h"

namespace {

struct Op {
  std::atomic<bool> cancel{false};
};

Op *OpOf(jlong handle) { return reinterpret_cast<Op *>(handle); }

std::string ToStd(JNIEnv *env, jstring value) {
  if (value == nullptr) {
    return std::string();
  }
  const char *chars = env->GetStringUTFChars(value, nullptr);
  std::string out(chars != nullptr ? chars : "");
  if (chars != nullptr) {
    env->ReleaseStringUTFChars(value, chars);
  }
  return out;
}

void ThrowGtt(JNIEnv *env, const gtt_error &err) {
  jclass cls = env->FindClass("com/m5dev/gttdroid/native/GttNativeException");
  if (cls == nullptr) {
    return;
  }
  jmethodID ctor = env->GetMethodID(cls, "<init>", "(IJLjava/lang/String;)V");
  if (ctor == nullptr) {
    return;
  }
  jstring message = env->NewStringUTF(err.message);
  jobject exception = env->NewObject(cls, ctor, static_cast<jint>(err.code),
                                     static_cast<jlong>(err.offset), message);
  if (exception != nullptr) {
    env->Throw(static_cast<jthrowable>(exception));
  }
}

void ThrowMessage(JNIEnv *env, gtt_status code, const std::string &text) {
  gtt_error err{};
  gtt_error_set(&err, code, -1, "%s", text.c_str());
  ThrowGtt(env, err);
}

class JniProgress : public ProgressSink {
 public:
  JniProgress(JNIEnv *env, jobject listener) : env_(env), listener_(listener) {
    if (listener_ != nullptr) {
      cls_ = env->GetObjectClass(listener_);
      if (cls_ != nullptr) {
        mid_ = env->GetMethodID(cls_, "onProgress", "(JJ)V");
      }
    }
  }
  ~JniProgress() override {
    if (cls_ != nullptr) {
      env_->DeleteLocalRef(cls_);
    }
  }

  void OnProgress(std::int64_t done, std::int64_t total) override {
    if (listener_ == nullptr || mid_ == nullptr) {
      return;
    }
    env_->CallVoidMethod(listener_, mid_, static_cast<jlong>(done),
                         static_cast<jlong>(total));
    if (env_->ExceptionCheck()) {
      env_->ExceptionClear();
    }
  }

 private:
  JNIEnv *env_;
  jobject listener_;
  jclass cls_ = nullptr;
  jmethodID mid_ = nullptr;
};

jobjectArray NewStringArray(JNIEnv *env,
                            const std::vector<std::string> &values) {
  jclass cls = env->FindClass("java/lang/String");
  jobjectArray array =
      env->NewObjectArray(static_cast<jsize>(values.size()), cls, nullptr);
  if (array == nullptr) {
    return nullptr;
  }
  for (std::size_t i = 0; i < values.size(); ++i) {
    jstring item = env->NewStringUTF(values[i].c_str());
    env->SetObjectArrayElement(array, static_cast<jsize>(i), item);
    env->DeleteLocalRef(item);
  }
  return array;
}

jobjectArray NewRows(JNIEnv *env,
                     const std::vector<std::vector<std::string>> &rows) {
  jclass row_cls = env->FindClass("[Ljava/lang/String;");
  if (row_cls == nullptr) {
    return nullptr;
  }
  jobjectArray array =
      env->NewObjectArray(static_cast<jsize>(rows.size()), row_cls, nullptr);
  if (array == nullptr) {
    return nullptr;
  }
  for (std::size_t i = 0; i < rows.size(); ++i) {
    jobjectArray row = NewStringArray(env, rows[i]);
    env->SetObjectArrayElement(array, static_cast<jsize>(i), row);
    env->DeleteLocalRef(row);
  }
  return array;
}

jlongArray NewLongs(JNIEnv *env, const std::vector<jlong> &values) {
  jlongArray array = env->NewLongArray(static_cast<jsize>(values.size()));
  if (array != nullptr) {
    env->SetLongArrayRegion(array, 0, static_cast<jsize>(values.size()),
                            values.data());
  }
  return array;
}

std::string Number(std::int64_t value) { return std::to_string(value); }
/* found=|rate=|channels=|bitrate=|slots=|parsed=|agree=|name= */
std::string ProfileLine(const gtt_osw_profile &profile) {
  std::string out = "found=";
  out += profile.found != 0 ? "1" : "0";
  out += "|rate=" + Number(profile.sample_rate);
  out += "|channels=" + Number(profile.channels);
  out += "|bitrate=" + Number(profile.bitrate_kbps);
  out += "|slots=" + Number(static_cast<std::int64_t>(profile.slots_seen));
  out += "|parsed=" + Number(static_cast<std::int64_t>(profile.slots_parsed));
  out += "|agree=" +
         Number(static_cast<std::int64_t>(profile.slots_agreeing));
  out += "|name=" + std::string(profile.slot_name != nullptr ? profile.slot_name
                                                            : "");
  return out;
}

void ApplyTarget(gtt_osw_rebuild_options *options, jint target_rate,
                 jint target_channels) {
  if (target_rate > 0) {
    options->target_sample_rate = target_rate;
  }
  if (target_channels > 0) {
    options->target_channels = target_channels;
  }
}

/* Shared body of oswRebuild and oswRebuildFromObb. */


struct LogCapture {
  std::vector<std::string> lines;
};

void CaptureLog(void *user, gtt_log_level level, const char *message) {
  (void)level;
  LogCapture *capture = static_cast<LogCapture *>(user);
  if (capture->lines.size() < 200) {
    capture->lines.push_back(message);
  }
}

gtt_zip *OpenZip(JNIEnv *env, gtt_stream *stream, gtt_error *err) {
  gtt_zip *zip = nullptr;
  gtt_status status = gtt_zip_open(stream, 1, &zip, err);
  if (status != GTT_OK) {
    ThrowGtt(env, *err);
    return nullptr;
  }
  return zip;
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *, void *) {
  return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_m5dev_gttdroid_native_GttNative_version(JNIEnv *env, jobject) {
  return env->NewStringUTF("gtt-core " GTT_VERSION_STRING);
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_m5dev_gttdroid_native_GttNative_opCreate(JNIEnv *, jobject) {
  Op *op = new (std::nothrow) Op();
  return reinterpret_cast<jlong>(op);
}

extern "C" JNIEXPORT void JNICALL
Java_com_m5dev_gttdroid_native_GttNative_opCancel(JNIEnv *, jobject,
                                                jlong handle) {
  Op *op = OpOf(handle);
  if (op != nullptr) {
    op->cancel.store(true);
  }
}

extern "C" JNIEXPORT void JNICALL
Java_com_m5dev_gttdroid_native_GttNative_opDestroy(JNIEnv *, jobject,
                                                 jlong handle) {
  delete OpOf(handle);
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_zipList(JNIEnv *env, jobject, jint fd,
                                               jlong op_handle) {
  Op *op = OpOf(op_handle);
  gtt_error err{};
  gtt_stream *stream =
      FdStreamOpen(fd, false, op ? &op->cancel : nullptr, nullptr, &err);
  if (stream == nullptr) {
    ThrowGtt(env, err);
    return nullptr;
  }
  gtt_zip *zip = OpenZip(env, stream, &err);
  if (zip == nullptr) {
    gtt_stream_close(stream);
    return nullptr;
  }

  std::vector<std::vector<std::string>> rows;
  const size_t count = gtt_zip_count(zip);
  rows.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const gtt_zip_entry *entry = gtt_zip_entry_at(zip, i);
    if (entry == nullptr) {
      continue;
    }
    rows.push_back({entry->name, Number(entry->method),
                    Number(entry->compressed_size),
                    Number(entry->uncompressed_size), Number(entry->crc32),
                    Number(static_cast<std::int64_t>(entry->data_offset)),
                    Number(entry->flags)});
  }
  gtt_zip_close(zip);
  gtt_stream_close(stream);
  return NewRows(env, rows);
}

extern "C" JNIEXPORT jlongArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_zipReplace(
    JNIEnv *env, jobject, jint fd, jstring entry_name, jint source_fd,
    jlong size, jlong op_handle, jobject listener) {
  Op *op = OpOf(op_handle);
  std::atomic<bool> *cancel = op ? &op->cancel : nullptr;
  JniProgress progress(env, listener);
  gtt_error err{};
  const std::string name = ToStd(env, entry_name);

  gtt_stream *archive = FdStreamOpen(fd, true, cancel, nullptr, &err);
  if (archive == nullptr) {
    ThrowGtt(env, err);
    return nullptr;
  }
  gtt_stream *source = FdStreamOpen(source_fd, false, cancel, &progress, &err);
  if (source == nullptr) {
    gtt_stream_close(archive);
    ThrowGtt(env, err);
    return nullptr;
  }
  FdStreamSetProgressTotal(source, size);

  gtt_zip *zip = OpenZip(env, archive, &err);
  if (zip == nullptr) {
    gtt_stream_close(source);
    gtt_stream_close(archive);
    return nullptr;
  }
  int64_t before = 0;
  gtt_stream_size(archive, &before);
  const gtt_status status =
      gtt_zip_replace(zip, name.c_str(), source, size, &err);
  int64_t after = 0;
  gtt_stream_size(archive, &after);
  gtt_zip_close(zip);
  gtt_stream_close(source);
  gtt_stream_close(archive);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  return NewLongs(env, {after > before ? 1 : 0, before, after});
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_m5dev_gttdroid_native_GttNative_zipExtract(JNIEnv *env, jobject, jint fd,
                                                  jstring entry_name,
                                                  jint out_fd, jlong op_handle,
                                                  jobject listener) {
  Op *op = OpOf(op_handle);
  std::atomic<bool> *cancel = op ? &op->cancel : nullptr;
  JniProgress progress(env, listener);
  gtt_error err{};
  const std::string name = ToStd(env, entry_name);

  gtt_stream *archive = FdStreamOpen(fd, false, cancel, nullptr, &err);
  if (archive == nullptr) {
    ThrowGtt(env, err);
    return -1;
  }
  gtt_stream *out = FdStreamOpen(out_fd, true, cancel, &progress, &err);
  if (out == nullptr) {
    gtt_stream_close(archive);
    ThrowGtt(env, err);
    return -1;
  }
  gtt_zip *zip = OpenZip(env, archive, &err);
  if (zip == nullptr) {
    gtt_stream_close(out);
    gtt_stream_close(archive);
    return -1;
  }
  const gtt_zip_entry *entry = gtt_zip_find(zip, name.c_str());
  FdStreamSetProgressTotal(out, entry ? entry->compressed_size : 0);
  const gtt_status status = gtt_zip_extract(zip, name.c_str(), out, &err);
  int64_t written = 0;
  gtt_stream_size(out, &written);
  gtt_zip_close(zip);
  gtt_stream_close(out);
  gtt_stream_close(archive);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return -1;
  }
  return static_cast<jlong>(written);
}

extern "C" JNIEXPORT jlongArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_zipCompact(JNIEnv *env, jobject, jint fd,
                                                  jint out_fd, jlong op_handle,
                                                  jobject listener) {
  Op *op = OpOf(op_handle);
  std::atomic<bool> *cancel = op ? &op->cancel : nullptr;
  JniProgress progress(env, listener);
  gtt_error err{};

  gtt_stream *archive = FdStreamOpen(fd, false, cancel, nullptr, &err);
  if (archive == nullptr) {
    ThrowGtt(env, err);
    return nullptr;
  }
  gtt_stream *out = FdStreamOpen(out_fd, true, cancel, &progress, &err);
  if (out == nullptr) {
    gtt_stream_close(archive);
    ThrowGtt(env, err);
    return nullptr;
  }
  gtt_zip *zip = OpenZip(env, archive, &err);
  if (zip == nullptr) {
    gtt_stream_close(out);
    gtt_stream_close(archive);
    return nullptr;
  }

  int64_t input_size = 0;
  gtt_stream_size(archive, &input_size);
  int64_t estimate = 0;
  for (size_t i = 0; i < gtt_zip_count(zip); ++i) {
    const gtt_zip_entry *entry = gtt_zip_entry_at(zip, i);
    if (entry != nullptr) {
      estimate += static_cast<int64_t>(entry->compressed_size) + 30 + 46 + 128;
    }
  }
  FdStreamSetProgressTotal(out, estimate);

  const gtt_status status = gtt_zip_compact(zip, out, &err);
  int64_t output_size = 0;
  gtt_stream_size(out, &output_size);
  gtt_zip_close(zip);
  gtt_stream_close(out);
  gtt_stream_close(archive);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  return NewLongs(env, {input_size - output_size, output_size});
}

namespace {

struct OsuPair {
  gtt_stream *osw = nullptr;
  gtt_stream *idx = nullptr;
  gtt_osw *handle = nullptr;
};

bool OpenOsu(JNIEnv *env, jint fd, jint idx_fd, std::atomic<bool> *cancel,
             OsuPair *pair) {
  gtt_error err{};
  pair->osw = FdStreamOpen(fd, false, cancel, nullptr, &err);
  if (pair->osw == nullptr) {
    ThrowGtt(env, err);
    return false;
  }
  gtt_status status;
  if (idx_fd < 0) {
    /* Vanilla OBB stations carry no .osw.idx: read the ZIP directory. */
    status = gtt_osw_open_zip(pair->osw, &pair->handle, &err);
  } else {
    pair->idx = FdStreamOpen(idx_fd, false, cancel, nullptr, &err);
    if (pair->idx == nullptr) {
      gtt_stream_close(pair->osw);
      pair->osw = nullptr;
      ThrowGtt(env, err);
      return false;
    }
    status = gtt_osw_open(pair->osw, pair->idx, &pair->handle, &err);
  }
  if (status != GTT_OK) {
    gtt_stream_close(pair->idx);
    gtt_stream_close(pair->osw);
    pair->idx = nullptr;
    pair->osw = nullptr;
    ThrowGtt(env, err);
    return false;
  }
  return true;
}

void CloseOsu(OsuPair *pair) {
  if (pair->handle != nullptr) {
    gtt_osw_close(pair->handle);
    pair->handle = nullptr;
  }
  if (pair->idx != nullptr) {
    gtt_stream_close(pair->idx);
    pair->idx = nullptr;
  }
  if (pair->osw != nullptr) {
    gtt_stream_close(pair->osw);
    pair->osw = nullptr;
  }
}

}  // namespace

extern "C" JNIEXPORT jlongArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswInfo(JNIEnv *env, jobject, jint fd,
                                               jint idx_fd, jlong op_handle) {
  Op *op = OpOf(op_handle);
  OsuPair pair;
  if (!OpenOsu(env, fd, idx_fd, op ? &op->cancel : nullptr, &pair)) {
    return nullptr;
  }
  int64_t size = 0;
  gtt_stream_size(pair.osw, &size);
  const jlong layout = static_cast<jlong>(gtt_osw_layout_of(pair.handle));
  const jlong declared =
      static_cast<jlong>(gtt_osw_declared_count(pair.handle));
  const jlong count = static_cast<jlong>(gtt_osw_count(pair.handle));
  CloseOsu(&pair);
  return NewLongs(env, {layout, declared, count, size});
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswList(JNIEnv *env, jobject, jint fd,
                                               jint idx_fd, jlong op_handle) {
  Op *op = OpOf(op_handle);
  OsuPair pair;
  if (!OpenOsu(env, fd, idx_fd, op ? &op->cancel : nullptr, &pair)) {
    return nullptr;
  }
  std::vector<std::vector<std::string>> rows;
  for (size_t i = 0; i < gtt_osw_count(pair.handle); ++i) {
    const gtt_osw_entry *entry = gtt_osw_entry_at(pair.handle, i);
    if (entry == nullptr) {
      continue;
    }
    rows.push_back({entry->name,
                    Number(static_cast<std::int64_t>(entry->offset)),
                    Number(static_cast<std::int64_t>(entry->size)),
                    Number(entry->has_crc ? static_cast<std::int64_t>(entry->crc32)
                                          : -1)});
  }
  CloseOsu(&pair);
  return NewRows(env, rows);
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswPackDir(
    JNIEnv *env, jobject, jstring src_dir, jint osw_fd, jint idx_fd,
    jlong op_handle, jobject listener) {
  Op *op = OpOf(op_handle);
  std::atomic<bool> *cancel = op ? &op->cancel : nullptr;
  JniProgress progress(env, listener);
  gtt_error err{};
  const std::string folder = ToStd(env, src_dir);

  gttradio::ScanOptions scan_options;
  scan_options.recursive = true;
  scan_options.min_bytes = 512;
  const gttradio::ScanResult scan =
      gttradio::ScanFolder(folder, scan_options);
  if (!scan.ok) {
    ThrowMessage(env, GTT_ERR_NOT_FOUND, scan.error);
    return nullptr;
  }

  gtt_stream *osw_stream = FdStreamOpen(osw_fd, true, cancel, &progress, &err);
  if (osw_stream == nullptr) {
    ThrowGtt(env, err);
    return nullptr;
  }
  gtt_stream *idx_stream = FdStreamOpen(idx_fd, true, cancel, nullptr, &err);
  if (idx_stream == nullptr) {
    gtt_stream_close(osw_stream);
    ThrowGtt(env, err);
    return nullptr;
  }
  FdStreamSetProgressTotal(osw_stream, static_cast<int64_t>(scan.total_bytes));

  LogCapture capture;
  gtt_osw_pack_options options;
  gtt_osw_pack_options_init(&options);
  options.game_file_filter = 0; /* the app lets users keep their own names */
  options.log = &CaptureLog;
  options.log_user = &capture;

  const gtt_status status =
      gtt_osw_pack_dir(folder.c_str(), osw_stream, idx_stream, &options, &err);
  int64_t bytes = 0;
  gtt_stream_size(osw_stream, &bytes);
  gtt_stream_close(idx_stream);
  gtt_stream_close(osw_stream);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }

  std::vector<std::string> out;
  out.push_back("count=" + Number(static_cast<std::int64_t>(scan.tracks.size())));
  out.push_back("bytes=" + Number(bytes));
  for (const std::string &warning : capture.lines) {
    out.push_back("warning=" + warning);
  }
  return NewStringArray(env, out);
}

namespace {

/* OBB entry -> read-only window -> station handle. Nothing is extracted. */
struct ObbStation {
  gtt_stream *obb = nullptr;
  gtt_stream *window = nullptr;
  gtt_osw *osw = nullptr;
};

void CloseObbStation(ObbStation *station) {
  if (station->osw != nullptr) {
    gtt_osw_close(station->osw);
    station->osw = nullptr;
  }
  if (station->window != nullptr) {
    gtt_stream_close(station->window);
    station->window = nullptr;
  }
  if (station->obb != nullptr) {
    gtt_stream_close(station->obb);
    station->obb = nullptr;
  }
}

bool OpenObbStation(JNIEnv *env, jint obb_fd, const std::string &entry_name,
                    std::atomic<bool> *cancel, ObbStation *station) {
  gtt_error err{};
  station->obb = FdStreamOpen(obb_fd, false, cancel, nullptr, &err);
  if (station->obb == nullptr) {
    ThrowGtt(env, err);
    return false;
  }
  gtt_zip *zip = nullptr;
  gtt_status status = gtt_zip_open(station->obb, 0, &zip, &err);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    CloseObbStation(station);
    return false;
  }
  const gtt_zip_entry *entry = gtt_zip_find(zip, entry_name.c_str());
  if (entry == nullptr) {
    gtt_zip_close(zip);
    ThrowMessage(env, GTT_ERR_NOT_FOUND,
                 "the OBB no longer contains '" + entry_name + "'");
    CloseObbStation(station);
    return false;
  }
  if (entry->method != GTT_ZIP_METHOD_STORE) {
    gtt_zip_close(zip);
    ThrowMessage(env, GTT_ERR_COMPRESSED,
                 "the station is compressed inside the OBB; extract the OBB "
                 "first");
    CloseObbStation(station);
    return false;
  }
  const std::uint64_t offset = entry->data_offset;
  const std::uint64_t size = entry->compressed_size;
  gtt_zip_close(zip);
  status = gtt_stream_window_open(station->obb, offset, size, &station->window,
                                  &err);
  if (status == GTT_OK) {
    status = gtt_osw_open_zip(station->window, &station->osw, &err);
  }
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    CloseObbStation(station);
    return false;
  }
  return true;
}

std::string EstimateLine(const gtt_osw_rebuild_estimate &estimate) {
  return "osw=" + Number(static_cast<std::int64_t>(estimate.osw_bytes)) +
         "|idx=" + Number(static_cast<std::int64_t>(estimate.idx_bytes)) +
         "|replaced=" + Number(static_cast<std::int64_t>(estimate.replaced)) +
         "|entries=" + Number(static_cast<std::int64_t>(estimate.entries)) +
         "|fits=" + (estimate.fits_index != 0 ? "1" : "0") +
         "|rate=" + Number(estimate.target_sample_rate) +
         "|channels=" + Number(estimate.target_channels) +
         "|converted=" + Number(static_cast<std::int64_t>(estimate.converted)) +
         "|approximate=" + (estimate.approximate != 0 ? "1" : "0") +
         "|profile=" + (estimate.profile_found != 0 ? "1" : "0");
}

std::vector<std::string> RebuildTo(JNIEnv *env, gtt_osw *osw,
                                   const std::string &tracks_dir, jint osw_fd,
                                   jint idx_fd, jlong min_size,
                                   jboolean strip_id3, jint target_rate,
                                   jint target_channels,
                                   std::atomic<bool> *cancel,
                                   JniProgress *progress, bool *failed) {
  gtt_error err{};
  *failed = true;
  gtt_stream *osw_stream = FdStreamOpen(osw_fd, true, cancel, progress, &err);
  if (osw_stream == nullptr) {
    ThrowGtt(env, err);
    return {};
  }
  gtt_stream *idx_stream = FdStreamOpen(idx_fd, true, cancel, nullptr, &err);
  if (idx_stream == nullptr) {
    gtt_stream_close(osw_stream);
    ThrowGtt(env, err);
    return {};
  }

  std::int64_t total = 0;
  for (size_t i = 0; i < gtt_osw_count(osw); ++i) {
    const gtt_osw_entry *entry = gtt_osw_entry_at(osw, i);
    if (entry != nullptr) {
      total += static_cast<std::int64_t>(entry->size);
    }
  }
  FdStreamSetProgressTotal(osw_stream, total);

  LogCapture capture;
  gtt_osw_rebuild_options options;
  gtt_osw_rebuild_options_init(&options);
  if (min_size > 0) {
    options.replace_min_size = static_cast<std::uint64_t>(min_size);
  }
  options.strip_id3 = strip_id3 ? 1 : 0;
  ApplyTarget(&options, target_rate, target_channels);
  options.log = &CaptureLog;
  options.log_user = &capture;

  uint32_t replaced = 0;
  const gtt_status status =
      gtt_osw_rebuild(osw, tracks_dir.c_str(), osw_stream, idx_stream, &options,
                      &replaced, &err);
  std::int64_t bytes = 0;
  gtt_stream_size(osw_stream, &bytes);
  const size_t entries = gtt_osw_count(osw);
  gtt_stream_close(idx_stream);
  gtt_stream_close(osw_stream);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return {};
  }

  std::vector<std::string> out;
  out.push_back("replaced=" + Number(static_cast<std::int64_t>(replaced)));
  out.push_back("entries=" + Number(static_cast<std::int64_t>(entries)));
  out.push_back("bytes=" + Number(bytes));
  for (const std::string &warning : capture.lines) {
    out.push_back("warning=" + warning);
  }
  *failed = false;
  return out;
}

}  // namespace

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswRebuild(
    JNIEnv *env, jobject, jint src_fd, jint src_idx_fd, jstring tracks_dir,
    jint osw_fd, jint idx_fd, jlong min_size, jboolean strip_id3,
    jint target_rate, jint target_channels, jlong op_handle, jobject listener) {
  Op *op = OpOf(op_handle);
  std::atomic<bool> *cancel = op ? &op->cancel : nullptr;
  JniProgress progress(env, listener);
  OsuPair pair;
  if (!OpenOsu(env, src_fd, src_idx_fd, cancel, &pair)) {
    return nullptr;
  }

  gtt_error err{};
  gtt_stream *osw_stream = FdStreamOpen(osw_fd, true, cancel, &progress, &err);
  if (osw_stream == nullptr) {
    CloseOsu(&pair);
    ThrowGtt(env, err);
    return nullptr;
  }
  gtt_stream *idx_stream = FdStreamOpen(idx_fd, true, cancel, nullptr, &err);
  if (idx_stream == nullptr) {
    gtt_stream_close(osw_stream);
    CloseOsu(&pair);
    ThrowGtt(env, err);
    return nullptr;
  }

  int64_t total = 0;
  for (size_t i = 0; i < gtt_osw_count(pair.handle); ++i) {
    const gtt_osw_entry *entry = gtt_osw_entry_at(pair.handle, i);
    if (entry != nullptr) {
      total += static_cast<int64_t>(entry->size);
    }
  }
  FdStreamSetProgressTotal(osw_stream, total);

  LogCapture capture;
  gtt_osw_rebuild_options options;
  gtt_osw_rebuild_options_init(&options);
  options.replace_min_size = static_cast<uint64_t>(min_size);
  options.strip_id3 = strip_id3 ? 1 : 0;
  ApplyTarget(&options, target_rate, target_channels);
  options.log = &CaptureLog;
  options.log_user = &capture;

  uint32_t replaced = 0;
  const gtt_status status =
      gtt_osw_rebuild(pair.handle, ToStd(env, tracks_dir).c_str(), osw_stream,
                      idx_stream, &options, &replaced, &err);
  int64_t bytes = 0;
  gtt_stream_size(osw_stream, &bytes);
  const size_t entries = gtt_osw_count(pair.handle);
  gtt_stream_close(idx_stream);
  gtt_stream_close(osw_stream);
  CloseOsu(&pair);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }

  std::vector<std::string> out;
  out.push_back("replaced=" + Number(static_cast<std::int64_t>(replaced)));
  out.push_back("entries=" + Number(static_cast<std::int64_t>(entries)));
  out.push_back("bytes=" + Number(bytes));
  for (const std::string &warning : capture.lines) {
    out.push_back("warning=" + warning);
  }
  return NewStringArray(env, out);
}


extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_zipFindStation(JNIEnv *env, jobject,
                                                      jint fd, jstring code,
                                                      jstring extension,
                                                      jlong op_handle) {
  Op *op = OpOf(op_handle);
  std::atomic<bool> *cancel = op ? &op->cancel : nullptr;
  gtt_error err{};
  gtt_stream *stream = FdStreamOpen(fd, false, cancel, nullptr, &err);
  if (stream == nullptr) {
    ThrowGtt(env, err);
    return nullptr;
  }
  gtt_zip *zip = nullptr;
  gtt_status status = gtt_zip_open(stream, 0, &zip, &err);
  if (status != GTT_OK) {
    gtt_stream_close(stream);
    ThrowGtt(env, err);
    return nullptr;
  }

  const gtt_zip_entry *entry = gtt_zip_find_station(
      zip, ToStd(env, code).c_str(), ToStd(env, extension).c_str());
  std::vector<std::string> out;
  out.push_back(entry != nullptr ? "found=1" : "found=0");
  out.push_back("entries=" +
                Number(static_cast<std::int64_t>(gtt_zip_count(zip))));
  if (entry != nullptr) {
    out.push_back("name=" + std::string(entry->name));
    out.push_back("offset=" +
                  Number(static_cast<std::int64_t>(entry->data_offset)));
    out.push_back("size=" +
                  Number(static_cast<std::int64_t>(entry->compressed_size)));
    out.push_back("method=" + Number(entry->method));
  } else {
    /* Show what the OBB does contain, so a weird layout is diagnosable. */
    const char *samples[10];
    const size_t found = gtt_zip_collect_stream_samples(zip, samples, 10);
    for (size_t i = 0; i < found; ++i) {
      out.push_back("sample=" + std::string(samples[i]));
    }
  }
  gtt_zip_close(zip);
  gtt_stream_close(stream);
  return NewStringArray(env, out);
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswRebuildFromObb(
    JNIEnv *env, jobject, jint obb_fd, jstring entry_name, jstring tracks_dir,
    jint osw_fd, jint idx_fd, jlong min_size, jboolean strip_id3,
    jint target_rate, jint target_channels, jlong op_handle, jobject listener) {
  Op *op = OpOf(op_handle);
  std::atomic<bool> *cancel = op ? &op->cancel : nullptr;
  JniProgress progress(env, listener);
  ObbStation station;
  if (!OpenObbStation(env, obb_fd, ToStd(env, entry_name), cancel, &station)) {
    return nullptr;
  }
  bool failed = true;
  std::vector<std::string> out =
      RebuildTo(env, station.osw, ToStd(env, tracks_dir), osw_fd, idx_fd,
                min_size, strip_id3, target_rate, target_channels, cancel,
                &progress, &failed);
  CloseObbStation(&station);
  if (failed) {
    return nullptr;
  }
  return NewStringArray(env, out);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswEstimate(
    JNIEnv *env, jobject, jint fd, jint idx_fd, jstring tracks_dir,
    jlong min_size, jint target_rate, jint target_channels, jlong op_handle) {
  Op *op = OpOf(op_handle);
  OsuPair pair;
  if (!OpenOsu(env, fd, idx_fd, op ? &op->cancel : nullptr, &pair)) {
    return nullptr;
  }
  gtt_osw_rebuild_options options;
  gtt_osw_rebuild_options_init(&options);
  if (min_size > 0) {
    options.replace_min_size = static_cast<std::uint64_t>(min_size);
  }
  ApplyTarget(&options, target_rate, target_channels);
  gtt_osw_rebuild_estimate estimate{};
  gtt_error err{};
  const gtt_status status = gtt_osw_rebuild_estimate_bytes(
      pair.handle, ToStd(env, tracks_dir).c_str(), &options, &estimate, &err);
  CloseOsu(&pair);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  return env->NewStringUTF(EstimateLine(estimate).c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswEstimateFromObb(
    JNIEnv *env, jobject, jint obb_fd, jstring entry_name, jstring tracks_dir,
    jlong min_size, jint target_rate, jint target_channels, jlong op_handle) {
  Op *op = OpOf(op_handle);
  ObbStation station;
  if (!OpenObbStation(env, obb_fd, ToStd(env, entry_name),
                      op ? &op->cancel : nullptr, &station)) {
    return nullptr;
  }
  gtt_osw_rebuild_options options;
  gtt_osw_rebuild_options_init(&options);
  if (min_size > 0) {
    options.replace_min_size = static_cast<std::uint64_t>(min_size);
  }
  ApplyTarget(&options, target_rate, target_channels);
  gtt_osw_rebuild_estimate estimate{};
  gtt_error err{};
  const gtt_status status = gtt_osw_rebuild_estimate_bytes(
      station.osw, ToStd(env, tracks_dir).c_str(), &options, &estimate, &err);
  CloseObbStation(&station);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  return env->NewStringUTF(EstimateLine(estimate).c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswProfile(
                                JNIEnv *env, jobject, jint fd, jint idx_fd,
                                jlong min_size, jlong op_handle) {
  Op *op = OpOf(op_handle);
  OsuPair pair;
  if (!OpenOsu(env, fd, idx_fd, op ? &op->cancel : nullptr, &pair)) {
    return nullptr;
  }
  gtt_osw_profile profile;
  gtt_error err{};
  const gtt_status status = gtt_osw_detect_profile(
      pair.handle, static_cast<std::uint64_t>(min_size > 0 ? min_size : 0),
      &profile, &err);
  CloseOsu(&pair);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  return env->NewStringUTF(ProfileLine(profile).c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswProfileFromObb(
                                       JNIEnv *env, jobject, jint obb_fd,
                                       jstring entry_name, jlong min_size,
                                       jlong op_handle) {
  Op *op = OpOf(op_handle);
  ObbStation station;
  if (!OpenObbStation(env, obb_fd, ToStd(env, entry_name),
                      op ? &op->cancel : nullptr, &station)) {
    return nullptr;
  }
  gtt_osw_profile profile;
  gtt_error err{};
  const gtt_status status = gtt_osw_detect_profile(
      station.osw, static_cast<std::uint64_t>(min_size > 0 ? min_size : 0),
      &profile, &err);
  CloseObbStation(&station);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  return env->NewStringUTF(ProfileLine(profile).c_str());
}

extern "C" JNIEXPORT jlongArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_oswUnpack(
    JNIEnv *env, jobject, jint fd, jint idx_fd, jstring dst_dir,
    jboolean overwrite, jlong op_handle, jobject listener) {
  Op *op = OpOf(op_handle);
  (void)listener; /* per-entry progress is reported by the caller instead */
  OsuPair pair;
  if (!OpenOsu(env, fd, idx_fd, op ? &op->cancel : nullptr, &pair)) {
    return nullptr;
  }
  int64_t total = 0;
  for (size_t i = 0; i < gtt_osw_count(pair.handle); ++i) {
    const gtt_osw_entry *entry = gtt_osw_entry_at(pair.handle, i);
    if (entry != nullptr) {
      total += static_cast<int64_t>(entry->size);
    }
  }
  gtt_osw_unpack_options options;
  gtt_osw_unpack_options_init(&options);
  options.overwrite = overwrite ? 1 : 0;
  gtt_error err{};
  const gtt_status status =
      gtt_osw_unpack(pair.handle, ToStd(env, dst_dir).c_str(), &options, &err);
  const jlong count = static_cast<jlong>(gtt_osw_count(pair.handle));
  CloseOsu(&pair);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  return NewLongs(env, {count, total});
}

/*
 * Probes a track by *seeking*, not by reading a prefix: a downloader MP3 can
 * carry a megabyte of cover art before its first frame, and a fixed 4 KiB read
 * used to call those files unreadable.
 *
 * Output, pipe separated: kind|channels|rate|kbps|has_id3|is_vbr|has_frame|
 * id3_bytes|id3_tags|kind_name
 */
extern "C" JNIEXPORT jstring JNICALL
Java_com_m5dev_gttdroid_native_GttNative_audioProbe(JNIEnv *env, jobject, jint fd,
                                                    jstring file_name) {
  if (fd < 0) {
    ThrowMessage(env, GTT_ERR_INVALID_ARGUMENT, "invalid file descriptor");
    return nullptr;
  }
  (void)file_name;
  gtt_error err{};
  gtt_stream *stream = FdStreamOpen(fd, false, nullptr, nullptr, &err);
  if (stream == nullptr) {
    ThrowGtt(env, err);
    return nullptr;
  }
  int64_t size = 0;
  gtt_status status = gtt_stream_size(stream, &size);
  gtt_audio_info info{};
  if (status == GTT_OK && size > 0) {
    status = gtt_audio_scan_stream(stream, 0, static_cast<uint64_t>(size),
                                   &info, &err);
  } else if (status == GTT_OK) {
    status = gtt_error_set(&err, GTT_ERR_FORMAT, -1, "the file is empty");
  }
  gtt_stream_close(stream);
  if (status != GTT_OK) {
    ThrowGtt(env, err);
    return nullptr;
  }
  std::string out = Number(info.kind) + "|" + Number(info.channels) + "|" +
                    Number(info.sample_rate) + "|" + Number(info.bitrate_kbps) +
                    "|" + (info.has_id3 ? "1" : "0") + "|" +
                    (info.is_vbr ? "1" : "0") + "|" +
                    (info.has_frame ? "1" : "0") + "|" +
                    Number(static_cast<long long>(info.id3_bytes)) + "|" +
                    Number(info.id3_tags) + "|" + gtt_audio_kind_name(info.kind);
  return env->NewStringUTF(out.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_m5dev_gttdroid_native_GttNative_radioWriteConfig(
    JNIEnv *env, jobject, jstring path, jstring station_name, jstring folder,
    jstring icon, jint volume, jboolean shuffle, jstring playback_mode,
    jstring mode, jboolean enabled, jboolean autostart, jboolean recursive) {
  gttradio::StationConfig config;
  config.station_name = ToStd(env, station_name);
  config.folder = ToStd(env, folder);
  config.icon = ToStd(env, icon);
  config.volume = volume < 0 ? 0 : (volume > 100 ? 100 : volume);
  config.shuffle = shuffle == JNI_TRUE;
  config.enabled = enabled == JNI_TRUE;
  config.autostart = autostart == JNI_TRUE;
  config.recursive = recursive == JNI_TRUE;
  gttradio::StationMode parsed_mode = gttradio::StationMode::kCustom;
  if (gttradio::StationModeFromString(ToStd(env, mode), &parsed_mode)) {
    config.mode = parsed_mode;
  }
  gttradio::PlaybackMode playback = config.shuffle
                                        ? gttradio::PlaybackMode::kRandom
                                        : gttradio::PlaybackMode::kSequential;
  const std::string playback_text = ToStd(env, playback_mode);
  if (!playback_text.empty()) {
    gttradio::PlaybackModeFromString(playback_text, &playback);
  }
  config.playback_mode = playback;

  std::string error;
  if (!gttradio::SaveConfigFile(ToStd(env, path), config, &error)) {
    ThrowMessage(env, GTT_ERR_IO, error);
  }
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_radioReadConfig(JNIEnv *env, jobject,
                                                       jstring path) {
  gttradio::StationConfig config;
  std::vector<std::string> warnings;
  std::string error;
  if (!gttradio::LoadConfigFile(ToStd(env, path), &config, &warnings, &error)) {
    ThrowMessage(env, GTT_ERR_IO, error);
    return nullptr;
  }
  std::vector<std::string> pairs = {
      "name",      config.station_name,
      "folder",    config.folder,
      "icon",      config.icon,
      "volume",    Number(config.volume),
      "shuffle",   config.shuffle ? "1" : "0",
      "playback",  gttradio::PlaybackModeName(config.playback_mode),
      "mode",      gttradio::StationModeName(config.mode),
      "enabled",   config.enabled ? "1" : "0",
      "autostart", config.autostart ? "1" : "0",
      "recursive", config.recursive ? "1" : "0",
  };
  return NewStringArray(env, pairs);
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_radioScan(JNIEnv *env, jobject,
                                                 jstring folder,
                                                 jboolean recursive) {
  gttradio::ScanOptions options;
  options.recursive = recursive == JNI_TRUE;
  const gttradio::ScanResult result =
      gttradio::ScanFolder(ToStd(env, folder), options);
  std::vector<std::string> lines;
  if (!result.ok) {
    lines.push_back("E|" + result.error);
  } else {
    for (const gttradio::Track &track : result.tracks) {
      lines.push_back("T|" + track.path + "|" +
                      Number(static_cast<std::int64_t>(track.size)));
    }
  }
  for (const std::string &warning : result.warnings) {
    lines.push_back("W|" + warning);
  }
  return NewStringArray(env, lines);
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_m5dev_gttdroid_native_GttNative_radioRescan(
    JNIEnv *env, jobject, jstring folder, jstring manifest_path,
    jboolean recursive, jboolean write_manifest) {
  const std::string root = ToStd(env, folder);
  const std::string manifest_file = ToStd(env, manifest_path);

  gttradio::Manifest previous;
  bool have_previous = false;
  std::vector<std::string> warnings;
  std::error_code ec;
  if (!manifest_file.empty() && std::filesystem::exists(manifest_file, ec)) {
    std::string error;
    if (previous.Load(manifest_file, &warnings, &error)) {
      have_previous = true;
    } else {
      warnings.push_back(error);
    }
  }

  gttradio::ScanOptions options;
  options.recursive = recursive == JNI_TRUE;
  const gttradio::RescanResult rescan = gttradio::RescanFolder(
      root, have_previous ? &previous : nullptr, options);

  std::vector<std::string> lines;
  lines.push_back(std::string("changed=") + (rescan.Changed() ? "1" : "0"));
  lines.push_back(std::string("baseline=") + (rescan.baseline ? "1" : "0"));
  lines.push_back("added=" + Number(static_cast<std::int64_t>(rescan.diff.added.size())));
  lines.push_back("removed=" + Number(static_cast<std::int64_t>(rescan.diff.removed.size())));
  lines.push_back("modified=" + Number(static_cast<std::int64_t>(rescan.diff.modified.size())));
  for (const std::string &name : rescan.diff.added) {
    lines.push_back("A|" + name);
  }
  for (const std::string &name : rescan.diff.removed) {
    lines.push_back("R|" + name);
  }
  for (const std::string &name : rescan.diff.modified) {
    lines.push_back("M|" + name);
  }
  if (!rescan.ok) {
    lines.push_back("E|" + rescan.error);
  } else {
    for (const gttradio::Track &track : rescan.scan.tracks) {
      lines.push_back("T|" + track.path + "|" +
                      Number(static_cast<std::int64_t>(track.size)));
    }
    if (write_manifest == JNI_TRUE && !manifest_file.empty()) {
      std::string error;
      if (!rescan.manifest.Save(manifest_file, &error)) {
        warnings.push_back(error);
      }
    }
  }
  for (const std::string &warning : rescan.scan.warnings) {
    lines.push_back("W|" + warning);
  }
  for (const std::string &warning : warnings) {
    lines.push_back("W|" + warning);
  }
  return NewStringArray(env, lines);
}
