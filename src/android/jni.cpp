#include "evihcra/core.hpp"
#include <jni.h>
#include <codecvt>
#include <locale>
#include <mutex>

namespace {
std::atomic_bool cancelled{false};
std::mutex task_mutex;
std::string utf8(JNIEnv *env, jstring value) {
    if (!value)
        return {};
    auto chars = env->GetStringChars(value, nullptr);
    if (!chars)
        throw evihcra::Error("unicode");
    std::u16string copy(reinterpret_cast<const char16_t *>(chars), env->GetStringLength(value));
    env->ReleaseStringChars(value, chars);
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.to_bytes(copy);
}
jstring java(JNIEnv *env, const std::string &value) {
    auto copy = std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.from_bytes(value);
    return env->NewString(reinterpret_cast<const jchar *>(copy.data()), static_cast<jsize>(copy.size()));
}
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_henglie_evihcra_Native_text(JNIEnv *env, jobject, jstring key, jstring language) {
    try {
        return java(env, evihcra::text(utf8(env, key), utf8(env, language)));
    } catch (...) {
        return env->NewStringUTF("");
    }
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_henglie_evihcra_Native_currentLocalTime(JNIEnv *env, jobject) {
    try {
        return java(env, evihcra::current_local_time_string());
    } catch (...) {
        return env->NewStringUTF("");
    }
}
extern "C" JNIEXPORT void JNICALL
Java_com_henglie_evihcra_Native_cancel(JNIEnv *, jobject) {
    cancelled = true;
}
// Returns positive byte count on success, -1 on invalid number, or -2 on overflow.
extern "C" JNIEXPORT jlong JNICALL
Java_com_henglie_evihcra_Native_parseByteSize(JNIEnv *env, jobject, jstring text) {
    try {
        auto bytes = evihcra::parse_byte_size(utf8(env, text), false);
        return static_cast<jlong>(bytes);
    } catch (const evihcra::Error &e) {
        return e.key == "size_overflow" ? -2 : -1;
    } catch (...) {
        return -1;
    }
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_henglie_evihcra_Native_execute(JNIEnv *env, jobject, jobjectArray paths, jstring output,
    jstring format, jstring codec, jstring encryption, jstring password, jdouble target,
    jboolean maximum, jboolean write, jstring language, jint level,
    jstring mtimeMode, jstring customMtime, jlong targetBytes) {
    using namespace evihcra;
    std::lock_guard<std::mutex> lock(task_mutex);
    cancelled = false;
    Options options;
    struct Clear {
        std::string &value;
        ~Clear() { std::fill(value.begin(), value.end(), '\0'); }
    } clear{options.password};
    std::string lang = "zh";
    try {
        lang = utf8(env, language);
        for (jsize i = 0; i < env->GetArrayLength(paths); ++i) {
            auto path = static_cast<jstring>(env->GetObjectArrayElement(paths, i));
            options.inputs.push_back(fs::u8path(utf8(env, path)));
            env->DeleteLocalRef(path);
        }
        options.output = fs::u8path(utf8(env, output));
        options.format = utf8(env, format);
        bool bloatli = options.format == "br" || options.format == "tar.br";
        options.codec = bloatli ? "bloatli" : utf8(env, codec);
        if (bloatli)
            options.bloatli_quality = static_cast<int>(level);
        options.encryption = utf8(env, encryption);
        options.password = utf8(env, password);
        if (!maximum && targetBytes > 0)
            options.target_size = static_cast<std::uint64_t>(targetBytes);
        else if (!maximum && targetBytes < 0)
            throw Error("number");
        else
            options.target = target;
        options.maximize = maximum;
        auto mode = utf8(env, mtimeMode);
        if (!mode.empty())
            options.mtime_mode = mode;
        if (options.mtime_mode == "custom")
            options.custom_mtime = utf8(env, customMtime);
        Control control{&cancelled, {}};
        auto result = write ? create_archive(options, control) : plan_archive(options, control);
        return java(env, plan_json(result, options, write));
    } catch (const Error &e) {
        return java(env, "{\"ok\":false,\"error\":\"" + e.key + "\",\"message\":\"" +
                         json_escape(text(e.key, lang)) + "\"}");
    } catch (const std::exception &) {
        return java(env, "{\"ok\":false,\"error\":\"filesystem\",\"message\":\"" +
                         json_escape(text("filesystem", lang)) + "\"}");
    }
}
