/* SPDX-License-Identifier: Apache-2.0 */
#include "RichtapVibrator.h"
#include <cerrno>
#include <log/log.h>

namespace aidl::vendor::aac::hardware::richtap::vibrator {
RichtapVibrator::RichtapVibrator(std::shared_ptr<Backend> backend) : mBackend(std::move(backend)) {}

ndk::ScopedAStatus RichtapVibrator::report(int32_t result,
                                         const std::shared_ptr<IRichtapCallback>& callback) {
    // RichTap callbacks acknowledge command handling; command ids aren't playback durations.
    const int32_t status = result >= 0 ? 1 : result == -ENOTSUP ? 3 : result == -EINVAL ? 4 : 2;
    if (callback) {
        auto sent = callback->onCallback(status);
        if (!sent.isOk()) ALOGW("RichTap callback failed: %s", sent.getDescription().c_str());
    }
    if (result >= 0) return ndk::ScopedAStatus::ok();
    if (result == -EINVAL) return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    if (result == -ENOTSUP) return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    return ndk::ScopedAStatus::fromServiceSpecificError(result);
}

ndk::ScopedAStatus RichtapVibrator::run(const std::shared_ptr<IRichtapCallback>& callback,
                                      const std::function<int32_t()>& operation) {
    int32_t result;
    {
        std::lock_guard<std::mutex> lock(mBackend->mutex);
        result = mBackend->ready ? operation() : -ENODEV;
    }
    return report(result, callback);
}

ndk::ScopedAStatus RichtapVibrator::init(const std::shared_ptr<IRichtapCallback>& callback) {
    // The Android vibrator and extension are initialized together, once, at service startup.
    return run(callback, [] { return 0; });
}
ndk::ScopedAStatus RichtapVibrator::on(int32_t ms, const std::shared_ptr<IRichtapCallback>& callback) {
    if (ms <= 0) return report(-EINVAL, callback);
    return run(callback, [&] { return mBackend->on(ms); });
}
ndk::ScopedAStatus RichtapVibrator::off(const std::shared_ptr<IRichtapCallback>& callback) {
    return run(callback, [&] {
        mBackend->stopHe();
        return mBackend->off();
    });
}
ndk::ScopedAStatus RichtapVibrator::stop(const std::shared_ptr<IRichtapCallback>& callback) {
    // off cancels all playback modes, including on(), envelopes, and patterns.
    return off(callback);
}
ndk::ScopedAStatus RichtapVibrator::setAmplitude(int32_t amplitude,
                                               const std::shared_ptr<IRichtapCallback>& callback) {
    if (amplitude < 0 || amplitude > 255) return report(-EINVAL, callback);
    return run(callback, [&] { return mBackend->amplitude(amplitude); });
}
ndk::ScopedAStatus RichtapVibrator::setDynamicScale(int32_t scale,
                                                  const std::shared_ptr<IRichtapCallback>& callback) {
    if (scale < 0 || scale > 100) return report(-EINVAL, callback);
    return run(callback, [&] { return mBackend->scale(scale); });
}
ndk::ScopedAStatus RichtapVibrator::setF0(int32_t f0,
                                        const std::shared_ptr<IRichtapCallback>& callback) {
    if (f0 <= 0) return report(-EINVAL, callback);
    return run(callback, [&] { return mBackend->f0(f0); });
}
ndk::ScopedAStatus RichtapVibrator::perform(int32_t effect, int8_t strength,
                                          const std::shared_ptr<IRichtapCallback>& callback,
                                          int32_t* result) {
    *result = 0;
    if (effect < 0x1000 || effect > 0x1280) return report(-EINVAL, callback);
    return run(callback, [&] {
        // AIDL byte is signed; AOSPA sends unsigned 150/200/250. Both libraries use 0..100.
        int32_t scale = (static_cast<uint8_t>(strength) * 100 + 127) / 255;
        int32_t value = mBackend->perform(effect, scale);
        if (value >= 0) *result = value;
        return value;
    });
}
ndk::ScopedAStatus RichtapVibrator::performHe(int32_t loops, int32_t interval, int32_t amplitude,
                                            int32_t frequency, const std::vector<int32_t>& pattern,
                                            const std::shared_ptr<IRichtapCallback>& callback) {
    if (loops <= 0 || interval < 0 || amplitude < 0 || amplitude > 255 || frequency < -100 ||
        frequency > 100 || pattern.empty() || pattern.size() > 65536)
        return report(-EINVAL, callback);
    if (pattern[0] == 1) {
        if (pattern.size() < 18 || pattern.size() > 1 + 16 * 17 ||
            (pattern.size() - 1) % 17 != 0)
            return report(-EINVAL, callback);
        for (size_t i = 1; i < pattern.size(); i += 17) {
            if ((pattern[i] != 0x1000 && pattern[i] != 0x1001) || pattern[i + 1] < 0 ||
                pattern[i + 1] > 50000 || pattern[i + 2] < 0 || pattern[i + 2] > 100 ||
                pattern[i + 3] < 0 || pattern[i + 3] > 100)
                return report(-EINVAL, callback);
            if (pattern[i] == 0x1000) {
                const int32_t duration = pattern[i + 4];
                if (duration <= 0 || duration > 5000) return report(-EINVAL, callback);
                int32_t previousTime = -1;
                for (size_t point = i + 5; point < i + 17; point += 3) {
                    if (pattern[point] < previousTime || pattern[point] > duration ||
                        pattern[point + 1] < 0 || pattern[point + 1] > 100 ||
                        pattern[point + 2] < -100 || pattern[point + 2] > 100)
                        return report(-EINVAL, callback);
                    previousTime = pattern[point];
                }
                if (pattern[i + 5] != 0 || previousTime != duration)
                    return report(-EINVAL, callback);
            }
        }
    } else {
        // HE2 requires a separate variable-length parser before exposing it to the native library.
        return report(-ENOTSUP, callback);
    }
    return run(callback, [&] {
        return mBackend->post(pattern.data(), pattern.size(), interval, loops, amplitude, frequency);
    });
}
ndk::ScopedAStatus RichtapVibrator::performHeParam(int32_t interval, int32_t amplitude,
                                                 int32_t frequency,
                                                 const std::shared_ptr<IRichtapCallback>& callback) {
    if (interval < -1 || amplitude < -1 || amplitude > 255 || frequency < -100 || frequency > 100)
        return report(-EINVAL, callback);
    if (interval == 0 && amplitude == 0 && frequency == 0) return off(callback);
    return run(callback, [&] { return mBackend->parameter(interval, amplitude, frequency) ? 0 : -EIO; });
}
ndk::ScopedAStatus RichtapVibrator::performEnvelope(const std::vector<int32_t>& envelope, bool fast,
                                                  const std::shared_ptr<IRichtapCallback>& callback) {
    // The RichTap envelope ABI consumes four time/amplitude/frequency control points.
    if (envelope.size() != 12) return report(-EINVAL, callback);
    for (size_t i = 0; i < envelope.size(); i += 3) {
        if (envelope[i] < 0 || envelope[i] > 50000 ||
            (i && envelope[i] < envelope[i - 3]) || envelope[i + 1] < 0 ||
            envelope[i + 1] > 100 || envelope[i + 2] < 0 || envelope[i + 2] > 100)
            return report(-EINVAL, callback);
    }
    return run(callback, [&] { return mBackend->envelope(envelope.data(), envelope.size(), fast); });
}
ndk::ScopedAStatus RichtapVibrator::performRtp(const ndk::ScopedFileDescriptor&,
                                            const std::shared_ptr<IRichtapCallback>& callback) {
    // File ownership in the asynchronous proprietary RTP API is not validated yet.
    return report(-ENOTSUP, callback);
}
ndk::ScopedAStatus RichtapVibrator::setHapticParam(const std::vector<int32_t>& data, int32_t length,
                                                const std::shared_ptr<IRichtapCallback>& callback) {
    if (length <= 0 || static_cast<size_t>(length) != data.size()) return report(-EINVAL, callback);
    // Do not report success for tuning commands that this implementation has not applied.
    return report(-ENOTSUP, callback);
}
}  // namespace aidl::vendor::aac::hardware::richtap::vibrator
