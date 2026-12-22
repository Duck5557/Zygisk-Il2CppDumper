#include <cstring>
#include <pthread.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <new>
#include <new>
#include "hack.h"
#include "zygisk.hpp"
#include "log.h"

using zygisk::Api;
using zygisk::AppSpecializeArgs;

static bool isConfiguredTarget(Api *api, const char *packageName) {
    if (api == nullptr || packageName == nullptr || packageName[0] == '\0') return false;
    const int moduleDirFd = api->getModuleDir();
    if (moduleDirFd < 0) {
        LOGE("Unable to access module directory while loading targets");
        return false;
    }
    const int configFd = openat(moduleDirFd, "targets.conf", O_RDONLY | O_CLOEXEC);
    close(moduleDirFd);
    if (configFd < 0) {
        LOGW("targets.conf is missing or unreadable; no apps will be selected");
        return false;
    }

    FILE *config = fdopen(configFd, "r");
    if (config == nullptr) {
        close(configFd);
        LOGE("Unable to read targets.conf");
        return false;
    }

    char *line = nullptr;
    size_t capacity = 0;
    bool matched = false;
    while (getline(&line, &capacity, config) >= 0) {
        char *start = line;
        while (*start == ' ' || *start == '\t') ++start;
        char *end = start + strlen(start);
        while (end > start && (end[-1] == '\n' || end[-1] == '\r' ||
                               end[-1] == ' ' || end[-1] == '\t')) --end;
        *end = '\0';
        if (*start == '\0' || *start == '#') continue;
        if (strcmp(start, packageName) == 0) {
            matched = true;
            break;
        }
    }
    free(line);
    fclose(config);
    return matched;
}

struct HackWorkerContext {
    std::string path;
    void *payload;
    size_t payloadLength;
};

static void *runHackWorker(void *opaque) {
    HackWorkerContext *context = static_cast<HackWorkerContext *>(opaque);
    if (context != nullptr) {
        hack_prepare(context->path.c_str(), context->payload, context->payloadLength);
        delete context;
    }
    return nullptr;
}

class MyModule : public zygisk::ModuleBase {
public:
    void onLoad(Api *moduleApi, JNIEnv *jniEnv) override {
        api = moduleApi;
        env = jniEnv;
    }

    void preAppSpecialize(AppSpecializeArgs *args) override {
        if (api == nullptr || env == nullptr || args == nullptr ||
            args->nice_name == nullptr || args->app_data_dir == nullptr) {
            LOGE("Invalid specialization context");
            return;
        }

        const char *packageName = env->GetStringUTFChars(args->nice_name, nullptr);
        if (packageName == nullptr) {
            LOGE("Unable to read process package name");
            return;
        }

        const char *appDataDir = env->GetStringUTFChars(args->app_data_dir, nullptr);
        if (appDataDir == nullptr) {
            env->ReleaseStringUTFChars(args->nice_name, packageName);
            LOGE("Unable to read application data directory");
            return;
        }

        preSpecialize(packageName, appDataDir);

        env->ReleaseStringUTFChars(args->app_data_dir, appDataDir);
        env->ReleaseStringUTFChars(args->nice_name, packageName);
    }

    void postAppSpecialize(const AppSpecializeArgs *) override {
        if (enable_hack && !game_data_dir.empty()) {
            // Transfer an independent path copy and the mmap ownership to the worker.
            const std::string path = game_data_dir;
            void *payload = data;
            const size_t payloadLength = length;
            data = nullptr;
            length = 0;
            HackWorkerContext *context = new (std::nothrow) HackWorkerContext{
                    path, payload, payloadLength};
            if (context == nullptr) {
                LOGE("Unable to allocate hack worker context");
#if defined(__i386__) || defined(__x86_64__)
                if (payload != nullptr && payloadLength > 0) munmap(payload, payloadLength);
#endif
                return;
            }

            pthread_t worker;
            const int createStatus = pthread_create(&worker, nullptr, runHackWorker, context);
            if (createStatus != 0) {
                LOGE("Unable to create hack worker thread: %d", createStatus);
#if defined(__i386__) || defined(__x86_64__)
                if (payload != nullptr && payloadLength > 0) munmap(payload, payloadLength);
#endif
                delete context;
                return;
            }

            const int detachStatus = pthread_detach(worker);
            if (detachStatus != 0) {
                LOGE("Unable to detach hack worker thread: %d; joining it", detachStatus);
                const int joinStatus = pthread_join(worker, nullptr);
                if (joinStatus != 0) {
                    LOGE("Unable to join hack worker thread: %d", joinStatus);
                }
            }
        }
    }

private:
    Api *api = nullptr;
    JNIEnv *env = nullptr;
    bool enable_hack = false;
    std::string game_data_dir;
    void *data = nullptr;
    size_t length = 0;

    void preSpecialize(const char *packageName, const char *appDataDir) {
        if (packageName == nullptr || appDataDir == nullptr || api == nullptr) return;

        if (!isConfiguredTarget(api, packageName)) {
            api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        LOGI("Configured target selected: %s", packageName);
        enable_hack = true;

        game_data_dir.assign(appDataDir);

#if defined(__i386__) || defined(__x86_64__)
#if defined(__i386__)
        constexpr const char *bridgeLibraryPath = "zygisk/armeabi-v7a.so";
#else
        constexpr const char *bridgeLibraryPath = "zygisk/arm64-v8a.so";
#endif
        const int moduleDirFd = api->getModuleDir();
        if (moduleDirFd < 0) {
            LOGW("Unable to access module directory");
            return;
        }

        const int libraryFd = openat(moduleDirFd, bridgeLibraryPath, O_RDONLY | O_CLOEXEC);
        close(moduleDirFd);
        if (libraryFd < 0) {
            LOGW("Unable to open native bridge library: %s", bridgeLibraryPath);
            return;
        }

        struct stat fileStat {};
        if (fstat(libraryFd, &fileStat) != 0 || !S_ISREG(fileStat.st_mode) ||
            fileStat.st_size <= 0) {
            LOGE("Native bridge library has invalid file metadata");
            close(libraryFd);
            return;
        }

        length = static_cast<size_t>(fileStat.st_size);
        data = mmap(nullptr, length, PROT_READ, MAP_PRIVATE, libraryFd, 0);
        close(libraryFd);

        if (data == MAP_FAILED) {
            LOGE("Unable to map native bridge library");
            data = nullptr;
            length = 0;
        }
#endif
    }
};

REGISTER_ZYGISK_MODULE(MyModule)
