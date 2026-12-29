#
# GTTDroid - gtt-radio-plugin (AML adapter)
# Copyright (C) 2026 GTTDroid contributors
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Build with the Android NDK:
#   ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk \
#             NDK_APPLICATION_MK=Application.mk
#
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_CPP_EXTENSION := .cpp .cc

ifeq ($(TARGET_ARCH_ABI),armeabi-v7a)
    LOCAL_MODULE := gttradio
else
    LOCAL_MODULE := gttradio64
endif

LOCAL_SRC_FILES := \
    src/main.cpp \
    src/aml_audio_output.cpp \
    src/gtasa_hooks.cpp \
    src/opensl_output.cpp \
    src/minimp3_impl.cpp \
    include/mod/logger.cpp \
    ../core/src/config.cpp \
    ../core/src/ini.cpp \
    ../core/src/manifest.cpp \
    ../core/src/paths.cpp \
    ../core/src/player.cpp \
    ../core/src/playlist.cpp \
    ../core/src/scanner.cpp \
    ../core/src/version.cpp

LOCAL_C_INCLUDES := \
    $(LOCAL_PATH)/include \
    $(LOCAL_PATH)/third_party/minimp3 \
    $(LOCAL_PATH)/../core/include

LOCAL_CPPFLAGS += -std=c++17 -Os -DNDEBUG -fexceptions -frtti
# Hide everything except the JNIEXPORT entry points AML looks up with dlsym.
LOCAL_CPPFLAGS += -fvisibility=hidden -fvisibility-inlines-hidden
LOCAL_CPPFLAGS += -ffunction-sections -fdata-sections
LOCAL_LDFLAGS += -Wl,--gc-sections
# Keep the vendored AML logger free of its bundled stb_sprintf.
LOCAL_CPPFLAGS += -DDONT_USE_STB -DDONT_IMPLEMENT_STB
LOCAL_LDLIBS += -llog -lOpenSLES

# JNIEXPORT keeps OnModLoad/__GetModInfo visible for AML's dlsym lookups.
include $(BUILD_SHARED_LIBRARY)
