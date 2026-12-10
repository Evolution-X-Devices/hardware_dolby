/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "DolbyC2Client"

#include "DolbyC2Client.h"

#include <C2PlatformSupport.h>
#include <aidl/android/hardware/media/bufferpool2/IClientManager.h>
#include <aidl/android/hardware/media/c2/BnComponentListener.h>
#include <aidl/android/hardware/media/c2/IComponent.h>
#include <aidl/android/hardware/media/c2/IComponentInterface.h>
#include <aidl/android/hardware/media/c2/IComponentStore.h>
#include <aidl/android/hardware/media/c2/IConfigurable.h>
#include <android/binder_auto_utils.h>
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <bufferpool2/ClientManager.h>
#include <codec2/aidl/BufferTypes.h>
#include <codec2/aidl/ParamTypes.h>
#include <log/log.h>

#include <cstring>
#include <limits>
#include <mutex>

namespace android {

namespace c2_aidl = ::aidl::android::hardware::media::c2;
namespace bp2_aidl = ::aidl::android::hardware::media::bufferpool2;

namespace {

c2_status_t getC2Status(const ::ndk::ScopedAStatus& transStatus, const char* method) {
    if (!transStatus.isOk()) {
        if (transStatus.getExceptionCode() == EX_SERVICE_SPECIFIC) {
            c2_status_t status = static_cast<c2_status_t>(transStatus.getServiceSpecificError());
            ALOGD("%s: service error %d", method, status);
            return status;
        }
        if (transStatus.getExceptionCode() == EX_UNSUPPORTED_OPERATION) {
            ALOGD("%s: unsupported operation", method);
            return C2_OMITTED;
        }
        ALOGE("%s: binder transaction failed (%s)", method, transStatus.getDescription().c_str());
        return C2_CORRUPTED;
    }
    return C2_OK;
}

class AidlParamReflector : public C2ParamReflector {
public:
    explicit AidlParamReflector(std::shared_ptr<c2_aidl::IComponentStore> store)
        : mStore(std::move(store)) {}

    std::unique_ptr<C2StructDescriptor> describe(C2Param::CoreIndex coreIndex) const override {
        if (!mStore) {
            return nullptr;
        }
        std::vector<c2_aidl::StructDescriptor> aidlDesc;
        ::ndk::ScopedAStatus transStatus =
                mStore->getStructDescriptors({static_cast<int32_t>(coreIndex.coreIndex())},
                                             &aidlDesc);
        if (getC2Status(transStatus, "getStructDescriptors") != C2_OK || aidlDesc.empty()) {
            return nullptr;
        }
        std::unique_ptr<C2StructDescriptor> desc;
        if (!c2_aidl::utils::FromAidl(&desc, aidlDesc[0])) {
            ALOGE("describe: FromAidl failed for index 0x%x", coreIndex.coreIndex());
            return nullptr;
        }
        return desc;
    }

private:
    std::shared_ptr<c2_aidl::IComponentStore> mStore;
};

}  // namespace

struct DolbyC2Client::ComponentState {
    struct AidlListener : public c2_aidl::BnComponentListener {
        std::weak_ptr<ComponentState> state;

