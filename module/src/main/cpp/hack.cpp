//
// Created by Perfare on 2020/7/4.
//

#include "hack.h"
#include "il2cpp_dump.h"
#include "log.h"
#include "xdl.h"
#include <cstring>
#include <cstdio>
#include <unistd.h>
#include <sys/system_properties.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <new>
#include <limits.h>
#include <sys/mman.h>
#include <linux/unistd.h>
#include <array>
#include <string>
#include <limits>
#include <cerrno>

void hack_start(const char *game_data_dir) {
    if (game_data_dir == nullptr || game_data_dir[0] == '\\0') {
        LOGE("[stage=process] invalid application data directory");
        return;
    }

    LOGI("[stage=process] starting IL2CPP discovery for data directory: %s", game_data_dir);
    void *handle = nullptr;
    for (int attempt = 1; attempt <= 30; ++attempt) {
        handle = xdl_open("libil2cpp.so", 0);
        if (handle != nullptr) {
            LOGI("[stage=library] libil2cpp.so found on attempt %d (handle=%p)", attempt, handle);
            break;
        }
        if (attempt == 1 || attempt % 5 == 0) {
            LOGW("[stage=library] libil2cpp.so not available yet (attempt %d/30)", attempt);
        }
        sleep(1);
    }

    if (handle == nullptr) {
        LOGE("[stage=library] libil2cpp.so was not found after 30 seconds");
        return;
    }

    LOGI("[stage=api] resolving IL2CPP exports");
    if (!il2cpp_api_init(handle)) {
        LOGE("[stage=api] IL2CPP initialization failed; dump skipped");
        return;
    }

    LOGI("[stage=dump] beginning dump");
    if (!il2cpp_dump(game_data_dir)) {
        LOGE("[stage=dump] dump failed; inspect the preceding phase logs");
        return;
    }
    LOGI("[stage=dump] dump completed successfully");
}

std::string GetLibDir(JavaVM *vms) {
    if (vms == nullptr) {
        LOGE("GetLibDir received a null JavaVM");
        return {};
    }

    JNIEnv *env = nullptr;
    bool attachedHere = false;
    jint status = vms->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        status = vms->AttachCurrentThread(&env, nullptr);
        if (status == JNI_OK) {
            attachedHere = true;
        }
    }
    if (status != JNI_OK || env == nullptr) {
        LOGE("Unable to obtain JNIEnv (status %d)", status);
        return {};
    }

    jclass activityThreadClass = nullptr;
    jobject application = nullptr;
    jclass applicationClass = nullptr;
    jobject applicationInfo = nullptr;
    jclass applicationInfoClass = nullptr;
    jstring nativeLibraryDir = nullptr;
    const char *nativeLibraryDirChars = nullptr;
    std::string libDir;

    // JNI calls can leave a pending exception even when they return a value.
    // Clear it here so this native worker thread can safely continue.
    auto clearException = [&env](const char *operation) -> bool {
        if (!env->ExceptionCheck()) {
            return false;
        }
        LOGE("JNI exception during %s", operation);
        env->ExceptionDescribe();
        env->ExceptionClear();
        return true;
    };

    activityThreadClass = env->FindClass("android/app/ActivityThread");
    if (activityThreadClass == nullptr || clearException("FindClass(ActivityThread)")) {
        goto cleanup;
    }

    {
        jmethodID currentApplication = env->GetStaticMethodID(
                activityThreadClass, "currentApplication",
                "()Landroid/app/Application;");
        if (currentApplication == nullptr ||
            clearException("GetStaticMethodID(currentApplication)")) {
            goto cleanup;
        }

        application = env->CallStaticObjectMethod(activityThreadClass, currentApplication);
        if (application == nullptr || clearException("CallStaticObjectMethod(currentApplication)")) {
            goto cleanup;
        }
    }

    applicationClass = env->GetObjectClass(application);
    if (applicationClass == nullptr || clearException("GetObjectClass(Application)")) {
        goto cleanup;
    }

    {
        jmethodID getApplicationInfo = env->GetMethodID(
                applicationClass, "getApplicationInfo",
                "()Landroid/content/pm/ApplicationInfo;");
        if (getApplicationInfo == nullptr ||
            clearException("GetMethodID(getApplicationInfo)")) {
            goto cleanup;
        }

        applicationInfo = env->CallObjectMethod(application, getApplicationInfo);
        if (applicationInfo == nullptr ||
            clearException("CallObjectMethod(getApplicationInfo)")) {
            goto cleanup;
        }
    }

    applicationInfoClass = env->GetObjectClass(applicationInfo);
    if (applicationInfoClass == nullptr ||
        clearException("GetObjectClass(ApplicationInfo)")) {
        goto cleanup;
    }

    {
        jfieldID nativeLibraryDirId = env->GetFieldID(
                applicationInfoClass, "nativeLibraryDir", "Ljava/lang/String;");
        if (nativeLibraryDirId == nullptr ||
            clearException("GetFieldID(nativeLibraryDir)")) {
            goto cleanup;
        }

        nativeLibraryDir = static_cast<jstring>(
                env->GetObjectField(applicationInfo, nativeLibraryDirId));
        if (nativeLibraryDir == nullptr ||
            clearException("GetObjectField(nativeLibraryDir)")) {
            goto cleanup;
        }
    }

    nativeLibraryDirChars = env->GetStringUTFChars(nativeLibraryDir, nullptr);
    if (nativeLibraryDirChars == nullptr ||
        clearException("GetStringUTFChars(nativeLibraryDir)")) {
        goto cleanup;
    }

    libDir.assign(nativeLibraryDirChars);
    LOGI("lib dir %s", libDir.c_str());

