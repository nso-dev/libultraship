#include "libultraship/libultraship.h"

#if defined(NSO_RLGL)   /* NSO: default.sav is read and written by the host's raylib (LoadFileData / SaveFileData) */
extern "C" unsigned char* LoadFileData(const char* fileName, int* dataSize);
extern "C" void UnloadFileData(unsigned char* data);
extern "C" bool SaveFileData(const char* fileName, void* data, int dataSize);
#endif

extern "C" {

int32_t osEepromProbe(OSMesgQueue* mq) {
    return EEPROM_TYPE_4K;
}

int32_t osEepromLongRead(OSMesgQueue* mq, uint8_t address, uint8_t* buffer, int32_t length) {
    u8 content[512];
    s32 ret = -1;

#if defined(NSO_RLGL)
    const std::string save_file = Ship::Context::GetPathRelativeToAppDirectory("default.sav");
    int size = 0;
    unsigned char* data = LoadFileData(save_file.c_str(), &size);
    if (data == NULL) {
        return -1;
    }
    if (size >= 512) {   // fread(content, 1, 512) succeeded: the first 512 bytes, as before
        memcpy(content, data, 512);
        memcpy(buffer, content + address * 8, length);
        ret = 0;
    }
    UnloadFileData(data);
#else
    const std::string save_file = Ship::Context::GetPathRelativeToAppDirectory("default.sav");
    FILE* fp = fopen(save_file.c_str(), "rb");
    if (fp == NULL) {
        return -1;
    }
    if (fread(content, 1, 512, fp) == 512) {
        memcpy(buffer, content + address * 8, length);
        ret = 0;
    }
    fclose(fp);

#endif
    return ret;
}

int32_t osEepromRead(OSMesgQueue* mq, u8 address, u8* buffer) {
    return osEepromLongRead(mq, address, buffer, 8);
}

int32_t osEepromLongWrite(OSMesgQueue* mq, uint8_t address, uint8_t* buffer, int32_t length) {
    u8 content[512] = { 0 };
    if (address != 0 || length != 512) {
        osEepromLongRead(mq, 0, content, 512);
    }
    memcpy(content + address * 8, buffer, length);

#if defined(NSO_RLGL)
    const std::string save_file = Ship::Context::GetPathRelativeToAppDirectory("default.sav");
    return SaveFileData(save_file.c_str(), content, 512) ? 0 : -1;
#else
    const std::string save_file = Ship::Context::GetPathRelativeToAppDirectory("default.sav");
    FILE* fp = fopen(save_file.c_str(), "wb");
    if (fp == NULL) {
        return -1;
    }
    s32 ret = fwrite(content, 1, 512, fp) == 512 ? 0 : -1;
    fclose(fp);
    return ret;
#endif
}

int32_t osEepromWrite(OSMesgQueue* mq, uint8_t address, uint8_t* buffer) {
    return osEepromLongWrite(mq, address, buffer, 8);
}
}
