// PokéHub Emu – Teil des melonDS-Android-Forks, GPL-3.0
//
// JNI-Gegenstück zu Kotlin me.magnum.melonds.pokehub.PokeHubNative. Texte gehen als UTF-8-Bytes hin und her
// (ByteArray statt String): JNIs NewStringUTF erwartet „modifiziertes UTF-8“, das bei seltenen Zeichen abweicht.

#include <jni.h>

#include <string>
#include <vector>

#include "pokehub/PokeHubAndroid.h"

namespace {

constexpr int kInstance = 0;   // melonDS Android hat genau eine Emulator-Instanz (MelonDSAndroidJNI.cpp: setup(…, 0))

jbyteArray toBytes(JNIEnv* env, const std::string& text)
{
    jbyteArray out = env->NewByteArray(jsize(text.size()));
    if (out)
        env->SetByteArrayRegion(out, 0, jsize(text.size()), reinterpret_cast<const jbyte*>(text.data()));
    return out;
}

} // namespace

extern "C"
{

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_setup(JNIEnv* env, jobject thiz, jbyteArray gameDataJson, jstring filesDir)
{
    std::vector<uint8_t> data(size_t(env->GetArrayLength(gameDataJson)));
    if (!data.empty())
        env->GetByteArrayRegion(gameDataJson, 0, jsize(data.size()), reinterpret_cast<jbyte*>(data.data()));

    const char* dir = env->GetStringUTFChars(filesDir, nullptr);   // App-Pfad, nur ASCII
    const std::string dirCopy = dir ? dir : "";
    if (dir)
        env->ReleaseStringUTFChars(filesDir, dir);

    pokehub::setup(data, dirCopy);
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_liveRevision(JNIEnv* env, jobject thiz)
{
    return jlong(pokehub::liveRevision(kInstance));
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_liveJsonBytes(JNIEnv* env, jobject thiz)
{
    return toBytes(env, pokehub::liveJson(kInstance));
}

}