cleanup:
    if (nativeLibraryDirChars != nullptr && nativeLibraryDir != nullptr) {
        env->ReleaseStringUTFChars(nativeLibraryDir, nativeLibraryDirChars);
    }
    if (nativeLibraryDir != nullptr) env->DeleteLocalRef(nativeLibraryDir);
    if (applicationInfoClass != nullptr) env->DeleteLocalRef(applicationInfoClass);
    if (applicationInfo != nullptr) env->DeleteLocalRef(applicationInfo);
    if (applicationClass != nullptr) env->DeleteLocalRef(applicationClass);
    if (application != nullptr) env->DeleteLocalRef(application);
    if (activityThreadClass != nullptr) env->DeleteLocalRef(activityThreadClass);

    if (env->ExceptionCheck()) {
        LOGE("Clearing pending JNI exception before returning from GetLibDir");
        env->ExceptionDescribe();
        env->ExceptionClear();
        libDir.clear();
    }

    if (attachedHere) {
        const jint detachStatus = vms->DetachCurrentThread();
        if (detachStatus != JNI_OK) {
            LOGE("DetachCurrentThread failed (status %d)", detachStatus);
        }
    }
    return libDir;
}

static std::string GetNativeBridgeLibrary() {
    auto value = std::array<char, PROP_VALUE_MAX>();
    __system_property_get("ro.dalvik.vm.native.bridge", value.data());
    return {value.data()};
}

struct NativeBridgeCallbacks {
    uint32_t version;
    void *initialize;

    void *(*loadLibrary)(const char *libpath, int flag);

    void *(*getTrampoline)(void *handle, const char *name, const char *shorty, uint32_t len);

    void *isSupported;
    void *getAppEnv;
    void *isCompatibleWith;
    void *getSignalHandler;
    void *unloadLibrary;
    void *getError;
    void *isPathSupported;
    void *initAnonymousNamespace;
    void *createNamespace;
    void *linkNamespaces;

    void *(*loadLibraryExt)(const char *libpath, int flag, void *ns);
};

struct BridgeHackWorkerContext {
    std::string gameDataDir;
};

static void *runBridgeHackWorker(void *opaque) {
    BridgeHackWorkerContext *context = static_cast<BridgeHackWorkerContext *>(opaque);
    if (context != nullptr) {
        hack_start(context->gameDataDir.c_str());
        delete context;
    }
    return nullptr;
}

