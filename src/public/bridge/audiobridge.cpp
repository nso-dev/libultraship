#include "public/bridge/audiobridge.h"
#include "Context.h"
#include "audio/Audio.h"
#include <cstdlib>

#if defined(__linux__)
/* NSO in-process module hooks (defined by the embedding module). */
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
    auto audio = Ship::Context::GetInstance()->GetAudio()->GetAudioPlayer();
    if (audio == nullptr) {
        return 0;
    }

    if (!audio->IsInitialized()) {
        return 0;
    }

    return audio->Buffered();
}

int32_t AudioPlayerGetDesiredBuffered() {
#if defined(__linux__)
    if (NSO_LUS_AUDIO) {
        return 8192;
    }
#endif
    auto audio = Ship::Context::GetInstance()->GetAudio()->GetAudioPlayer();
    if (audio == nullptr) {
        return 0;
    }

    if (!audio->IsInitialized()) {
        return 0;
    }

    return audio->GetDesiredBuffered();
}

AudioChannelsSetting GetAudioChannels() {
    auto audio = Ship::Context::GetInstance()->GetAudio()->GetAudioPlayer();

    if (audio == nullptr) {
        return audioStereo;
    }

    return audio->GetAudioChannels();
}

int32_t GetNumAudioChannels() {
    switch (GetAudioChannels()) {
        case audioSurround51:
            return 6;
        default:
            return 2;
    }
}

void AudioPlayerPlayFrame(const uint8_t* buf, size_t len) {
#if defined(__linux__)
    if (NSO_LUS_AUDIO && NsoLusCaptureAudio != nullptr && NsoLusCaptureAudio(buf, len)) {
        return;
    }
#endif
    auto audio = Ship::Context::GetInstance()->GetAudio()->GetAudioPlayer();
    if (audio == nullptr) {
        return;
    }

    if (!audio->IsInitialized()) {
        return;
    }

    audio->Play(buf, len);
}
}
