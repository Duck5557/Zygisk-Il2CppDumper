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
    bool load = false;
    for (int i = 0; i < 10; i++) {
        void *handle = xdl_open("libil2cpp.so", 0);
        if (handle) {
            load = true;
            il2cpp_api_init(handle);
            il2cpp_dump(game_data_dir);
            break;
        } else {
            sleep(1);
        }
    }
    if (!load) {
        LOGI("libil2cpp.so not found in thread %d", gettid());
    }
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
    //TODO 等待houdini初始化
    sleep(5);

    if (data == nullptr || length == 0) {
        LOGE("Native bridge payload is empty");
        return false;
    }

    auto libart = dlopen("libart.so", RTLD_NOW);
    if (libart == nullptr) {
        LOGE("Unable to open libart.so: %s", dlerror());
        return false;
    }
    auto getCreatedJavaVMs = (jint (*)(JavaVM **, jsize, jsize *))
            dlsym(libart, "JNI_GetCreatedJavaVMs");
    if (getCreatedJavaVMs == nullptr) {
        const char *error = dlerror();
        LOGE("JNI_GetCreatedJavaVMs not found: %s", error != nullptr ? error : "unknown");
        dlclose(libart);
        return false;
    }
    LOGI("JNI_GetCreatedJavaVMs %p", getCreatedJavaVMs);
    JavaVM *vms_buf[1] = {};
    jsize num_vms = 0;
    const jint status = getCreatedJavaVMs(vms_buf, 1, &num_vms);
    dlclose(libart);
    if (status != JNI_OK || num_vms <= 0 || vms_buf[0] == nullptr) {
        LOGE("GetCreatedJavaVMs error (status %d, count %d)", status, num_vms);
        return false;
    }
    JavaVM *vms = vms_buf[0];

    auto lib_dir = GetLibDir(vms);
    if (lib_dir.empty()) {
        LOGE("GetLibDir error");
        return false;
    }
    if (lib_dir.find("/lib/x86") != std::string::npos) {
        LOGI("no need NativeBridge");
        return false;
    }

    // Keep the Native Bridge handle resident while callbacks, trampolines,
    // and the asynchronous ARM worker may still be using it.
    auto nb = dlopen("libhoudini.so", RTLD_NOW);
    if (!nb) {
        auto native_bridge = GetNativeBridgeLibrary();
        LOGI("native bridge: %s", native_bridge.data());
        nb = dlopen(native_bridge.data(), RTLD_NOW);
    }
    if (nb) {
        LOGI("nb %p", nb);
        dlerror();
        auto callbacks = static_cast<NativeBridgeCallbacks *>(dlsym(nb, "NativeBridgeItf"));
        const char *callbacksError = dlerror();
        if (callbacks == nullptr || callbacksError != nullptr) {
            LOGE("NativeBridgeItf unavailable: %s",
                 callbacksError != nullptr ? callbacksError : "null interface");
            return false;
        }

        LOGI("NativeBridgeLoadLibrary %p", callbacks->loadLibrary);
        LOGI("NativeBridgeLoadLibraryExt %p", callbacks->loadLibraryExt);
        LOGI("NativeBridgeGetTrampoline %p", callbacks->getTrampoline);

        const bool canLoadWithExt = api_level >= 26 && callbacks->loadLibraryExt != nullptr;
        if (!canLoadWithExt && callbacks->loadLibrary == nullptr) {
            LOGE("Native Bridge has no compatible loadLibrary callback");
            return false;
        }
        if (callbacks->getTrampoline == nullptr) {
            LOGE("Native Bridge trampoline callback is unavailable");
            return false;
        }
        if (length > static_cast<size_t>(std::numeric_limits<off_t>::max())) {
            LOGE("Native Bridge payload exceeds the maximum file size");
            return false;
        }

        int fd = static_cast<int>(syscall(__NR_memfd_create, "anon", MFD_CLOEXEC));
            if (fd < 0) {
                LOGE("memfd_create failed: errno=%d", errno);
                return false;
            }
            if (ftruncate(fd, static_cast<off_t>(length)) != 0) {
                LOGE("Unable to size native bridge payload");
                close(fd);
                return false;
            }

            void *mem = mmap(nullptr, length, PROT_WRITE, MAP_SHARED, fd, 0);
            if (mem == MAP_FAILED) {
                LOGE("Unable to map native bridge payload");
                close(fd);
                return false;
            }
            memcpy(mem, data, length);
            munmap(mem, length);

            char path[PATH_MAX];
            const int pathLength = snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
            if (pathLength < 0 || static_cast<size_t>(pathLength) >= sizeof(path)) {
                LOGE("Native bridge payload path is too long");
                close(fd);
                return false;
            }
            LOGI("arm path %s", path);

            void *arm_handle = nullptr;
            if (api_level >= 26 && callbacks->loadLibraryExt != nullptr) {
                arm_handle = callbacks->loadLibraryExt(path, RTLD_NOW, (void *) 3);
            } else if (callbacks->loadLibrary != nullptr) {
                arm_handle = callbacks->loadLibrary(path, RTLD_NOW);
            }
            close(fd);

            if (arm_handle == nullptr) {
                LOGE("Native bridge failed to load the ARM library");
                return false;
            }

            LOGI("arm handle %p", arm_handle);
            auto init = (void (*)(JavaVM *, void *)) callbacks->getTrampoline(
                    arm_handle, "JNI_OnLoad", nullptr, 0);
            if (init == nullptr) {
                LOGE("Native bridge JNI_OnLoad trampoline is unavailable");
                return false;
            }
            LOGI("JNI_OnLoad %p", init);
            init(vms, (void *) game_data_dir);
            return true;
        }
    }
    return false;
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