bool NativeBridgeLoad(const char *game_data_dir, int api_level, void *data, size_t length) {
    sleep(5);

    if (game_data_dir == nullptr || data == nullptr || length == 0) {
        LOGE("Native bridge received an invalid payload or data directory");
        return false;
    }

    void *libart = dlopen("libart.so", RTLD_NOW);
    if (libart == nullptr) {
        const char *error = dlerror();
        LOGE("Unable to open libart.so: %s", error != nullptr ? error : "unknown error");
        return false;
    }

    dlerror();
    auto getCreatedJavaVMs = reinterpret_cast<jint (*)(JavaVM **, jsize, jsize *)>(
            dlsym(libart, "JNI_GetCreatedJavaVMs"));
    const char *symbolError = dlerror();
    if (getCreatedJavaVMs == nullptr || symbolError != nullptr) {
        LOGE("JNI_GetCreatedJavaVMs unavailable: %s",
             symbolError != nullptr ? symbolError : "null symbol");
        dlclose(libart);
        return false;
    }

    JavaVM *vmsBuffer[1] = {};
    jsize vmCount = 0;
    const jint vmStatus = getCreatedJavaVMs(vmsBuffer, 1, &vmCount);
    dlclose(libart);
    if (vmStatus != JNI_OK || vmCount <= 0 || vmsBuffer[0] == nullptr) {
        LOGE("JNI_GetCreatedJavaVMs failed (status=%d, count=%d)", vmStatus, vmCount);
        return false;
    }

    const std::string libDir = GetLibDir(vmsBuffer[0]);
    if (libDir.empty()) {
        LOGE("Unable to determine application native library directory");
        return false;
    }
    if (libDir.find("/lib/x86") != std::string::npos) {
        LOGI("Native Bridge is unnecessary for this process");
        return false;
    }

    void *bridgeHandle = dlopen("libhoudini.so", RTLD_NOW);
    if (bridgeHandle == nullptr) {
        const std::string bridgeName = GetNativeBridgeLibrary();
        if (!bridgeName.empty()) {
            bridgeHandle = dlopen(bridgeName.c_str(), RTLD_NOW);
        }
    }
    if (bridgeHandle == nullptr) {
        const char *error = dlerror();
        LOGE("Unable to load Native Bridge: %s", error != nullptr ? error : "not configured");
        return false;
    }

    dlerror();
    auto callbacks = static_cast<NativeBridgeCallbacks *>(dlsym(bridgeHandle, "NativeBridgeItf"));
    const char *callbacksError = dlerror();
    if (callbacks == nullptr || callbacksError != nullptr) {
        LOGE("NativeBridgeItf unavailable: %s",
             callbacksError != nullptr ? callbacksError : "null interface");
        dlclose(bridgeHandle);
        return false;
    }

    const bool useExtendedLoader = api_level >= 26 && callbacks->loadLibraryExt != nullptr;
    if ((!useExtendedLoader && callbacks->loadLibrary == nullptr) ||
        callbacks->getTrampoline == nullptr) {
        LOGE("Native Bridge is missing required loading/trampoline callbacks");
        dlclose(bridgeHandle);
        return false;
    }
    if (length > static_cast<size_t>(std::numeric_limits<off_t>::max())) {
        LOGE("Native Bridge payload exceeds the maximum supported file size");
        dlclose(bridgeHandle);
        return false;
    }

    const int fd = static_cast<int>(syscall(__NR_memfd_create, "il2cppdumper", MFD_CLOEXEC));
    if (fd < 0) {
        LOGE("memfd_create failed: errno=%d", errno);
        dlclose(bridgeHandle);
        return false;
    }

    if (ftruncate(fd, static_cast<off_t>(length)) != 0) {
        LOGE("Unable to size Native Bridge payload: errno=%d", errno);
        close(fd);
        dlclose(bridgeHandle);
        return false;
    }

    void *mapped = mmap(nullptr, length, PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        LOGE("Unable to map Native Bridge payload: errno=%d", errno);
        close(fd);
        dlclose(bridgeHandle);
        return false;
    }
    memcpy(mapped, data, length);
    if (munmap(mapped, length) != 0) {
        LOGE("Unable to unmap temporary Native Bridge payload: errno=%d", errno);
        close(fd);
        dlclose(bridgeHandle);
        return false;
    }

    char libraryPath[PATH_MAX];
    const int pathLength = snprintf(libraryPath, sizeof(libraryPath), "/proc/self/fd/%d", fd);
    if (pathLength < 0 || static_cast<size_t>(pathLength) >= sizeof(libraryPath)) {
        LOGE("Native Bridge payload path was truncated");
        close(fd);
        dlclose(bridgeHandle);
        return false;
    }

    void *armHandle = nullptr;
    if (useExtendedLoader) {
        armHandle = callbacks->loadLibraryExt(libraryPath, RTLD_NOW, reinterpret_cast<void *>(3));
    } else {
        armHandle = callbacks->loadLibrary(libraryPath, RTLD_NOW);
    }
    const int closeStatus = close(fd);
    if (closeStatus != 0) {
        LOGW("Unable to close temporary payload fd: errno=%d", errno);
    }

    if (armHandle == nullptr) {
        LOGE("Native Bridge failed to load the ARM library");
        dlclose(bridgeHandle);
        return false;
    }

    auto unloadArmLibrary = [callbacks, armHandle]() {
        if (callbacks->unloadLibrary != nullptr) {
            auto unload = reinterpret_cast<void (*)(void *)>(callbacks->unloadLibrary);
            unload(armHandle);
        }
    };

    auto init = reinterpret_cast<void (*)(JavaVM *, void *)>(
            callbacks->getTrampoline(armHandle, "JNI_OnLoad", nullptr, 0));
    if (init == nullptr) {
        LOGE("Native Bridge JNI_OnLoad trampoline is unavailable");
        unloadArmLibrary();
        dlclose(bridgeHandle);
        return false;
    }

    LOGI("Native Bridge loaded ARM library handle=%p; invoking JNI_OnLoad", armHandle);
    // The ARM JNI_OnLoad starts an asynchronous worker. Keep both handles resident
    // because its code and Native Bridge trampolines may still be executing.
    init(vmsBuffer[0], const_cast<char *>(game_data_dir));
    LOGI("Native Bridge JNI_OnLoad returned; retaining bridge and ARM handles");
    return true;
}

