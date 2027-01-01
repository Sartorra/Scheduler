#pragma once

#ifdef __ANDROID__

#include <jni.h>

#include <string>

namespace scheduler::android {

/// @return The Java VM, or null before the library was loaded from Java.
JavaVM* java_vm();

/// @return Whether MainActivity is on screen. Safe from any thread.
bool app_visible();

/// Seals or opens bytes with a key in the Android Keystore, through the Java class SecretBox.
/// @param method "seal" or "open".
/// @return False if Java refused or isn't available.
bool secret_box(const char* method, const std::string& in, std::string& out);

}

#endif
