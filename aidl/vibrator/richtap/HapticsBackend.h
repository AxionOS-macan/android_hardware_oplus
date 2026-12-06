/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <cstdint>
#include <mutex>

namespace aidl::android::hardware::vibrator {

// The Android HAL and its extension share one initialized backend and this lock.
// Playback methods are called with mutex held. Library handles live for the process.
class HapticsBackend {
  public:
    HapticsBackend();
    std::mutex mutex;
    bool ready = false;
    bool liveTap = false;
    int32_t on(uint32_t ms) { return mOn(ms); }
    int32_t off() { return mOff(); }
    // Drop queued HE patterns so they don't keep playing after a stop.
    void stopHe() { if (mStopHe) mStopHe(); }
    int32_t amplitude(uint8_t value) { return mAmplitude(value); }
    int32_t perform(uint32_t effect, int32_t strength) { return mPerform(effect, strength); }
    int32_t post(const int32_t* data, int32_t size, int32_t interval, int32_t loops,
                 int32_t amplitude, int32_t frequency) {
        return mPost(data, size, interval, loops, amplitude, frequency);
    }
    bool parameter(int32_t interval, int32_t amplitude, int32_t frequency) {
        return mParameter(interval, amplitude, frequency);
    }
    int32_t envelope(const int32_t* data, uint32_t size, bool fast) {
        return mEnvelope(data, size, fast);
    }
    int32_t scale(uint8_t value) { return mScale(value); }
    int32_t f0(int32_t value) { return mF0(value); }

  private:
    int32_t (*mOn)(uint32_t) = nullptr;
    int32_t (*mOff)() = nullptr;
    bool (*mStopHe)() = nullptr;
    int32_t (*mAmplitude)(uint8_t) = nullptr;
    int32_t (*mPerform)(uint32_t, int32_t) = nullptr;
    int32_t (*mPost)(const int32_t*, int32_t, int32_t, int32_t, int32_t, int32_t) = nullptr;
    bool (*mParameter)(int32_t, int32_t, int32_t) = nullptr;
    int32_t (*mEnvelope)(const int32_t*, uint32_t, bool) = nullptr;
    int32_t (*mScale)(uint8_t) = nullptr;
    int32_t (*mF0)(int32_t) = nullptr;
};
}  // namespace aidl::android::hardware::vibrator