void hack_prepare(const char *game_data_dir, void *data, size_t length) {
    LOGI("hack thread: %d", gettid());
    int api_level = android_get_device_api_level();
    LOGI("api level: %d", api_level);

#if defined(__i386__) || defined(__x86_64__)
    const bool bridgeLoaded = NativeBridgeLoad(game_data_dir, api_level, data, length);
    if (data != nullptr && length > 0) {
        munmap(data, length);
    }
    if (!bridgeLoaded) {
        hack_start(game_data_dir);
    }
#else
    (void) data;
    (void) length;
    hack_start(game_data_dir);
#endif
}

#if defined(__arm__) || defined(__aarch64__)

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved) {
    (void) vm;
    if (reserved == nullptr) {
        LOGE("JNI_OnLoad received a null game data directory");
        return JNI_ERR;
    }

    // Native Bridge may invoke JNI_OnLoad from a temporary caller context.
    // Keep an owned copy alive until the detached dump worker completes.
    const std::string gameDataDir(static_cast<const char *>(reserved));
    BridgeHackWorkerContext *context =
            new (std::nothrow) BridgeHackWorkerContext{gameDataDir};
    if (context == nullptr) {
        LOGE("Unable to allocate Native Bridge worker context");
        return JNI_ERR;
    }

    pthread_t worker;
    const int createStatus = pthread_create(&worker, nullptr, runBridgeHackWorker, context);
    if (createStatus != 0) {
        LOGE("Unable to create Native Bridge worker thread: %d", createStatus);
        delete context;
        return JNI_ERR;
    }

    const int detachStatus = pthread_detach(worker);
    if (detachStatus != 0) {
        LOGE("Unable to detach Native Bridge worker thread: %d; joining it", detachStatus);
        const int joinStatus = pthread_join(worker, nullptr);
        if (joinStatus != 0) {
            LOGE("Unable to join Native Bridge worker thread: %d", joinStatus);
        }
    }
    return JNI_VERSION_1_6;
}

#endif