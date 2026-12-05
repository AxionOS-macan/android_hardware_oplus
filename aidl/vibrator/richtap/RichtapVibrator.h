/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <aidl/vendor/aac/hardware/richtap/vibrator/BnRichtapVibrator.h>
#include <functional>
#include "HapticsBackend.h"

namespace aidl::vendor::aac::hardware::richtap::vibrator {
class RichtapVibrator : public BnRichtapVibrator {
  public:
    explicit RichtapVibrator(std::shared_ptr<android::hardware::vibrator::HapticsBackend> backend);
    ndk::ScopedAStatus init(const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus setDynamicScale(int32_t scale, const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus setF0(int32_t f0, const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus stop(const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus setAmplitude(int32_t amplitude, const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus performHeParam(int32_t interval, int32_t amplitude, int32_t frequency,
                                    const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus off(const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus on(int32_t milliseconds, const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus perform(int32_t effect, int8_t strength,
                              const std::shared_ptr<IRichtapCallback>& callback, int32_t* result) override;
    ndk::ScopedAStatus performEnvelope(const std::vector<int32_t>& envelope, bool fast,
                                      const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus performRtp(const ndk::ScopedFileDescriptor& file,
                                 const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus performHe(int32_t loops, int32_t interval, int32_t amplitude,
                                int32_t frequency, const std::vector<int32_t>& pattern,
                                const std::shared_ptr<IRichtapCallback>& callback) override;
    ndk::ScopedAStatus setHapticParam(const std::vector<int32_t>& data, int32_t length,
                                     const std::shared_ptr<IRichtapCallback>& callback) override;
  private:
    using Backend = android::hardware::vibrator::HapticsBackend;
    const std::shared_ptr<Backend> mBackend;
    ndk::ScopedAStatus run(const std::shared_ptr<IRichtapCallback>& callback,
                           const std::function<int32_t()>& operation);
    static ndk::ScopedAStatus report(int32_t result,
                                     const std::shared_ptr<IRichtapCallback>& callback);
};
}  // namespace aidl::vendor::aac::hardware::richtap::vibrator
