/*
 * SPDX-FileCopyrightText: 2025 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Vibrator.h"

#include <cutils/properties.h>
#include <inttypes.h>
#include <log/log.h>

#include <thread>

#define RICHTAP_LIGHT_STRENGTH 69
#define RICHTAP_MEDIUM_STRENGTH 80
#define RICHTAP_STRONG_STRENGTH 150

enum vibrationMode {
    MODE_NONE,
    MODE_TIMEOUT,
    MODE_PREBAKED,
    MODE_STREAM,
};

static vibrationMode sLastMode = MODE_NONE;

namespace aidl {
namespace android {
namespace hardware {
namespace vibrator {

Vibrator::Vibrator(std::shared_ptr<HapticsBackend> backend) : mBackend(std::move(backend)) {
    if (mBackend->ready && !mBackend->liveTap) {
        mBackend->amplitude(0x7F);
    }
}

ndk::ScopedAStatus Vibrator::getCapabilities(int32_t* _aidl_return) {
    *_aidl_return = IVibrator::CAP_ON_CALLBACK | IVibrator::CAP_PERFORM_CALLBACK |
                    IVibrator::CAP_AMPLITUDE_CONTROL;
    if (mBackend->liveTap) *_aidl_return |= IVibrator::CAP_COMPOSE_EFFECTS;

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::off() {
    std::lock_guard<std::mutex> lock(mBackend->mutex);
    if (!mBackend->ready) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    mBackend->stopHe();
    int32_t ret = mBackend->off();
    if (ret) {
        ALOGE("AAC off failed: %d\n", ret);
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_SERVICE_SPECIFIC));
    }

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::on(int32_t timeoutMs,
                                const std::shared_ptr<IVibratorCallback>& callback) {
    std::lock_guard<std::mutex> lock(mBackend->mutex);
    if (!mBackend->ready) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    if (timeoutMs <= 0) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    int32_t ret = mBackend->on(timeoutMs);
    if (ret < 0) {
        ALOGE("AAC on failed: %d\n", ret);
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_SERVICE_SPECIFIC));
    }

    if (callback != nullptr) {
        std::thread([=] {
            usleep(ret * 1000);
            callback->onComplete();
        }).detach();
    }

    sLastMode = MODE_TIMEOUT;
    return ndk::ScopedAStatus::ok();
}

std::optional<uint32_t> mapEffectToPrebakedId(Effect effect) {
    switch (effect) {
        case Effect::CLICK:
            return 0x3008;
        case Effect::DOUBLE_CLICK:
            return 0x1001;
        case Effect::TICK:
            return 0x3003;
        case Effect::THUD:
            return 0x3003;
        case Effect::POP:
            return 0x3003;
        case Effect::HEAVY_CLICK:
            return 0x3007;

        default:
            return static_cast<uint32_t>(effect) + 0x1000;
    }
}

// LiveTap's built-in prebaked ids are long effects, not clicks, so play the same
// RichTap HE1 transients the framework sends through the extension instead.
static std::vector<int32_t> getLiveTapPattern(Effect effect) {
    auto transient = [](int32_t frequency) {
        std::vector<int32_t> pattern(18, 0);
        pattern[0] = 1;
        pattern[1] = 0x1001;
        pattern[3] = 100;
        pattern[4] = frequency;
        return pattern;
    };
    switch (effect) {
        case Effect::CLICK:
        case Effect::THUD:
        case Effect::POP:
            return transient(50);
        case Effect::TICK:
        case Effect::HEAVY_CLICK:
            return transient(57);
        case Effect::DOUBLE_CLICK:
            return {1, 0x1001, 0, 100, 80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                    0x1001, 70, 100, 80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        case Effect::TEXTURE_TICK:
            return {1, 0x1001, 0, 50, 33, 29, 0, 0, 0, 12, 59, 0, 22, 75, -21, 29, 0, 0,
                    0x1001, 30, 100, 30, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        default:
            return {};
    }
}

// Matches the framework's conservative estimate: each transient takes 30 ms.
static int32_t getLiveTapPatternDuration(const std::vector<int32_t>& pattern) {
    int32_t duration = 0;
    for (size_t event = 1; event + 16 < pattern.size(); event += 17) {
        int32_t length = pattern[event] == 0x1000 ? pattern[event + 4] : 30;
        duration = std::max(duration, pattern[event + 1] + length);
    }
    return duration;
}

ndk::ScopedAStatus Vibrator::performLiveTap(Effect effect, EffectStrength es,
                                            const std::shared_ptr<IVibratorCallback>& callback,
                                            int32_t* _aidl_return) {
    int32_t amplitude;
    switch (es) {
        case EffectStrength::LIGHT:
            amplitude = 150;
            break;
        case EffectStrength::MEDIUM:
            amplitude = 200;
            break;
        case EffectStrength::STRONG:
            amplitude = 250;
            break;
        default:
            return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
    }
    std::vector<int32_t> pattern = getLiveTapPattern(effect);
    if (pattern.empty())
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));

    std::lock_guard<std::mutex> lock(mBackend->mutex);
    if (!mBackend->ready) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    int32_t ret = mBackend->post(pattern.data(), pattern.size(), 0, 1, amplitude, 0);
    if (ret < 0) {
        ALOGE("LiveTap HE effect %d failed: %d", static_cast<int>(effect), ret);
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_SERVICE_SPECIFIC));
    }
    int32_t duration = std::max(ret, getLiveTapPatternDuration(pattern));

    if (callback != nullptr) {
        std::thread([=] {
            usleep(duration * 1000);
            callback->onComplete();
        }).detach();
    }
    *_aidl_return = duration;
    sLastMode = MODE_PREBAKED;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::perform(Effect effect, EffectStrength es,
                                     const std::shared_ptr<IVibratorCallback>& callback,
                                     int32_t* _aidl_return) {
    int32_t strength;

    if (mBackend->liveTap) return performLiveTap(effect, es, callback, _aidl_return);

    if (effect < Effect::CLICK || effect > Effect::HEAVY_CLICK)
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));

    switch (es) {
        case EffectStrength::LIGHT:
            strength = RICHTAP_LIGHT_STRENGTH;
            break;
        case EffectStrength::MEDIUM:
            strength = mBackend->liveTap ? 89 : RICHTAP_MEDIUM_STRENGTH;
            break;
        case EffectStrength::STRONG:
            strength = mBackend->liveTap ? 99 : RICHTAP_STRONG_STRENGTH;
            break;
        default:
            return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
    }

    std::lock_guard<std::mutex> lock(mBackend->mutex);
    if (!mBackend->ready) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    if (!mBackend->liveTap && sLastMode == MODE_STREAM)
        mBackend->amplitude(0xFF);

    auto mappedEffect = mBackend->liveTap ? static_cast<uint32_t>(effect) + 0x1000
                                          : mapEffectToPrebakedId(effect);
    if (!mappedEffect.has_value()) {
        ALOGE("Unsupported effect: %d", static_cast<int>(effect));
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
    }

    ALOGD("Performing effect_id=0x%x (mapped from %d), strength=%d",
          mappedEffect.value(), static_cast<int>(effect), strength);

    int32_t ret = mBackend->perform(mappedEffect.value(), strength);

    if (ret < 0) {
        ALOGE("AAC perform failed: %d\n", ret);
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_SERVICE_SPECIFIC));
    }

    if (callback != nullptr) {
        std::thread([=] {
            usleep(ret * 1000);
            callback->onComplete();
        }).detach();
    }

    *_aidl_return = ret;

    sLastMode = MODE_PREBAKED;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getSupportedEffects(std::vector<Effect>* _aidl_return) {
    *_aidl_return = {Effect::CLICK, Effect::DOUBLE_CLICK, Effect::TICK,
                     Effect::THUD,  Effect::POP,          Effect::HEAVY_CLICK};
    if (mBackend->liveTap) _aidl_return->push_back(Effect::TEXTURE_TICK);

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::setAmplitude(float amplitude) {
    if (!(amplitude > 0.0f && amplitude <= 1.0f))
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    uint8_t tmp = static_cast<uint8_t>(amplitude * 0xff);

    std::lock_guard<std::mutex> lock(mBackend->mutex);
    if (!mBackend->ready) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    int32_t ret = mBackend->amplitude(tmp);
    if (ret) {
        ALOGE("AAC set amplitude failed: %d\n", ret);
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_SERVICE_SPECIFIC));
    }

    sLastMode = MODE_STREAM;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::setExternalControl(bool enabled __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

static constexpr int32_t kLiveTapCompositionDelayMax = 1000;
static constexpr int32_t kLiveTapCompositionSizeMax = 16;  // HE1 event limit
static constexpr int32_t kLiveTapTransientDuration = 30;
static constexpr int32_t kLiveTapSpinDuration = 43;
// Matches the MEDIUM prebaked gain, so a scale 1.0 primitive feels like a MEDIUM tap.
static constexpr int32_t kLiveTapCompositionAmplitude = 200;

ndk::ScopedAStatus Vibrator::getCompositionDelayMax(int32_t* maxDelayMs) {
    if (!mBackend->liveTap)
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
    *maxDelayMs = kLiveTapCompositionDelayMax;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getCompositionSizeMax(int32_t* maxSize) {
    if (!mBackend->liveTap)
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
    *maxSize = kLiveTapCompositionSizeMax;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getSupportedPrimitives(std::vector<CompositePrimitive>* supported) {
    if (mBackend->liveTap) {
        *supported = {CompositePrimitive::NOOP, CompositePrimitive::CLICK,
                      CompositePrimitive::THUD, CompositePrimitive::SPIN,
                      CompositePrimitive::LIGHT_TICK, CompositePrimitive::LOW_TICK};
    }
    return ndk::ScopedAStatus::ok();
}

static int32_t getLiveTapPrimitiveDuration(CompositePrimitive primitive) {
    switch (primitive) {
        case CompositePrimitive::NOOP:
            return 0;
        case CompositePrimitive::CLICK:
        case CompositePrimitive::THUD:
        case CompositePrimitive::LIGHT_TICK:
        case CompositePrimitive::LOW_TICK:
            return kLiveTapTransientDuration;
        case CompositePrimitive::SPIN:
            return kLiveTapSpinDuration;
        default:
            return -1;
    }
}

ndk::ScopedAStatus Vibrator::getPrimitiveDuration(CompositePrimitive primitive,
                                                  int32_t* durationMs) {
    int32_t duration = mBackend->liveTap ? getLiveTapPrimitiveDuration(primitive) : -1;
    if (duration < 0)
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
    *durationMs = duration;
    return ndk::ScopedAStatus::ok();
}

// Appends one HE1 event (17 ints) for a primitive starting at time ms.
static void appendLiveTapPrimitive(std::vector<int32_t>& pattern, CompositePrimitive primitive,
                                   int32_t time, int32_t intensity) {
    std::vector<int32_t> event(17, 0);
    event[1] = time;
    event[2] = intensity;
    switch (primitive) {
        case CompositePrimitive::SPIN:
            // Short continuous swell, like MSDL's SPIN waveform fallback (40 -> 80 -> 40).
            event[0] = 0x1000;
            event[3] = 50;
            event[4] = kLiveTapSpinDuration;
            event[5] = 0;  event[6] = 50;   event[7] = 0;
            event[8] = 20; event[9] = 100;  event[10] = 0;
            event[11] = 23; event[12] = 50; event[13] = 0;
            event[14] = kLiveTapSpinDuration; event[15] = 0; event[16] = 0;
            break;
        case CompositePrimitive::LOW_TICK:
            event[0] = 0x1001;
            event[3] = 20;
            break;
        case CompositePrimitive::LIGHT_TICK:
            event[0] = 0x1001;
            event[3] = 57;
            break;
        default:  // CLICK, THUD
            event[0] = 0x1001;
            event[3] = 50;
            break;
    }
    pattern.insert(pattern.end(), event.begin(), event.end());
}

ndk::ScopedAStatus Vibrator::compose(const std::vector<CompositeEffect>& composite,
                                     const std::shared_ptr<IVibratorCallback>& callback) {
    if (!mBackend->liveTap)
        return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
    if (composite.empty() || composite.size() > kLiveTapCompositionSizeMax)
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);

    // CompositeEffect::delayMs is the pause after the previous primitive ends.
    std::vector<int32_t> pattern = {1};
    int32_t time = 0;
    for (const auto& effect : composite) {
        int32_t duration = getLiveTapPrimitiveDuration(effect.primitive);
        if (duration < 0)
            return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
        if (effect.delayMs < 0 || effect.delayMs > kLiveTapCompositionDelayMax ||
            !(effect.scale >= 0.0f && effect.scale <= 1.0f))
            return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);

        time += effect.delayMs;
        int32_t intensity = static_cast<int32_t>(effect.scale * 100.0f + 0.5f);
        if (effect.primitive != CompositePrimitive::NOOP && intensity > 0) {
            appendLiveTapPrimitive(pattern, effect.primitive, time, intensity);
        }
        time += duration;
    }

    std::lock_guard<std::mutex> lock(mBackend->mutex);
    if (!mBackend->ready) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    if (pattern.size() > 1) {
        int32_t ret = mBackend->post(pattern.data(), pattern.size(), 0, 1,
                                     kLiveTapCompositionAmplitude, 0);
        if (ret < 0) {
            ALOGE("LiveTap HE composition failed: %d", ret);
            return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_SERVICE_SPECIFIC));
        }
    }

    if (callback != nullptr) {
        std::thread([=] {
            usleep(time * 1000);
            callback->onComplete();
        }).detach();
    }
    sLastMode = MODE_PREBAKED;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Vibrator::getSupportedAlwaysOnEffects(
        std::vector<Effect>* _aidl_return __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::alwaysOnEnable(int32_t id __unused, Effect effect __unused,
                                            EffectStrength strength __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::alwaysOnDisable(int32_t id __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getResonantFrequency(float* resonantFreqHz __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getQFactor(float* qFactor __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getFrequencyResolution(float* freqResolutionHz __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getFrequencyMinimum(float* freqMinimumHz __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getBandwidthAmplitudeMap(std::vector<float>* _aidl_return __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getPwlePrimitiveDurationMax(int32_t* durationMs __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getPwleCompositionSizeMax(int32_t* maxSize __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::getSupportedBraking(std::vector<Braking>* supported __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

ndk::ScopedAStatus Vibrator::composePwle(const std::vector<PrimitivePwle>& composite __unused,
                                         const std::shared_ptr<IVibratorCallback>& callback
                                                 __unused) {
    return ndk::ScopedAStatus(AStatus_fromExceptionCode(EX_UNSUPPORTED_OPERATION));
}

}  // namespace vibrator
}  // namespace hardware
}  // namespace android
}  // namespace aidl
