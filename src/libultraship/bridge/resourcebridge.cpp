#include "libultraship/bridge/resourcebridge.h"
#include "ship/Context.h"
#include <string>
#include <algorithm>

#include "fast/resource/type/Texture.h"
#include "ship/utils/StrHash64.h"
#include "ship/window/Window.h"
#if defined(NSO_RLGL)
#include "fast/nsores.h"
#endif

std::shared_ptr<Ship::IResource> ResourceLoad(const char* name) {
#if defined(NSO_RLGL)
    return NsoRes::LoadResource(name);   // Textures from NsoRes, anything else on to the ResourceManager
#endif
    return Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(name);
}

std::shared_ptr<Ship::IResource> ResourceLoad(uint64_t crc) {
#if defined(NSO_RLGL)
    if (const char* n = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->HashToCString(crc)) {
        return NsoRes::LoadResource(n);
    }
#endif
    return Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(crc);
}

extern "C" {

uint64_t ResourceGetCrcByName(const char* name) {
    return CRC64(name);
}

const char* ResourceGetNameByCrc(uint64_t crc) {
    return Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->HashToCString(crc);
}

size_t ResourceGetSizeByName(const char* name) {
    return Ship::Context::GetRawInstance()->GetResourceManager()->GetResourceSize(name);
}

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
size_t ResourceGetSizeByCrc(uint64_t crc) { return 0; }
#else
size_t ResourceGetSizeByCrc(uint64_t crc) {
    return Ship::Context::GetRawInstance()->GetResourceManager()->GetResourceSize(crc);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
uint8_t ResourceGetIsCustomByName(const char* name) { return 0; }
#else
uint8_t ResourceGetIsCustomByName(const char* name) {
    return Ship::Context::GetRawInstance()->GetResourceManager()->GetResourceIsCustom(name);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
uint8_t ResourceGetIsCustomByCrc(uint64_t crc) { return 0; }
#else
uint8_t ResourceGetIsCustomByCrc(uint64_t crc) {
    return Ship::Context::GetRawInstance()->GetResourceManager()->GetResourceIsCustom(crc);
}
#endif

void* ResourceGetDataByName(const char* name) {
#if defined(NSO_RLGL)
    return NsoRes::RawPointer(name);
#endif
    return Ship::Context::GetRawInstance()->GetResourceManager()->GetResourceRawPointer(name);
}

void* ResourceGetDataByCrc(uint64_t crc) {
#if defined(NSO_RLGL)
    return NsoRes::RawPointer(crc);
#endif
    return Ship::Context::GetRawInstance()->GetResourceManager()->GetResourceRawPointer(crc);
}

uint16_t ResourceGetTexWidthByName(const char* name) {
    const auto res = std::static_pointer_cast<Fast::Texture>(ResourceLoad(name));

    if (res != nullptr) {
        return res->Width;
    }

    SPDLOG_ERROR("Given texture path is a non-existent resource");
    return -1;
}

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
uint16_t ResourceGetTexWidthByCrc(uint64_t crc) { return -1; }
#else
uint16_t ResourceGetTexWidthByCrc(uint64_t crc) {
    const auto res = std::static_pointer_cast<Fast::Texture>(ResourceLoad(crc));

    if (res != nullptr) {
        return res->Width;
    }

    SPDLOG_ERROR("Given texture path is a non-existent resource");
    return -1;
}
#endif

uint16_t ResourceGetTexHeightByName(const char* name) {
    const auto res = std::static_pointer_cast<Fast::Texture>(ResourceLoad(name));

    if (res != nullptr) {
        return res->Height;
    }

    SPDLOG_ERROR("Given texture path is a non-existent resource");
    return -1;
}

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
uint16_t ResourceGetTexHeightByCrc(uint64_t crc) { return -1; }
#else
uint16_t ResourceGetTexHeightByCrc(uint64_t crc) {
    const auto res = std::static_pointer_cast<Fast::Texture>(ResourceLoad(crc));

    if (res != nullptr) {
        return res->Height;
    }

    SPDLOG_ERROR("Given texture path is a non-existent resource");
    return -1;
}
#endif

size_t ResourceGetTexSizeByName(const char* name) {
    const auto res = std::static_pointer_cast<Fast::Texture>(ResourceLoad(name));

    if (res != nullptr) {
        return res->ImageDataSize;
    }

    SPDLOG_ERROR("Given texture path is a non-existent resource");
    return -1;
}

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
size_t ResourceGetTexSizeByCrc(uint64_t crc) { return -1; }
#else
size_t ResourceGetTexSizeByCrc(uint64_t crc) {
    const auto res = std::static_pointer_cast<Fast::Texture>(ResourceLoad(crc));

    if (res != nullptr) {
        return res->ImageDataSize;
    }

    SPDLOG_ERROR("Given texture path is a non-existent resource");
    return -1;
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
void ResourceGetGameVersions(uint32_t* versions, size_t versionsSize, size_t* versionsCount) { *versionsCount = 0; }
#else
void ResourceGetGameVersions(uint32_t* versions, size_t versionsSize, size_t* versionsCount) {
    auto list = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->GetGameVersions();
    memcpy(versions, list.data(), std::min(versionsSize, list.size() * sizeof(uint32_t)));
    *versionsCount = list.size();
}
#endif

void ResourceLoadDirectoryAsync(const char* name) {
#if defined(NSO_RLGL)
    Ship::Context::GetRawInstance()->GetResourceManager()->LoadResources(name);   // no thread pool: synchronous
#else
    Ship::Context::GetRawInstance()->GetResourceManager()->LoadResourcesAsync(name);
#endif
}

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
uint32_t ResourceHasGameVersion(uint32_t hash) { return 0; }
#else
uint32_t ResourceHasGameVersion(uint32_t hash) {
    auto list = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->GetGameVersions();
    return std::find(list.begin(), list.end(), hash) != list.end();
}
#endif

void ResourceLoadDirectory(const char* name) {
    Ship::Context::GetRawInstance()->GetResourceManager()->LoadResources(name);
}

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
void ResourceDirtyDirectory(const char* name) {}
#else
void ResourceDirtyDirectory(const char* name) {
    Ship::Context::GetRawInstance()->GetResourceManager()->DirtyResources(name);
}
#endif

void ResourceDirtyByName(const char* name) {
    auto resource = ResourceLoad(name);

    if (resource != nullptr) {
        resource->Dirty();
    }
}

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void ResourceDirtyByCrc(uint64_t crc) {}
#else
void ResourceDirtyByCrc(uint64_t crc) {
    auto resource = ResourceLoad(crc);

    if (resource != nullptr) {
        resource->Dirty();
    }
}
#endif

void ResourceUnloadByName(const char* name) {
    Ship::Context::GetRawInstance()->GetResourceManager()->UnloadResource(name);
}

void ResourceUnloadByCrc(uint64_t crc) {
    ResourceUnloadByName(ResourceGetNameByCrc(crc));
}

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
void ResourceUnloadDirectory(const char* name) {}
#else
void ResourceUnloadDirectory(const char* name) {
    Ship::Context::GetRawInstance()->GetResourceManager()->UnloadResources(name);
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
uint32_t IsResourceManagerLoaded() { return 1; }
#else
uint32_t IsResourceManagerLoaded() {
    return Ship::Context::GetRawInstance()->GetResourceManager()->IsLoaded();
}
#endif
}
