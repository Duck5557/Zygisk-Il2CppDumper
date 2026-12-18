#include <cstring>
#include <thread>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <cinttypes>
#include "hack.h"
#include "zygisk.hpp"
#include "game.h"
#include "log.h"

using zygisk::Api;
using zygisk::AppSpecializeArgs;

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
        if (!enable_hack || game_data_dir == nullptr) {
            return;
        }

        try {
            std::thread(hack_prepare, game_data_dir, data, length).detach();
        } catch (...) {
            LOGE("Unable to start dump worker thread");
            if (data != nullptr && data != MAP_FAILED && length > 0) {
                munmap(data, length);
                data = nullptr;
                length = 0;
            }
        }
    }

private:
    Api *api = nullptr;
    JNIEnv *env = nullptr;
    bool enable_hack = false;
    char *game_data_dir = nullptr;
    void *data = nullptr;
    size_t length = 0;

    void preSpecialize(const char *packageName, const char *appDataDir) {
        if (packageName == nullptr || appDataDir == nullptr || api == nullptr) {
            return;
        }

        if (strcmp(packageName, GamePackageName) != 0) {
            api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
            return;
        }

        LOGI("Detected target game: %s", packageName);
        enable_hack = true;

        const size_t dirLength = strlen(appDataDir);
        game_data_dir = new char[dirLength + 1];
        memcpy(game_data_dir, appDataDir, dirLength + 1);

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
            return;
        }
#endif
    }
};

REGISTER_ZYGISK_MODULE(MyModule)
