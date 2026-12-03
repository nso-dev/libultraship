#include "libultraship/libultraship.h"
#if defined(NSO_RLGL)
#include <atomic>
#include <chrono>
#include <thread>
#endif

extern "C" {

Uint32 __lusViCallback(Uint32 interval, void* param) {
    __OSEventState* es = &__osEventStateTab[OS_EVENT_VI];

    if (es && es->queue) {
        osSendMesg(es->queue, es->msg, OS_MESG_NOBLOCK);
    }

    return interval;
}

void osCreateViManager(OSPri pri) {
#if defined(NSO_RLGL)   /* NSO: one detached 16 ms ticker thread instead of an SDL timer */
    static std::atomic<bool> started{ false };
    if (!started.exchange(true)) {
        std::thread([]() {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                __lusViCallback(16, nullptr);
            }
        }).detach();
    }
#else
    SDL_AddTimer(16, &__lusViCallback, NULL);
#endif
}

void osViSetEvent(OSMesgQueue* queue, OSMesg mesg, uint32_t c) {

    __OSEventState* es = &__osEventStateTab[OS_EVENT_VI];

    es->queue = queue;
    es->msg = mesg;
}

void osViSwapBuffer(void* a) {
}

void osViSetSpecialFeatures(uint32_t a) {
}

void osViSetMode(OSViMode* a) {
}

void osViBlack(uint8_t a) {
}

void* osViGetNextFramebuffer() {
    return nullptr;
}

void* osViGetCurrentFramebuffer() {
    return nullptr;
}

void osViSetXScale(float a) {
}

void osViSetYScale(float a) {
}
}