        ::ndk::ScopedAStatus onWorkDone(const c2_aidl::WorkBundle& workBundle) override {
            std::shared_ptr<ComponentState> comp = state.lock();
            if (!comp) {
                return ::ndk::ScopedAStatus::ok();
            }

            std::list<std::unique_ptr<C2Work>> workItems;
            if (!c2_aidl::utils::FromAidl(&workItems, workBundle)) {
                ALOGE("onWorkDone: corrupted WorkBundle");
                return ::ndk::ScopedAStatus::ok();
            }

            {
                std::lock_guard<std::mutex> lock(comp->workMutex);
                for (const std::unique_ptr<C2Work>& work : workItems) {
                    if (!work) {
                        continue;
                    }
                    bool incomplete = !work->worklets.empty() && work->worklets.back() &&
                                      (work->worklets.back()->output.flags &
                                       C2FrameData::FLAG_INCOMPLETE) != 0;
                    if (incomplete) {
                        continue;
                    }
                    uint64_t frameIndex = work->input.ordinal.frameIndex.peeku();
                    for (auto it = comp->pendingWork.begin(); it != comp->pendingWork.end(); ++it) {
                        if (*it && (*it)->input.ordinal.frameIndex.peeku() == frameIndex) {
                            comp->pendingWork.erase(it);
                            break;
                        }
                    }
                }
            }

            std::shared_ptr<C2Component::Listener> listener;
            std::weak_ptr<C2Component> parent;
            {
                std::lock_guard<std::mutex> lock(comp->listenerMutex);
                listener = comp->listener;
                parent = comp->parentComponent;
            }
            if (listener) {
                listener->onWorkDone_nb(parent, std::move(workItems));
            }
            return ::ndk::ScopedAStatus::ok();
        }

        ::ndk::ScopedAStatus onTripped(
                const std::vector<c2_aidl::SettingResult>& settingResults) override {
            std::shared_ptr<ComponentState> comp = state.lock();
            if (!comp) {
                return ::ndk::ScopedAStatus::ok();
            }
            std::vector<std::shared_ptr<C2SettingResult>> c2Results;
            c2Results.reserve(settingResults.size());
            for (const c2_aidl::SettingResult& sr : settingResults) {
                std::unique_ptr<C2SettingResult> c2sr;
                if (!c2_aidl::utils::FromAidl(&c2sr, sr)) {
                    ALOGE("onTripped: corrupted SettingResult");
                    return ::ndk::ScopedAStatus::ok();
                }
                c2Results.emplace_back(std::move(c2sr));
            }

            std::shared_ptr<C2Component::Listener> listener;
            std::weak_ptr<C2Component> parent;
            {
                std::lock_guard<std::mutex> lock(comp->listenerMutex);
                listener = comp->listener;
                parent = comp->parentComponent;
            }
            if (listener) {
                listener->onTripped_nb(parent, std::move(c2Results));
            }
            return ::ndk::ScopedAStatus::ok();
        }

        ::ndk::ScopedAStatus onError(const c2_aidl::Status& s, int32_t errorCode) override {
            std::shared_ptr<ComponentState> comp = state.lock();
            if (!comp) {
                return ::ndk::ScopedAStatus::ok();
            }
            std::shared_ptr<C2Component::Listener> listener;
            std::weak_ptr<C2Component> parent;
            {
                std::lock_guard<std::mutex> lock(comp->listenerMutex);
                listener = comp->listener;
                parent = comp->parentComponent;
            }
            if (listener) {
                uint32_t err = (s.status == c2_aidl::Status::OK)
                                       ? static_cast<uint32_t>(errorCode)
                                       : static_cast<uint32_t>(s.status);
                listener->onError_nb(parent, err);
            }
            return ::ndk::ScopedAStatus::ok();
        }

        ::ndk::ScopedAStatus onFramesRendered(
                const std::vector<RenderedFrame>& /*renderedFrames*/) override {
            return ::ndk::ScopedAStatus::ok();
        }

        ::ndk::ScopedAStatus onInputBuffersReleased(
                const std::vector<InputBuffer>& /*inputBuffers*/) override {
            return ::ndk::ScopedAStatus::ok();
        }
    };

    static void onBinderDied(void* cookie) {
        auto* weak = static_cast<std::weak_ptr<ComponentState>*>(cookie);
        if (!weak) {
            return;
        }
        std::shared_ptr<ComponentState> comp = weak->lock();
        if (!comp) {
            return;
        }
        ALOGE("Backend AIDL Codec2 component died");
        {
            std::lock_guard<std::mutex> lock(comp->workMutex);
            comp->pendingWork.clear();
        }
        std::shared_ptr<C2Component::Listener> listener;
        std::weak_ptr<C2Component> parent;
        {
            std::lock_guard<std::mutex> lock(comp->listenerMutex);
            listener = comp->listener;
            parent = comp->parentComponent;
        }
        if (listener) {
            listener->onError_nb(parent, static_cast<uint32_t>(C2_CORRUPTED));
        }
    }

