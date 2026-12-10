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

std::string fromBytes(JNIEnv* env, jbyteArray bytes)
{
    std::string text(size_t(bytes ? env->GetArrayLength(bytes) : 0), '\0');
    if (!text.empty())
        env->GetByteArrayRegion(bytes, 0, jsize(text.size()), reinterpret_cast<jbyte*>(text.data()));
    return text;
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

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_dataRevision(JNIEnv* env, jobject thiz)
{
    return jlong(pokehub::dataRevision());
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_setDataSourceNative(JNIEnv* env, jobject thiz, jboolean fromRom)
{
    pokehub::setDataSource(fromRom == JNI_TRUE);
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_boxJsonBytes(JNIEnv* env, jobject thiz, jint box)
{
    return toBytes(env, pokehub::boxJson(kInstance, box));
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_runRevision(JNIEnv* env, jobject thiz)
{
    return jlong(pokehub::runRevision(kInstance));
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_runJsonBytes(JNIEnv* env, jobject thiz)
{
    return toBytes(env, pokehub::runJson(kInstance));
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_runLogJsonBytes(JNIEnv* env, jobject thiz)
{
    return toBytes(env, pokehub::runLogJson(kInstance));
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_battleRevision(JNIEnv* env, jobject thiz)
{
    return jlong(pokehub::battleRevision(kInstance));
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_routesJsonBytes(JNIEnv* env, jobject thiz)
{
    return toBytes(env, pokehub::routesJson(kInstance));
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_reviveMonBytes(JNIEnv* env, jobject thiz, jbyteArray key)
{
    pokehub::reviveMon(kInstance, fromBytes(env, key));
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_markDeadBytes(JNIEnv* env, jobject thiz, jbyteArray key)
{
    pokehub::markDead(kInstance, fromBytes(env, key));
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_PokeHubNative_viewJsonBytes(JNIEnv* env, jobject thiz, jbyteArray name, jbyteArray args)
{
    return toBytes(env, pokehub::viewJson(fromBytes(env, name), fromBytes(env, args)));
}

// ── Duo (Gegenstück: Kotlin DuoNative) ──

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_linkActionBytes(JNIEnv* env, jobject thiz, jbyteArray act, jbyteArray a, jbyteArray b)
{
    return pokehub::duoLinkAction(fromBytes(env, act), fromBytes(env, a), fromBytes(env, b)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_fateActionBytes(JNIEnv* env, jobject thiz, jbyteArray act, jbyteArray a, jbyteArray b)
{
    return pokehub::duoFateAction(fromBytes(env, act), fromBytes(env, a), fromBytes(env, b)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_pickJsonBytes(JNIEnv* env, jobject thiz, jbyteArray key)
{
    return toBytes(env, pokehub::duoPickJson(fromBytes(env, key)));
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_tick(JNIEnv* env, jobject thiz, jlong nowMs)
{
    pokehub::duoTick(nowMs);
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_takeRequestsBytes(JNIEnv* env, jobject thiz)
{
    return toBytes(env, pokehub::duoTakeRequests());
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_httpDoneBytes(JNIEnv* env, jobject thiz, jint id, jint status, jbyteArray body)
{
    pokehub::duoHttpDone(id, status, fromBytes(env, body));
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_wsOpened(JNIEnv* env, jobject thiz, jint conn)
{
    pokehub::duoWsOpened(conn);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_wsMessageBytes(JNIEnv* env, jobject thiz, jint conn, jbyteArray text)
{
    pokehub::duoWsMessage(conn, fromBytes(env, text));
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_wsClosed(JNIEnv* env, jobject thiz, jint conn)
{
    pokehub::duoWsClosed(conn);
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_createNative(JNIEnv* env, jobject thiz)
{
    pokehub::duoCreate();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_joinBytes(JNIEnv* env, jobject thiz, jbyteArray code)
{
    pokehub::duoJoin(fromBytes(env, code));
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_leaveNative(JNIEnv* env, jobject thiz)
{
    pokehub::duoLeave();
}

JNIEXPORT void JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_clearErrorNative(JNIEnv* env, jobject thiz)
{
    pokehub::duoClearError();
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_revision(JNIEnv* env, jobject thiz)
{
    return jlong(pokehub::duoRevision());
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_pageJsonBytes(JNIEnv* env, jobject thiz)
{
    return toBytes(env, pokehub::duoPageJson());
}

JNIEXPORT jlong JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_linksRevision(JNIEnv* env, jobject thiz)
{
    return jlong(pokehub::duoLinksRevision());
}

JNIEXPORT jbyteArray JNICALL
Java_me_magnum_melonds_pokehub_DuoNative_linksJsonBytes(JNIEnv* env, jobject thiz)
{
    return toBytes(env, pokehub::duoLinksJson());
}

}
