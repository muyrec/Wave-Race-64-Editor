// Android platform layer: Storage Access Framework pickers through the Java activity.
// Copyright (c) 2026 Muyrec. MIT License.
#if defined(__ANDROID__)
#include "platform.h"
#include <SDL.h>
#include <jni.h>
#include <mutex>
#include <deque>

namespace platform {
static std::mutex gMu;
static std::deque<std::function<void()>> gQueue;
static std::function<void(std::vector<uint8_t>, std::string)> gOpenCb;
static std::function<void(bool, std::string)> gSaveCb;

static void callStatic(const char* name, const char* sig, jbyteArray arr = nullptr, jstring str = nullptr) {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    jclass cls = env->GetObjectClass(act);
    jmethodID m = env->GetStaticMethodID(cls, name, sig);
    if (m) { if (arr) env->CallStaticVoidMethod(cls, m, arr, str); else env->CallStaticVoidMethod(cls, m); }
    env->DeleteLocalRef(cls); env->DeleteLocalRef(act);
}
void openRom(std::function<void(std::vector<uint8_t>, std::string)> done) {
    gOpenCb = done;
    callStatic("openRomPicker", "()V");
}
void saveRom(const std::vector<uint8_t>& data, const std::string& name, std::function<void(bool, std::string)> done) {
    gSaveCb = done;
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jbyteArray arr = env->NewByteArray((jsize)data.size());
    env->SetByteArrayRegion(arr, 0, (jsize)data.size(), (const jbyte*)data.data());
    jstring s = env->NewStringUTF(name.c_str());
    callStatic("saveRomFile", "([BLjava/lang/String;)V", arr, s);
    env->DeleteLocalRef(arr); env->DeleteLocalRef(s);
}
void pump() {
    std::deque<std::function<void()>> q;
    { std::lock_guard<std::mutex> l(gMu); q.swap(gQueue); }
    for (auto& f : q) f();
}
float uiScale() {
    float ddpi = 0;
    if (SDL_GetDisplayDPI(0, &ddpi, nullptr, nullptr) != 0 || ddpi <= 0) ddpi = 400;
    float s = ddpi / 160.0f;  // Android dp
    return s < 1.5f ? 1.5f : s > 3.5f ? 3.5f : s;
}
bool isTouchDevice() { return true; }
std::string version() { return "1.4"; }
}

extern "C" JNIEXPORT void JNICALL Java_com_muyrec_wr64editor_EditorActivity_nativeOnRomPicked(JNIEnv* env, jclass, jbyteArray data, jstring name) {
    std::vector<uint8_t> v(env->GetArrayLength(data));
    env->GetByteArrayRegion(data, 0, (jsize)v.size(), (jbyte*)v.data());
    const char* n = env->GetStringUTFChars(name, nullptr); std::string nm = n; env->ReleaseStringUTFChars(name, n);
    std::lock_guard<std::mutex> l(platform::gMu);
    platform::gQueue.push_back([v = std::move(v), nm]() mutable { if (platform::gOpenCb) platform::gOpenCb(std::move(v), nm); });
}
extern "C" JNIEXPORT void JNICALL Java_com_muyrec_wr64editor_EditorActivity_nativeOnSaved(JNIEnv* env, jclass, jboolean ok, jstring msg) {
    const char* n = env->GetStringUTFChars(msg, nullptr); std::string m = n; env->ReleaseStringUTFChars(msg, n);
    std::lock_guard<std::mutex> l(platform::gMu);
    platform::gQueue.push_back([ok, m]() { if (platform::gSaveCb) platform::gSaveCb(ok, m); });
}
#endif
