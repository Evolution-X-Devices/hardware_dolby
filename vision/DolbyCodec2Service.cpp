/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "dolbycodec2"

#include <C2Component.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <binder/ProcessState.h>
#include <codec2/aidl/ComponentStore.h>
#include <log/log.h>

#include <csignal>
#include <memory>
#include <string>

namespace android {
std::shared_ptr<C2ComponentStore> GetCodec2DolbyComponentStore();
}  // namespace android

int main() {
    signal(SIGPIPE, SIG_IGN);

    // Keep vndbinder active for EGL / gralloc / vendor HAL clients used by libdolbyvision.
    android::ProcessState::initWithDriver("/dev/vndbinder");
    android::ProcessState::self()->startThreadPool();

    ABinderProcess_setThreadPoolMaxThreadCount(8);
    ABinderProcess_startThreadPool();

    std::shared_ptr<C2ComponentStore> dolbyStore = android::GetCodec2DolbyComponentStore();
    if (!dolbyStore) {
        ALOGE("GetCodec2DolbyComponentStore() returned null");
        return 1;
    }

    using ::aidl::android::hardware::media::c2::IComponentStore;
    using ::aidl::android::hardware::media::c2::utils::ComponentStore;

    std::shared_ptr<IComponentStore> store =
            ::ndk::SharedRefBase::make<ComponentStore>(std::move(dolbyStore));
    if (!store) {
        ALOGE("Failed to instantiate AIDL ComponentStore for Dolby Vision");
        return 1;
    }

    const std::string serviceName = std::string(IComponentStore::descriptor) + "/dolby";
    binder_exception_t ex = AServiceManager_addService(
            store->asBinder().get(), serviceName.c_str());
    if (ex != EX_NONE) {
        ALOGE("Failed to register %s (ex=%d)", serviceName.c_str(), ex);
        return 1;
    }

    ALOGI("Registered %s", serviceName.c_str());
    ABinderProcess_joinThreadPool();
    return 0;
}
