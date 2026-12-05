/*
 * SPDX-FileCopyrightText: 2025 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include "Vibrator.h"
#include "RichtapVibrator.h"

using aidl::android::hardware::vibrator::Vibrator;

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto backend = std::make_shared<aidl::android::hardware::vibrator::HapticsBackend>();
    CHECK(backend->ready);
    auto vib = ndk::SharedRefBase::make<Vibrator>(backend);
    auto extension = ndk::SharedRefBase::make<
            aidl::vendor::aac::hardware::richtap::vibrator::RichtapVibrator>(backend);
    // Keep the exact binder object used to attach the extension alive through registration.
    ndk::SpAIBinder binder = vib->asBinder();
    CHECK(AIBinder_setExtension(binder.get(), extension->asBinder().get()) == STATUS_OK);

    const std::string instance = std::string() + Vibrator::descriptor + "/default";
    binder_status_t status = AServiceManager_addService(binder.get(), instance.c_str());
    CHECK(status == STATUS_OK);

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // should not reach
}
