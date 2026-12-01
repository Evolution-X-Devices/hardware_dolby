/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <C2Component.h>
#include <C2Param.h>

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace aidl::android::hardware::media::bufferpool2 {
class IClientManager;
}  // namespace aidl::android::hardware::media::bufferpool2

namespace aidl::android::hardware::media::c2 {
class IComponentStore;
class IConfigurable;
}  // namespace aidl::android::hardware::media::c2

namespace android {

class DolbyC2Client {
public:
    class Interface {
    public:
        explicit Interface(
                std::shared_ptr<::aidl::android::hardware::media::c2::IConfigurable> configurable);
        ~Interface();

        c2_status_t config(
                const std::vector<C2Param*>& params,
                c2_blocking_t mayBlock,
                std::vector<std::unique_ptr<C2SettingResult>>* failures);

        c2_status_t query(
                const std::vector<C2Param*>& stackParams,
                const std::vector<C2Param::Index>& heapParamIndices,
                c2_blocking_t mayBlock,
                std::vector<std::unique_ptr<C2Param>>* heapParams) const;

        c2_status_t querySupportedValues(
                std::vector<C2FieldSupportedValuesQuery>& fields,
                c2_blocking_t mayBlock) const;

        c2_status_t querySupportedParams(
                std::vector<std::shared_ptr<C2ParamDescriptor>>* params) const;

    private:
        c2_status_t configInternal(
                const std::vector<C2Param*>& params,
                c2_blocking_t mayBlock,
                std::vector<std::unique_ptr<C2SettingResult>>* failures,
                bool allowRetry);

        std::shared_ptr<::aidl::android::hardware::media::c2::IConfigurable> mConfigurable;
    };

    // Binary-compatible public field prefix directly read/written by
    // c2.dolby.{hevc,avc}{,.sec}.dec.so (offsets 0x00 .. 0x58).
    // Do NOT add virtual methods or reorder fields above mServiceName.
    int32_t mProfile = -1;                         // 0x00
    int32_t mPixelFormat = -1;                     // 0x04
    uint32_t mReserved08 = 0;                      // 0x08
    bool mIsImplDefined = false;                   // 0x0c
    bool mIsThumbnail = false;                     // 0x0d
    uint16_t mPad0e = 0;                           // 0x0e
    uint32_t mReserved10 = 0;                      // 0x10
    std::map<uint32_t, uint32_t> mReservedMap;     // 0x18 (24 bytes)
    std::string mComponentName;                    // 0x30 (24 bytes)
    bool mBlockPoolCreated = false;                // 0x48
    uint64_t mBlockPoolId = 0;                     // 0x50
    const char* mServiceName = nullptr;            // 0x58

    DolbyC2Client(
            std::shared_ptr<::aidl::android::hardware::media::c2::IComponentStore> store,
            std::string serviceName);
    ~DolbyC2Client();

    static std::shared_ptr<DolbyC2Client> CreateFromService(const char* serviceName);

    std::string getComponent(std::string mediaType, bool isSecure, C2Component::kind_t kind);
    c2_status_t createComponent(std::string name);
    std::shared_ptr<C2ParamReflector> getParamReflector();
    void createInterface(std::shared_ptr<Interface>* intf);

    void setComponent(std::shared_ptr<C2Component> component);
    void setListener(std::shared_ptr<C2Component::Listener> listener);

    c2_status_t start();
    c2_status_t stop();
    c2_status_t drain(C2Component::drain_mode_t mode);
    c2_status_t reset();
    c2_status_t release();

    c2_status_t flush(
            C2Component::flush_mode_t mode,
            std::list<std::unique_ptr<C2Work>>* flushedWork);
    c2_status_t queue(std::list<std::unique_ptr<C2Work>>* items);

    c2_status_t createBlockPool(uint32_t allocatorId, uint64_t* blockPoolId);
    c2_status_t destroyBlockPool();

private:
    struct ComponentState;

    std::shared_ptr<::aidl::android::hardware::media::c2::IComponentStore> mStore;
    std::shared_ptr<ComponentState> mComp;
    std::shared_ptr<::aidl::android::hardware::media::bufferpool2::IClientManager> mHostPoolManager;
    std::string mServiceNameStorage;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winvalid-offsetof"
static_assert(offsetof(DolbyC2Client, mProfile) == 0x00, "ABI mismatch: mProfile");
static_assert(offsetof(DolbyC2Client, mPixelFormat) == 0x04, "ABI mismatch: mPixelFormat");
static_assert(offsetof(DolbyC2Client, mReserved08) == 0x08, "ABI mismatch: mReserved08");
static_assert(offsetof(DolbyC2Client, mIsImplDefined) == 0x0c, "ABI mismatch: mIsImplDefined");
static_assert(offsetof(DolbyC2Client, mIsThumbnail) == 0x0d, "ABI mismatch: mIsThumbnail");
static_assert(offsetof(DolbyC2Client, mReserved10) == 0x10, "ABI mismatch: mReserved10");
static_assert(offsetof(DolbyC2Client, mReservedMap) == 0x18, "ABI mismatch: mReservedMap");
static_assert(offsetof(DolbyC2Client, mComponentName) == 0x30, "ABI mismatch: mComponentName");
static_assert(offsetof(DolbyC2Client, mBlockPoolCreated) == 0x48, "ABI mismatch: mBlockPoolCreated");
static_assert(offsetof(DolbyC2Client, mBlockPoolId) == 0x50, "ABI mismatch: mBlockPoolId");
static_assert(offsetof(DolbyC2Client, mServiceName) == 0x58, "ABI mismatch: mServiceName");
#pragma clang diagnostic pop

}  // namespace android
