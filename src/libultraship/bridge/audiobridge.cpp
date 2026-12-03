#include "libultraship/bridge/audiobridge.h"
#include "ship/Context.h"
#include "ship/audio/Audio.h"
#include <cstdlib>

#if defined(NSO_RLGL)   /* NSO: host raylib AudioStream plays the captured frames; hooks are in the embedding module */
extern "C" int NsoLusAudioBuffered(void) __attribute__((weak));
extern "C" bool NsoLusCaptureAudio(const uint8_t* bytes, size_t length) __attribute__((weak));
#elif defined(__linux__)
/* NSO in-process module hooks (defined by the embedding module): sample frames buffered there, and
 * the game's audio taken there instead of libultraship's player. */
extern "C" int NsoLusAudioBuffered(void) __attribute__((weak));
extern "C" bool NsoLusCaptureAudio(const uint8_t* bytes, size_t length) __attribute__((weak));
#define NSO_LUS_AUDIO (std::getenv("NSO_EMBED_MODE") != nullptr && NsoLusAudioBuffered != nullptr)
#endif

extern "C" {

#if defined(NSO_RLGL)   /* NSO: host raylib AudioStream plays the captured frames; no Ship::Audio */
int32_t AudioPlayerBuffered() {
    if (NsoLusAudioBuffered != nullptr) {
        return NsoLusAudioBuffered();
    }
    return 0;
}
#else
int32_t AudioPlayerBuffered() {
#if defined(__linux__)
    if (NSO_LUS_AUDIO) {
        return NsoLusAudioBuffered();
    }
#endif
    auto audio = Ship::Context::GetRawInstance()->GetAudio()->GetAudioPlayer();
    if (audio == nullptr) {
        return 0;
    }

    if (!audio->IsInitialized()) {
        return 0;
    }

    return audio->Buffered();
}
#endif

#if defined(NSO_RLGL)   /* NSO: the buffered target is 1100 (Engine.cpp Init audio settings); no Ship::Audio */
int32_t AudioPlayerGetDesiredBuffered() { return 1100; }
#else
int32_t AudioPlayerGetDesiredBuffered() {
    auto audio = Ship::Context::GetRawInstance()->GetAudio()->GetAudioPlayer();
#if defined(__linux__)
    if (NSO_LUS_AUDIO) {
        return audio != nullptr && audio->GetDesiredBuffered() > 0 ? audio->GetDesiredBuffered() : 1100;
    }
#endif
    if (audio == nullptr) {
        return 0;
    }

    if (!audio->IsInitialized()) {
        return 0;
    }

    return audio->GetDesiredBuffered();
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports; AudioPlayer* calls are untouched */
AudioChannelsSetting GetAudioChannels() { return audioStereo; }
#else
AudioChannelsSetting GetAudioChannels() {
    auto audio = Ship::Context::GetRawInstance()->GetAudio()->GetAudioPlayer();

    if (audio == nullptr) {
        return audioStereo;
    }

    return audio->GetAudioChannels();
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports; AudioPlayer* calls are untouched */
int32_t GetNumAudioChannels() { return 2; }
#else
int32_t GetNumAudioChannels() {
    auto audio = Ship::Context::GetRawInstance()->GetAudio()->GetAudioPlayer();

    if (audio == nullptr) {
        return 2;
    }

    return audio->GetNumOutputChannels();
}
#endif

#if defined(NSO_RLGL)   /* NSO: captured frames go to the host AudioStream; no Ship::Audio */
void AudioPlayerPlayFrame(const uint8_t* buf, size_t len) {
    if (NsoLusCaptureAudio != nullptr) {
        NsoLusCaptureAudio(buf, len);
    }
}
#else
void AudioPlayerPlayFrame(const uint8_t* buf, size_t len) {
#if defined(__linux__)
    if (NSO_LUS_AUDIO && NsoLusCaptureAudio != nullptr && NsoLusCaptureAudio(buf, len)) {
        return;
    }
#endif
    auto audio = Ship::Context::GetRawInstance()->GetAudio()->GetAudioPlayer();
    if (audio == nullptr) {
        return;
    }

    if (!audio->IsInitialized()) {
        return;
    }

    audio->Play(buf, len);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no Ship::Audio; menus.c set_sound_mode is a no-op (capture is pre-Play) */
void SetAudioChannels(AudioChannelsSetting channels) { (void)channels; }
#else
void SetAudioChannels(AudioChannelsSetting channels) {
    auto audio = Ship::Context::GetRawInstance()->GetAudio();
    if (audio == nullptr) {
        return;
    }

    audio->SetAudioChannels(channels);
}
#endif
}
