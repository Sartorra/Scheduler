#include "time_zone.h"

#include "components/schedule/local_time.h"

#include <algorithm>
#include <chrono>
#include <ctime>

#ifdef __ANDROID__
#include <jni.h>
#else
#include <stdexcept>
#endif

namespace scheduler::timezones {
namespace {

// Used where the named zone can't be: the C library's idea of local time.
std::int64_t system_to_epoch(const WallTime& time) {
    std::tm tm{};
    tm.tm_year = time.year - 1900;
    tm.tm_mon = time.month - 1;
    tm.tm_mday = time.day;
    tm.tm_hour = time.hour;
    tm.tm_min = time.minute;
    tm.tm_sec = time.second;
    tm.tm_isdst = -1;
    return static_cast<std::int64_t>(std::mktime(&tm));
}

WallTime system_to_wall(std::int64_t epoch) {
    const std::tm tm = scheduler::components::to_local_tm(static_cast<std::time_t>(epoch));
    return {tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec};
}

}

std::int64_t day_number(const WallTime& time) {
    using namespace std::chrono;
    const year_month_day date{year{time.year}, month{static_cast<unsigned>(time.month)},
        day{static_cast<unsigned>(time.day)}};
    return sys_days{date}.time_since_epoch().count();
}

WallTime date_of(std::int64_t number) {
    using namespace std::chrono;
    const year_month_day date{sys_days{days{number}}};
    return {static_cast<int>(date.year()), static_cast<int>(static_cast<unsigned>(date.month())),
        static_cast<int>(static_cast<unsigned>(date.day()))};
}

#ifndef __ANDROID__

namespace {

const std::chrono::time_zone* find_zone(const std::string& zone) {
    if (zone.empty()) {
        return nullptr;
    }
    try {
        return std::chrono::locate_zone(zone);
    } catch (const std::runtime_error&) {
        return nullptr;
    }
}

}

std::string system_zone() {
    try {
        return std::string(std::chrono::current_zone()->name());
    } catch (const std::runtime_error&) {
        return "";
    }
}

const std::vector<std::string>& zone_names() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> result;
        try {
            for (const auto& zone : std::chrono::get_tzdb().zones) {
                result.emplace_back(zone.name());
            }
        } catch (const std::runtime_error&) {
        }
        std::sort(result.begin(), result.end());
        return result;
    }();
    return names;
}

std::int64_t to_epoch(const std::string& zone, const WallTime& time) {
    using namespace std::chrono;
    const time_zone* found = find_zone(zone);
    if (!found) {
        return system_to_epoch(time);
    }
    const std::int64_t wall = day_number(time) * 86400 + time.hour * 3600 + time.minute * 60 + time.second;
    // The first offset is the one before a change, which gives the documented result for both kinds.
    return wall - found->get_info(local_seconds{seconds{wall}}).first.offset.count();
}

WallTime to_wall(const std::string& zone, std::int64_t epoch) {
    using namespace std::chrono;
    const time_zone* found = find_zone(zone);
    if (!found) {
        return system_to_wall(epoch);
    }
    const std::int64_t wall = epoch + found->get_info(sys_seconds{seconds{epoch}}).offset.count();
    const std::int64_t number = (wall >= 0 ? wall : wall - 86399) / 86400;
    const int rest = static_cast<int>(wall - number * 86400);
    WallTime result = date_of(number);
    result.hour = rest / 3600;
    result.minute = rest / 60 % 60;
    result.second = rest % 60;
    return result;
}

#else

// The NDK's C++ library has no time zones, so java.time does the work.
namespace {

JavaVM* java_vm = nullptr;

// The calling thread's way into Java, and a frame that frees what it creates there.
class Java {
    public:
        Java() {
            if (!java_vm) {
                return;
            }
            if (java_vm->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6) == JNI_EDETACHED) {
                if (java_vm->AttachCurrentThread(&env_, nullptr) != JNI_OK) {
                    env_ = nullptr;
                    return;
                }
                attached_ = true;
            }
            if (env_ && env_->PushLocalFrame(32) != 0) {
                env_->ExceptionClear();
                release();
            }
        }

        ~Java() {
            if (env_) {
                env_->PopLocalFrame(nullptr);
                release();
            }
        }

        Java(const Java&) = delete;
        Java& operator=(const Java&) = delete;

        JNIEnv* env() const { return env_; }

        // True if the last call threw, which is then forgotten.
        bool failed() const {
            if (!env_->ExceptionCheck()) {
                return false;
            }
            env_->ExceptionClear();
            return true;
        }

        std::string text(jobject string) const {
            if (!string) {
                return "";
            }
            const auto value = static_cast<jstring>(string);
            const char* chars = env_->GetStringUTFChars(value, nullptr);
            std::string result = chars ? chars : "";
            if (chars) {
                env_->ReleaseStringUTFChars(value, chars);
            }
            return result;
        }

