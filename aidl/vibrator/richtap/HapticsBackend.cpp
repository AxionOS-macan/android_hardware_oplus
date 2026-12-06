/* SPDX-License-Identifier: Apache-2.0 */
#include "HapticsBackend.h"

#include <dlfcn.h>
#include <log/log.h>
#include <cstdlib>
#include <cstring>

#include "aac_vibra_function.h"

#ifndef OPLUS_VIBRATOR_DEFAULT_LIVETAP
#define OPLUS_VIBRATOR_DEFAULT_LIVETAP 0
#endif

namespace aidl::android::hardware::vibrator {
HapticsBackend::HapticsBackend() {
    const char* requested = std::getenv("OPLUS_VIBRATOR_BACKEND");
    liveTap = requested ? std::strcmp(requested, "livetap") == 0 : OPLUS_VIBRATOR_DEFAULT_LIVETAP;
    if (requested && std::strcmp(requested, "aac") && !liveTap) {
        ALOGE("Unknown OPLUS_VIBRATOR_BACKEND: %s", requested);
        return;
    }
    int32_t result;
    if (liveTap) {
        void* library = dlopen("libsivibrator.so", RTLD_NOW | RTLD_LOCAL);
        if (!library) {
            ALOGE("LiveTap load failed: %s", dlerror());
            return;
        }
#define LOAD(member, symbol) \
        member = reinterpret_cast<decltype(member)>(dlsym(library, symbol)); \
        if (!member) { ALOGE("Missing LiveTap symbol: %s", symbol); return; }
        LOAD(mOn, "si_vibra_looper_on");
        LOAD(mOff, "si_vibra_off");
        LOAD(mAmplitude, "si_vibra_setAmplitude");
        LOAD(mPerform, "si_vibra_looper_prebaked_effect");
        LOAD(mPost, "si_vibra_looper_post");
        LOAD(mParameter, "si_vibra_looper_performParam");
        LOAD(mEnvelope, "si_vibra_looper_envelope");
        LOAD(mScale, "si_vibra_dynamic_scale");
        LOAD(mF0, "si_vibra_setting_f0");
        mStopHe = reinterpret_cast<decltype(mStopHe)>(
                dlsym(library, "si_vibra_looper_stopPerformHe"));
        int (*initialize)() = nullptr;
        void (*start)() = nullptr;
        LOAD(initialize, "si_vibra_init");
        LOAD(start, "si_vibra_looper_start");
#undef LOAD
        result = initialize();
        if (!result) start();
    } else {
        mOn = aac_vibra_looper_on;
        mOff = aac_vibra_off;
        mStopHe = aac_vibra_looper_stopPerformHe;
        mAmplitude = aac_vibra_setAmplitude;
        mPerform = aac_vibra_looper_prebaked_effect;
        mPost = aac_vibra_looper_post;
        mParameter = aac_vibra_looper_performParam;
        mEnvelope = aac_vibra_looper_envelope;
        mScale = aac_vibra_dynamic_scale;
        mF0 = aac_vibra_setting_f0;
        uint32_t type = 0;
        result = aac_vibra_init(&type);
        if (!result) aac_vibra_looper_start();
    }
    ready = result == 0;
    ALOGI("%s backend initialization: %d", liveTap ? "LiveTap" : "AAC", result);
}
}  // namespace aidl::android::hardware::vibrator
