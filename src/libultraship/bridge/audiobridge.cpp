#include "libultraship/bridge/audiobridge.h"
#include "ship/Context.h"
#include "ship/audio/Audio.h"
#include <cstdlib>

#if defined(__linux__)
/* NSO in-process module hooks (defined by the embedding module): sample frames buffered there, and
 * the game's audio taken there instead of libultraship's player. */
extern "C" int NsoLusAudioBuffered(void) __attribute__((weak));
extern "C" bool NsoLusCaptureAudio(const uint8_t* bytes, size_t length) __attribute__((weak));
#define NSO_LUS_AUDIO (std::getenv("NSO_EMBED_MODE") != nullptr && NsoLusAudioBuffered != nullptr)
#endif

extern "C" {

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

void SetAudioChannels(AudioChannelsSetting channels) {
    auto audio = Ship::Context::GetRawInstance()->GetAudio();
    if (audio == nullptr) {
        return;
    }

    audio->SetAudioChannels(channels);
}
}