        // A java.time.ZoneId, or null if there is no such zone.
        jobject zone(const std::string& name) const {
            const jclass type = env_->FindClass("java/time/ZoneId");
            if (!name.empty()) {
                const jmethodID of = env_->GetStaticMethodID(type, "of", "(Ljava/lang/String;)Ljava/time/ZoneId;");
                const jobject found = env_->CallStaticObjectMethod(type, of, env_->NewStringUTF(name.c_str()));
                if (!failed()) {
                    return found;
                }
            }
            return nullptr;
        }

    private:
        void release() {
            if (attached_) {
                java_vm->DetachCurrentThread();
            }
            env_ = nullptr;
        }

        JNIEnv* env_ = nullptr;
        bool attached_ = false;
};

}

std::string system_zone() {
    const Java java;
    JNIEnv* env = java.env();
    if (!env) {
        return "";
    }
    const jclass type = env->FindClass("java/time/ZoneId");
    const jmethodID get = env->GetStaticMethodID(type, "systemDefault", "()Ljava/time/ZoneId;");
    const jobject zone = env->CallStaticObjectMethod(type, get);
    const jobject id = env->CallObjectMethod(zone, env->GetMethodID(type, "getId", "()Ljava/lang/String;"));
    return java.failed() ? "" : java.text(id);
}

const std::vector<std::string>& zone_names() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> result;
        const Java java;
        JNIEnv* env = java.env();
        if (!env) {
            return result;
        }
        const jclass type = env->FindClass("java/time/ZoneId");
        const jmethodID get = env->GetStaticMethodID(type, "getAvailableZoneIds", "()Ljava/util/Set;");
        const jobject set = env->CallStaticObjectMethod(type, get);
        const jmethodID to_array = env->GetMethodID(env->FindClass("java/util/Set"), "toArray", "()[Ljava/lang/Object;");
        const auto ids = static_cast<jobjectArray>(env->CallObjectMethod(set, to_array));
        if (java.failed()) {
            return result;
        }
        for (jsize i = 0; i < env->GetArrayLength(ids); ++i) {
            const jobject id = env->GetObjectArrayElement(ids, i);
            const std::string name = java.text(id);
            env->DeleteLocalRef(id);
            // Java also lists old aliases, without a region or under these two.
            if (name == "UTC" || (name.find('/') != std::string::npos && name.rfind("Etc/", 0) != 0
                    && name.rfind("SystemV/", 0) != 0)) {
                result.push_back(name);
            }
        }
        std::sort(result.begin(), result.end());
        return result;
    }();
    return names;
}

std::int64_t to_epoch(const std::string& zone, const WallTime& time) {
    const Java java;
    JNIEnv* env = java.env();
    const jobject id = env ? java.zone(zone) : nullptr;
    if (!id) {
        return system_to_epoch(time);
    }
    const jclass local = env->FindClass("java/time/LocalDateTime");
    const jmethodID of = env->GetStaticMethodID(local, "of", "(IIIIII)Ljava/time/LocalDateTime;");
    const jobject wall = env->CallStaticObjectMethod(local, of, time.year, time.month, time.day, time.hour,
        time.minute, time.second);
    if (java.failed()) {
        return system_to_epoch(time);
    }
    const jobject zoned = env->CallObjectMethod(wall,
        env->GetMethodID(local, "atZone", "(Ljava/time/ZoneId;)Ljava/time/ZonedDateTime;"), id);
    const jclass zoned_type = env->FindClass("java/time/ZonedDateTime");
    const jlong epoch = env->CallLongMethod(zoned, env->GetMethodID(zoned_type, "toEpochSecond", "()J"));
    return java.failed() ? system_to_epoch(time) : static_cast<std::int64_t>(epoch);
}

WallTime to_wall(const std::string& zone, std::int64_t epoch) {
    const Java java;
    JNIEnv* env = java.env();
    const jobject id = env ? java.zone(zone) : nullptr;
    if (!id) {
        return system_to_wall(epoch);
    }
    const jclass instant = env->FindClass("java/time/Instant");
    const jobject moment = env->CallStaticObjectMethod(instant,
        env->GetStaticMethodID(instant, "ofEpochSecond", "(J)Ljava/time/Instant;"), static_cast<jlong>(epoch));
    const jobject zoned = env->CallObjectMethod(moment,
        env->GetMethodID(instant, "atZone", "(Ljava/time/ZoneId;)Ljava/time/ZonedDateTime;"), id);
    if (java.failed()) {
        return system_to_wall(epoch);
    }
    const jclass type = env->FindClass("java/time/ZonedDateTime");
    const auto field = [&](const char* getter) {
        return static_cast<int>(env->CallIntMethod(zoned, env->GetMethodID(type, getter, "()I")));
    };
    return {field("getYear"), field("getMonthValue"), field("getDayOfMonth"), field("getHour"), field("getMinute"),
        field("getSecond")};
}

#endif

}

#ifdef __ANDROID__
// Called when MainActivity loads the library.
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    scheduler::timezones::java_vm = vm;
    return JNI_VERSION_1_6;
}
#endif
