#ifndef ZYGISK_IL2CPPDUMPER_LOG_H
#define ZYGISK_IL2CPPDUMPER_LOG_H

#include <android/log.h>
#include <cstdarg>
#include <cstdio>
#include <unistd.h>
#include <sys/syscall.h>
#include <time.h>

#define LOG_TAG "Zygisk-Il2CppDumper"

static inline void zygisk_log_print(int priority, const char *format, ...) {
    char message[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const long long elapsedMs =
            static_cast<long long>(ts.tv_sec) * 1000LL + ts.tv_nsec / 1000000LL;
    const long tid = static_cast<long>(syscall(SYS_gettid));
    __android_log_print(priority, LOG_TAG, "[t=%lldms pid=%d tid=%ld] %s",
                        elapsedMs, getpid(), tid, message);
}

#define LOGD(...) zygisk_log_print(ANDROID_LOG_DEBUG, __VA_ARGS__)
#define LOGI(...) zygisk_log_print(ANDROID_LOG_INFO, __VA_ARGS__)
#define LOGW(...) zygisk_log_print(ANDROID_LOG_WARN, __VA_ARGS__)
#define LOGE(...) zygisk_log_print(ANDROID_LOG_ERROR, __VA_ARGS__)

#endif
