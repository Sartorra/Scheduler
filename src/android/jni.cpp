#include "jni.h"

#ifdef __ANDROID__

#include <atomic>

namespace scheduler::android {
namespace {

std::atomic<bool> visible{false};

JavaVM* vm = nullptr;
// Looked up in JNI_OnLoad: a thread started here can't find the app's classes.
jclass secret_box_class = nullptr;

}

JavaVM* java_vm() {
    return vm;
}

bool app_visible() {
    return visible;
}

bool secret_box(const char* method, const std::string& in, std::string& out) {
    if (!vm || !secret_box_class) {
        return false;
    }
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
            return false;
        }
        attached = true;
    }

    bool done = false;
    if (env && env->PushLocalFrame(8) == 0) {
        const jmethodID call = env->GetStaticMethodID(secret_box_class, method, "([B)[B");
        const jbyteArray input = env->NewByteArray(static_cast<jsize>(in.size()));
        if (call && input) {
            env->SetByteArrayRegion(input, 0, static_cast<jsize>(in.size()), reinterpret_cast<const jbyte*>(in.data()));
            const auto result = static_cast<jbyteArray>(env->CallStaticObjectMethod(secret_box_class, call, input));
            if (!env->ExceptionCheck() && result) {
                out.resize(static_cast<std::size_t>(env->GetArrayLength(result)));
                env->GetByteArrayRegion(result, 0, static_cast<jsize>(out.size()), reinterpret_cast<jbyte*>(out.data()));
                done = true;
            }
        }
        env->ExceptionClear();
        env->PopLocalFrame(nullptr);
    } else if (env) {
        env->ExceptionClear();
    }
    if (attached) {
        vm->DetachCurrentThread();
    }
    return done;
}

}

extern "C" JNIEXPORT void JNICALL Java_ca_sartorra_scheduler_MainActivity_setOnScreen(JNIEnv*, jclass, jboolean shown) {
    scheduler::android::visible = shown == JNI_TRUE;
}

// Called when Java loads the library.
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* java_vm, void*) {
    using namespace scheduler::android;
    vm = java_vm;
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) {
        const jclass found = env->FindClass("ca/sartorra/scheduler/SecretBox");
        if (found) {
            secret_box_class = static_cast<jclass>(env->NewGlobalRef(found));
        }
        env->ExceptionClear();
    }
    return JNI_VERSION_1_6;
}

#endif