    static void onBinderUnlinked(void* cookie) {
        delete static_cast<std::weak_ptr<ComponentState>*>(cookie);
    }

    std::shared_ptr<c2_aidl::IComponent> aidlComp;
    std::shared_ptr<c2_aidl::IConfigurable> aidlConfigurable;
    std::shared_ptr<AidlListener> aidlListener;
    ::ndk::ScopedAIBinder_DeathRecipient deathRecipient;
    c2_aidl::utils::DefaultBufferPoolSender bufferPoolSender;

    std::mutex workMutex;
    std::list<std::unique_ptr<C2Work>> pendingWork;

    std::mutex listenerMutex;
    std::weak_ptr<C2Component> parentComponent;
    std::shared_ptr<C2Component::Listener> listener;
};

// ============================================================================
// DolbyC2Client::Interface
// ============================================================================

DolbyC2Client::Interface::Interface(std::shared_ptr<c2_aidl::IConfigurable> configurable)
    : mConfigurable(std::move(configurable)) {}

DolbyC2Client::Interface::~Interface() = default;

c2_status_t DolbyC2Client::Interface::config(
        const std::vector<C2Param*>& params,
        c2_blocking_t mayBlock,
        std::vector<std::unique_ptr<C2SettingResult>>* failures) {
    return configInternal(params, mayBlock, failures, true /* allowRetry */);
}

// Logs a param the component would not take, with its first value word.
static void logRefusedParam(const C2Param* param) {
    uint32_t value = 0;
    if (param->size() >= sizeof(C2Param) + sizeof(value)) {
        memcpy(&value, reinterpret_cast<const uint8_t*>(param) + sizeof(C2Param), sizeof(value));
    }
    ALOGW("Interface::config: component refused param index=0x%x value=0x%x (%u), "
          "keeping its default",
          static_cast<uint32_t>(param->index()), value, value);
}

c2_status_t DolbyC2Client::Interface::configInternal(
        const std::vector<C2Param*>& params,
        c2_blocking_t mayBlock,
        std::vector<std::unique_ptr<C2SettingResult>>* failures,
        bool allowRetry) {
    if (!mConfigurable) {
        return C2_NO_INIT;
    }
    c2_aidl::Params aidlParams;
    if (!c2_aidl::utils::CreateParamsBlob(&aidlParams, params)) {
        ALOGE("Interface::config: CreateParamsBlob failed");
        return C2_CORRUPTED;
    }
    c2_aidl::IConfigurable::ConfigResult result;
    ::ndk::ScopedAStatus transStatus =
            mConfigurable->config(aidlParams, (mayBlock == C2_MAY_BLOCK), &result);
    c2_status_t status = getC2Status(transStatus, "Interface::config");
    if (status != C2_OK) {
        return status;
    }
    status = static_cast<c2_status_t>(result.status.status);

    // The QTI decoder reports "Few parameters failed to configure" but can leave
    // the failure list empty, which leaves nothing to tell the refused params
    // apart. Then apply the params one by one and keep the ones it takes.
    if (status != C2_OK && result.failures.empty() && allowRetry && params.size() > 1) {
        size_t applied = 0;
        for (C2Param* param : params) {
            if (!param) {
                continue;
            }
            if (configInternal({param}, mayBlock, nullptr, false /* allowRetry */) == C2_OK) {
                ++applied;
            } else {
                logRefusedParam(param);
            }
        }
        return applied > 0 ? C2_OK : status;
    }

    // The Dolby decoders hand the hardware component values it may not
    // accept, e.g. HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED as the output
    // pixel format. When that happens, report which params were refused
    // and apply the rest, so the component keeps its own default for the
    // refused ones instead of failing the whole configuration.
    if (status != C2_OK && !result.failures.empty() && allowRetry) {
        std::vector<C2Param::Index> refused;
        for (const c2_aidl::SettingResult& sf : result.failures) {
            refused.emplace_back(static_cast<uint32_t>(sf.field.paramOrField.index));
        }
        std::vector<C2Param*> accepted;
        for (C2Param* param : params) {
            if (!param) {
                continue;
            }
            bool isRefused = false;
            for (const C2Param::Index& index : refused) {
                if (C2Param::Index(param->index()).typeIndex() == index.typeIndex()) {
                    isRefused = true;
                    break;
                }
            }
            if (isRefused) {
                logRefusedParam(param);
            } else {
                accepted.push_back(param);
            }
        }
        if (accepted.size() != params.size()) {
            if (accepted.empty()) {
                return C2_OK;
            }
            return configInternal(accepted, mayBlock, failures, false /* allowRetry */);
        }
    }

    if (failures) {
        size_t i = failures->size();
        failures->resize(i + result.failures.size());
        for (const c2_aidl::SettingResult& sf : result.failures) {
            if (!c2_aidl::utils::FromAidl(&(*failures)[i++], sf)) {
                ALOGE("Interface::config: invalid SettingResult");
                return C2_CORRUPTED;
            }
        }
    }
    if (!c2_aidl::utils::UpdateParamsFromBlob(params, result.params)) {
        ALOGE("Interface::config: UpdateParamsFromBlob failed");
        return C2_CORRUPTED;
    }
    return status;
}

c2_status_t DolbyC2Client::Interface::query(
        const std::vector<C2Param*>& stackParams,
        const std::vector<C2Param::Index>& heapParamIndices,
        c2_blocking_t mayBlock,
        std::vector<std::unique_ptr<C2Param>>* heapParams) const {
    if (!mConfigurable) {
        return C2_NO_INIT;
    }
    std::vector<int32_t> indices;
    indices.reserve(stackParams.size() + heapParamIndices.size());
    for (C2Param* const& stackParam : stackParams) {
        if (stackParam) {
            indices.push_back(static_cast<int32_t>(stackParam->index()));
        }
    }
    size_t numStackIndices = indices.size();
    for (const C2Param::Index& index : heapParamIndices) {
        indices.push_back(static_cast<int32_t>(static_cast<uint32_t>(index)));
    }
    if (heapParams) {
        heapParams->reserve(heapParams->size() + heapParamIndices.size());
    }

    c2_aidl::IConfigurable::QueryResult result;
    ::ndk::ScopedAStatus transStatus =
            mConfigurable->query(indices, (mayBlock == C2_MAY_BLOCK), &result);
    c2_status_t status = getC2Status(transStatus, "Interface::query");
    if (status != C2_OK) {
        return status;
    }
    status = static_cast<c2_status_t>(result.status.status);

    std::vector<C2Param*> paramPointers;
    if (!c2_aidl::utils::ParseParamsBlob(&paramPointers, result.params)) {
        ALOGE("Interface::query: ParseParamsBlob failed");
        return C2_CORRUPTED;
    }

    size_t i = 0;
    size_t numQueried = 0;
    for (auto it = paramPointers.begin(); it != paramPointers.end();) {
        C2Param* paramPointer = *it;
        if (numStackIndices > 0) {
            --numStackIndices;
            if (!paramPointer) {
                ++it;
                continue;
            }
            while (i < stackParams.size() && !stackParams[i]) {
                ++i;
            }
            if (i >= stackParams.size()) {
                ALOGE("Interface::query: unexpected extra stack param");
                status = C2_CORRUPTED;
                break;
            }
            if (stackParams[i]->index() != paramPointer->index()) {
                stackParams[i++]->invalidate();
                status = C2_BAD_INDEX;
                continue;
            }
            if (stackParams[i++]->updateFrom(*paramPointer)) {
                ++numQueried;
            }
        } else {
            if (paramPointer && heapParams) {
                heapParams->emplace_back(C2Param::Copy(*paramPointer));
                ++numQueried;
            }
        }
        ++it;
    }
    while (i < stackParams.size()) {
        if (stackParams[i]) {
            stackParams[i]->invalidate();
        }
        ++i;
    }
    if (status == C2_OK && indices.size() != numQueried) {
        status = C2_BAD_INDEX;
    }
    return status;
}

c2_status_t DolbyC2Client::Interface::querySupportedValues(
        std::vector<C2FieldSupportedValuesQuery>& fields,
        c2_blocking_t mayBlock) const {
    if (!mConfigurable) {
        return C2_NO_INIT;
    }
    std::vector<c2_aidl::FieldSupportedValuesQuery> inFields(fields.size());
    for (size_t i = 0; i < fields.size(); ++i) {
        if (!c2_aidl::utils::ToAidl(&inFields[i], fields[i])) {
            ALOGE("Interface::querySupportedValues: ToAidl failed");
            return C2_CORRUPTED;
        }
    }
    c2_aidl::IConfigurable::QuerySupportedValuesResult result;
    ::ndk::ScopedAStatus transStatus =
            mConfigurable->querySupportedValues(inFields, (mayBlock == C2_MAY_BLOCK), &result);
    c2_status_t status = getC2Status(transStatus, "Interface::querySupportedValues");
    if (status != C2_OK) {
        return status;
    }
    status = static_cast<c2_status_t>(result.status.status);
    if (result.values.size() != fields.size()) {
        ALOGE("Interface::querySupportedValues: size mismatch (%zu vs %zu)",
              result.values.size(), fields.size());
        return C2_CORRUPTED;
    }
    for (size_t i = 0; i < fields.size(); ++i) {
        if (!c2_aidl::utils::FromAidl(&fields[i], inFields[i], result.values[i])) {
            ALOGE("Interface::querySupportedValues: FromAidl failed");
            return C2_CORRUPTED;
        }
    }
    return status;
}

c2_status_t DolbyC2Client::Interface::querySupportedParams(
        std::vector<std::shared_ptr<C2ParamDescriptor>>* params) const {
    if (!mConfigurable) {
        return C2_NO_INIT;
    }
    if (!params) {
        return C2_BAD_VALUE;
    }
    std::vector<c2_aidl::ParamDescriptor> result;
    ::ndk::ScopedAStatus transStatus = mConfigurable->querySupportedParams(
            0, std::numeric_limits<int32_t>::max(), &result);
    c2_status_t status = getC2Status(transStatus, "Interface::querySupportedParams");
    if (status != C2_OK) {
        return status;
    }
    size_t i = params->size();
    params->resize(i + result.size());
    for (const c2_aidl::ParamDescriptor& pd : result) {
        if (!c2_aidl::utils::FromAidl(&(*params)[i++], pd)) {
            ALOGE("Interface::querySupportedParams: FromAidl failed");
            return C2_CORRUPTED;
        }
    }
    return C2_OK;
}

// ============================================================================
// DolbyC2Client
// ============================================================================

DolbyC2Client::DolbyC2Client(
        std::shared_ptr<c2_aidl::IComponentStore> store,
        std::string serviceName)
    : mStore(std::move(store)), mServiceNameStorage(std::move(serviceName)) {
    mServiceName = mServiceNameStorage.c_str();
    if (mStore) {
        ::ndk::ScopedAStatus status = mStore->getPoolClientManager(&mHostPoolManager);
        if (!status.isOk()) {
            ALOGW("getPoolClientManager failed for %s: %s",
                  mServiceName, status.getDescription().c_str());
        }
    }
}

DolbyC2Client::~DolbyC2Client() = default;

std::shared_ptr<DolbyC2Client> DolbyC2Client::CreateFromService(const char* serviceName) {
    std::string instance = (serviceName && serviceName[0] != '\0') ? serviceName : "default";
    std::string fullName = std::string(c2_aidl::IComponentStore::descriptor) + "/" + instance;

    ::ndk::SpAIBinder binder;
    if (__builtin_available(android 31, *)) {
        binder.set(AServiceManager_waitForService(fullName.c_str()));
    } else {
        binder.set(AServiceManager_getService(fullName.c_str()));
    }
    std::shared_ptr<c2_aidl::IComponentStore> store = c2_aidl::IComponentStore::fromBinder(binder);
    if (!store) {
        ALOGE("CreateFromService: failed to connect to AIDL service %s", fullName.c_str());
        return nullptr;
    }
    ALOGI("CreateFromService: connected to AIDL service %s", fullName.c_str());
    return std::make_shared<DolbyC2Client>(std::move(store), std::move(instance));
}

std::string DolbyC2Client::getComponent(
        std::string mediaType, bool isSecure, C2Component::kind_t kind) {
    if (!mStore) {
        return "";
    }
    std::vector<c2_aidl::IComponentStore::ComponentTraits> aidlTraits;
    ::ndk::ScopedAStatus transStatus = mStore->listComponents(&aidlTraits);
    if (getC2Status(transStatus, "listComponents") != C2_OK) {
        return "";
    }

    std::string fallback;
    for (const c2_aidl::IComponentStore::ComponentTraits& aidlTrait : aidlTraits) {
        C2Component::Traits trait;
        if (!c2_aidl::utils::FromAidl(&trait, aidlTrait)) {
            continue;
        }
        if (trait.kind != kind || trait.mediaType != mediaType) {
            continue;
        }
        bool nameIsSecure = (trait.name.find(".secure") != std::string::npos);
        if (isSecure != nameIsSecure) {
            continue;
        }
        if (trait.name.find(".low_latency") == std::string::npos) {
            ALOGI("getComponent(%s, secure=%d) -> %s",
                  mediaType.c_str(), isSecure ? 1 : 0, trait.name.c_str());
            return trait.name;
        }
        if (fallback.empty()) {
            fallback = trait.name;
        }
    }
    if (!fallback.empty()) {
        ALOGI("getComponent(%s, secure=%d) -> %s (fallback)",
              mediaType.c_str(), isSecure ? 1 : 0, fallback.c_str());
    }
    return fallback;
}

c2_status_t DolbyC2Client::createComponent(std::string name) {
    if (!mStore) {
        return C2_NO_INIT;
    }
    mComponentName = name;

    auto state = std::make_shared<ComponentState>();
    state->aidlListener = ::ndk::SharedRefBase::make<ComponentState::AidlListener>();
    state->aidlListener->state = state;

    std::shared_ptr<bp2_aidl::IClientManager> localPoolManager =
            bp2_aidl::implementation::ClientManager::getInstance();

    std::shared_ptr<c2_aidl::IComponent> aidlComp;
    ::ndk::ScopedAStatus transStatus =
            mStore->createComponent(name, state->aidlListener, localPoolManager, &aidlComp);
    c2_status_t status = getC2Status(transStatus, "createComponent");
    if (status != C2_OK) {
        ALOGE("createComponent(%s) failed: %d", name.c_str(), status);
        return status;
    }
    if (!aidlComp) {
        ALOGE("createComponent(%s): returned null component", name.c_str());
        return C2_CORRUPTED;
    }

    std::shared_ptr<c2_aidl::IComponentInterface> aidlIntf;
    transStatus = aidlComp->getInterface(&aidlIntf);
    status = getC2Status(transStatus, "getInterface");
    if (status != C2_OK || !aidlIntf) {
        ALOGE("createComponent(%s): getInterface failed (%d)", name.c_str(), status);
        aidlComp->release();
        return (status != C2_OK) ? status : C2_CORRUPTED;
    }

    std::shared_ptr<c2_aidl::IConfigurable> aidlConfigurable;
    transStatus = aidlIntf->getConfigurable(&aidlConfigurable);
    status = getC2Status(transStatus, "getConfigurable");
    if (status != C2_OK || !aidlConfigurable) {
        ALOGE("createComponent(%s): getConfigurable failed (%d)", name.c_str(), status);
        aidlComp->release();
        return (status != C2_OK) ? status : C2_CORRUPTED;
    }

    state->aidlComp = std::move(aidlComp);
    state->aidlConfigurable = std::move(aidlConfigurable);
    state->bufferPoolSender.setReceiver(mHostPoolManager);
    if (__builtin_available(android 33, *)) {
        state->deathRecipient.set(AIBinder_DeathRecipient_new(ComponentState::onBinderDied));
        AIBinder_DeathRecipient_setOnUnlinked(state->deathRecipient.get(),
                                              ComponentState::onBinderUnlinked);
        auto* weakCookie = new std::weak_ptr<ComponentState>(state);
        if (AIBinder_linkToDeath(state->aidlComp->asBinder().get(), state->deathRecipient.get(),
                                 weakCookie) != STATUS_OK) {
            ALOGW("createComponent(%s): AIBinder_linkToDeath failed", name.c_str());
            // libbinder_ndk invokes onBinderUnlinked(weakCookie) when linkToDeath fails;
            // deleting weakCookie here would double-free it.
            state->deathRecipient.set(nullptr);
        }
    }
    mComp = std::move(state);

    ALOGI("createComponent(%s): created AIDL backend component", name.c_str());
    return C2_OK;
}

std::shared_ptr<C2ParamReflector> DolbyC2Client::getParamReflector() {
    return std::make_shared<AidlParamReflector>(mStore);
}

void DolbyC2Client::createInterface(std::shared_ptr<Interface>* intf) {
    if (!intf) {
        return;
    }
    if (!mComp || !mComp->aidlConfigurable) {
        intf->reset();
        return;
    }
    *intf = std::make_shared<Interface>(mComp->aidlConfigurable);
}

void DolbyC2Client::setComponent(std::shared_ptr<C2Component> component) {
    if (!mComp) {
        return;
    }
    std::lock_guard<std::mutex> lock(mComp->listenerMutex);
    mComp->parentComponent = component;
}

void DolbyC2Client::setListener(std::shared_ptr<C2Component::Listener> listener) {
    if (!mComp) {
        return;
    }
    std::lock_guard<std::mutex> lock(mComp->listenerMutex);
    mComp->listener = std::move(listener);
}

c2_status_t DolbyC2Client::start() {
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    return getC2Status(mComp->aidlComp->start(), "start");
}

c2_status_t DolbyC2Client::stop() {
    mIsImplDefined = false;
    mIsThumbnail = false;
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    c2_status_t status = getC2Status(mComp->aidlComp->stop(), "stop");
    if (status == C2_OK) {
        std::lock_guard<std::mutex> lock(mComp->workMutex);
        mComp->pendingWork.clear();
    }
    return status;
}

c2_status_t DolbyC2Client::drain(C2Component::drain_mode_t mode) {
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    return getC2Status(
            mComp->aidlComp->drain(mode == C2Component::DRAIN_COMPONENT_WITH_EOS), "drain");
}

c2_status_t DolbyC2Client::reset() {
    mIsImplDefined = false;
    mIsThumbnail = false;
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    c2_status_t status = getC2Status(mComp->aidlComp->reset(), "reset");
    {
        std::lock_guard<std::mutex> lock(mComp->workMutex);
        mComp->pendingWork.clear();
    }
    return status;
}

c2_status_t DolbyC2Client::release() {
    mIsImplDefined = false;
    mIsThumbnail = false;
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    c2_status_t status = getC2Status(mComp->aidlComp->release(), "release");
    {
        std::lock_guard<std::mutex> lock(mComp->workMutex);
        mComp->pendingWork.clear();
    }
    return status;
}

c2_status_t DolbyC2Client::flush(
        C2Component::flush_mode_t /*mode*/,
        std::list<std::unique_ptr<C2Work>>* flushedWork) {
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    c2_aidl::WorkBundle workBundle;
    ::ndk::ScopedAStatus transStatus = mComp->aidlComp->flush(&workBundle);
    c2_status_t status = getC2Status(transStatus, "flush");
    if (status != C2_OK) {
        return status;
    }
    std::list<std::unique_ptr<C2Work>> localFlushed;
    std::list<std::unique_ptr<C2Work>>* target = flushedWork ? flushedWork : &localFlushed;
    if (!c2_aidl::utils::FromAidl(target, workBundle)) {
        ALOGE("flush: corrupted WorkBundle");
        return C2_CORRUPTED;
    }
    {
        std::lock_guard<std::mutex> lock(mComp->workMutex);
        for (const std::unique_ptr<C2Work>& work : *target) {
            if (!work) {
                continue;
            }
            uint64_t frameIndex = work->input.ordinal.frameIndex.peeku();
            for (auto it = mComp->pendingWork.begin(); it != mComp->pendingWork.end(); ++it) {
                if (*it && (*it)->input.ordinal.frameIndex.peeku() == frameIndex) {
                    mComp->pendingWork.erase(it);
                    break;
                }
            }
        }
    }
    return C2_OK;
}

c2_status_t DolbyC2Client::queue(std::list<std::unique_ptr<C2Work>>* items) {
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    if (!items) {
        return C2_BAD_VALUE;
    }
    c2_aidl::WorkBundle workBundle;
    if (!c2_aidl::utils::ToAidl(&workBundle, *items, &mComp->bufferPoolSender)) {
        ALOGE("queue: ToAidl failed");
        return C2_CORRUPTED;
    }

    std::vector<C2Work*> queuedPtrs;
    queuedPtrs.reserve(items->size());
    {
        std::lock_guard<std::mutex> lock(mComp->workMutex);
        for (std::unique_ptr<C2Work>& work : *items) {
            if (work) {
                queuedPtrs.push_back(work.get());
                mComp->pendingWork.push_back(std::move(work));
            }
        }
    }

    c2_status_t status = getC2Status(mComp->aidlComp->queue(workBundle), "queue");
    if (status != C2_OK) {
        std::list<std::unique_ptr<C2Work>> restored;
        {
            std::lock_guard<std::mutex> lock(mComp->workMutex);
            for (C2Work* ptr : queuedPtrs) {
                for (auto it = mComp->pendingWork.begin(); it != mComp->pendingWork.end(); ++it) {
                    if (it->get() == ptr) {
                        restored.push_back(std::move(*it));
                        mComp->pendingWork.erase(it);
                        break;
                    }
                }
            }
        }
        *items = std::move(restored);
    }
    return status;
}

c2_status_t DolbyC2Client::createBlockPool(uint32_t allocatorId, uint64_t* blockPoolId) {
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    if (!blockPoolId) {
        return C2_BAD_VALUE;
    }
    c2_aidl::IComponent::BlockPoolAllocator alloc;
    alloc.allocatorId = static_cast<int32_t>(allocatorId);

    c2_aidl::IComponent::BlockPool pool;
    c2_status_t status = getC2Status(
            mComp->aidlComp->createBlockPool(alloc, &pool), "createBlockPool");
    if (status != C2_OK && allocatorId == C2PlatformAllocatorStore::BUFFERQUEUE) {
        ALOGW("createBlockPool(BUFFERQUEUE) failed (%d), falling back to GRALLOC", status);
        alloc.allocatorId = static_cast<int32_t>(C2PlatformAllocatorStore::GRALLOC);
        status = getC2Status(
                mComp->aidlComp->createBlockPool(alloc, &pool), "createBlockPool(GRALLOC)");
    }
    if (status != C2_OK) {
        return status;
    }

    *blockPoolId = static_cast<uint64_t>(pool.blockPoolId);
    mBlockPoolId = *blockPoolId;
    mBlockPoolCreated = true;
    return C2_OK;
}

c2_status_t DolbyC2Client::destroyBlockPool() {
    if (!mBlockPoolCreated) {
        return C2_OK;
    }
    mBlockPoolCreated = false;
    if (!mComp || !mComp->aidlComp) {
        return C2_NO_INIT;
    }
    return getC2Status(
            mComp->aidlComp->destroyBlockPool(static_cast<int64_t>(mBlockPoolId)),
            "destroyBlockPool");
}

}  // namespace android
