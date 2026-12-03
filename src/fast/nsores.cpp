#include "fast/nsores.h"
#include "fast/resource/type/Light.h"

#if defined(NSO_RLGL)
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <stb_image.h>

#include "fast/resource/ResourceType.h"
#include "fast/resource/type/Texture.h"
#include "fast/ucodehandlers.h"
#include "libultraship/libultra/gbi.h"
#include "ship/Context.h"
#include "ship/resource/File.h"
#include "ship/resource/ResourceManager.h"
#include "ship/resource/archive/ArchiveManager.h"

namespace Fast {
int8_t GetEndOpcodeByUCode(UcodeHandlers ucode);   // DisplayListFactory.cpp
}

namespace NsoRes {
namespace {
struct Binary {   // one parsed Vertex / DisplayList / Matrix; the vectors never change after loading
    std::vector<Vtx> vtx;
    std::vector<Gfx> gfx;
    std::array<uint32_t, 16> mtx{};
    std::vector<char> raw;   // Light: the LightEntry bytes
    void* ptr = nullptr;   // what RawPointer returns
};
std::mutex gMutex;
std::unordered_map<std::string, std::unique_ptr<Binary>> gBinary;
std::unordered_map<std::string, std::shared_ptr<Ship::IResource>> gTexture;
std::unordered_set<std::string> gNot;   // paths that are not ours (checked once, then straight to the ResourceManager)
std::atomic<bool> gAlt{ false };

std::shared_ptr<Ship::ResourceManager> Manager() {
    return Ship::Context::GetRawInstance()->GetResourceManager();
}

std::string Clean(const char* path) {
    std::string p = path ? path : "";
    return p.rfind("__OTR__", 0) == 0 ? p.substr(7) : p;
}

uint32_t U32(const std::vector<char>& b, size_t at) {
    uint32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);   // the archives are little endian, as the host
    return v;
}

/* the 64 byte OTR header: byte 0 byte order (0 = little, as the host), type at 4, version at 8 */
bool Header(const Ship::File& f, uint32_t* type, uint32_t* version) {
    if (!f.Buffer || f.Buffer->size() < OTR_HEADER_SIZE || (*f.Buffer)[0] != 0) {
        return false;   // XML, a PNG, big endian or too short: not ours
    }
    *type = U32(*f.Buffer, 4);
    *version = U32(*f.Buffer, 8);
    return true;
}

Binary* LoadBinary(const std::string& path) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        auto it = gBinary.find(path);
        if (it != gBinary.end()) {
            return it->second.get();
        }
        if (gNot.count("b:" + path)) {
            return nullptr;
        }
    }
    auto file = Manager()->GetArchiveManager()->LoadFile(path);
    uint32_t type, version;
    if (!file || !Header(*file, &type, &version) || version != 0 ||
        (type != static_cast<uint32_t>(Fast::ResourceType::Vertex) &&
         type != static_cast<uint32_t>(Fast::ResourceType::DisplayList) &&
         type != static_cast<uint32_t>(Fast::ResourceType::Matrix) &&
         type != static_cast<uint32_t>(Fast::ResourceType::Light))) {
        std::lock_guard<std::mutex> lock(gMutex);
        gNot.insert("b:" + path);
        return nullptr;
    }
    const std::vector<char>& b = *file->Buffer;
    auto out = std::make_unique<Binary>();
    size_t pos = OTR_HEADER_SIZE;
    if (type == static_cast<uint32_t>(Fast::ResourceType::Vertex)) {
        if (pos + 4 > b.size()) return nullptr;
        const uint32_t count = U32(b, pos);
        pos += 4;
        if (pos + (size_t)count * sizeof(Vtx) > b.size()) return nullptr;
        out->vtx.resize(count);
        std::memcpy(out->vtx.data(), b.data() + pos, (size_t)count * sizeof(Vtx));   // 16 bytes each, as in the file
        out->ptr = out->vtx.data() ? (void*)out->vtx.data() : (void*)out->mtx.data();
    } else if (type == static_cast<uint32_t>(Fast::ResourceType::DisplayList)) {
        if (pos >= b.size()) return nullptr;
        const auto ucode = (UcodeHandlers)(int8_t)b[pos++];
        while (pos % 8 != 0) pos++;
        const int8_t end = Fast::GetEndOpcodeByUCode(ucode);
        for (;;) {
            if (pos + 8 > b.size()) return nullptr;
            Gfx g;
            g.words.w0 = U32(b, pos);
            g.words.w1 = U32(b, pos + 4);
            pos += 8;
            const int8_t op = (int8_t)(g.words.w0 >> 24);
            if (op == G_SETTIMG_OTR_HASH || op == G_DL_OTR_HASH || op == G_VTX_OTR_HASH || op == G_BRANCH_Z_OTR ||
                op == G_MARKER || op == G_MTX_OTR || op == G_MOVEMEM_OTR) {   // 128 bit commands: two words more
                out->gfx.push_back(g);
                if (pos + 8 > b.size()) return nullptr;
                g.words.w0 = U32(b, pos);
                g.words.w1 = U32(b, pos + 4);
                pos += 8;
            }
            out->gfx.push_back(g);
            if (op == end) break;
        }
        out->ptr = out->gfx.data();
    } else if (type == static_cast<uint32_t>(Fast::ResourceType::Matrix)) {
        if (pos + 64 > b.size()) return nullptr;
        std::memcpy(out->mtx.data(), b.data() + pos, 64);
        out->ptr = out->mtx.data();
    } else if (type == static_cast<uint32_t>(Fast::ResourceType::Light)) {
        if (pos + sizeof(Fast::LightEntry) > b.size()) return nullptr;
        out->raw.assign(b.begin() + pos, b.begin() + pos + sizeof(Fast::LightEntry));
        out->ptr = out->raw.data();
    } else {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(gMutex);
    auto& slot = gBinary[path];
    if (!slot) slot = std::move(out);   // another thread may have been first: keep its pointers
    return slot.get();
}

std::shared_ptr<Ship::IResource> LoadTexture(const std::string& path) {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        auto it = gTexture.find(path);
        if (it != gTexture.end()) {
            return it->second;
        }
        if (gNot.count("t:" + path)) {
            return nullptr;
        }
    }
    auto archive = Manager()->GetArchiveManager();
    auto initData = std::make_shared<Ship::ResourceInitData>();
    initData->Path = path;
    initData->Type = static_cast<uint32_t>(Fast::ResourceType::Texture);
    initData->IsCustom = false;
    initData->ByteOrder = Ship::Endianness::Little;

    std::shared_ptr<Fast::Texture> tex;
    for (const char* ext : { ".png", ".PNG", ".jpg", ".JPG", ".jpeg", ".JPEG", ".bmp", ".BMP" }) {   // a picture beside it wins
        auto img = archive->LoadFile(path + ext);
        if (img && img->Buffer) {
            int w = 0, h = 0;
            uint8_t* px = stbi_load_from_memory((const stbi_uc*)img->Buffer->data(), (int)img->Buffer->size(), &w, &h,
                                                nullptr, 4);
            tex = std::make_shared<Fast::Texture>(initData);
            tex->ImageData = px;
            tex->Width = w;
            tex->Height = h;
            tex->Type = Fast::TextureType::RGBA32bpp;
            tex->ImageDataSize = w * h * 4;
            tex->Flags = TEX_FLAG_LOAD_AS_IMG;
            break;
        }
    }
    if (!tex) {
        auto file = archive->LoadFile(path);
        uint32_t type, version;
        if (!file || !Header(*file, &type, &version) || type != static_cast<uint32_t>(Fast::ResourceType::Texture) ||
            version > 1) {
            std::lock_guard<std::mutex> lock(gMutex);
            gNot.insert("t:" + path);
            return nullptr;
        }
        const std::vector<char>& b = *file->Buffer;
        const size_t fixed = version == 0 ? 16 : 28;   // V0: type w h size; V1: type w h flags hscale vscale size
        if (OTR_HEADER_SIZE + fixed > b.size()) return nullptr;
        size_t pos = OTR_HEADER_SIZE;
        tex = std::make_shared<Fast::Texture>(initData);
        tex->Type = (Fast::TextureType)U32(b, pos);
        tex->Width = U32(b, pos + 4);
        tex->Height = U32(b, pos + 8);
        pos += 12;
        if (version == 1) {
            tex->Flags = U32(b, pos);
            std::memcpy(&tex->HByteScale, b.data() + pos + 4, 4);
            std::memcpy(&tex->VPixelScale, b.data() + pos + 8, 4);
            pos += 12;
        }
        tex->ImageDataSize = U32(b, pos);
        pos += 4;
        if (pos + tex->ImageDataSize > b.size()) return nullptr;
        tex->mImageBuffer = file->Buffer;   // the pixels stay in the file's buffer: no copy
        tex->ImageData = (uint8_t*)b.data() + pos;
    }
    std::lock_guard<std::mutex> lock(gMutex);
    auto& slot = gTexture[path];
    if (!slot) slot = tex;
    return slot;
}
} // namespace

static void Trace(const char* kind, const char* path) {   // NSO_RES_TRACE=1: list what is left on the old ResourceManager
    static const bool on = getenv("NSO_RES_TRACE") != nullptr;
    static std::unordered_set<std::string> seen;
    if (on && seen.insert(std::string(kind) + path).second) {
        fprintf(stderr, "NSORES-FALLBACK %s %s\n", kind, path);
    }
}

void* RawPointer(const char* path) {
    if (!gAlt) {
        if (Binary* b = LoadBinary(Clean(path))) {
            return b->ptr;
        }
        if (auto t = LoadTexture(Clean(path))) {   // a texture asked for by pointer (palettes, tlut data)
            return t->GetRawPointer();
        }
    }
    Trace("raw", path);
    return Manager()->GetResourceRawPointer(path);
}

void* BinaryPointer(const char* path) {
    if (gAlt) {
        return nullptr;
    }
    Binary* b = LoadBinary(Clean(path));
    return b ? b->ptr : nullptr;
}

void* RawPointer(uint64_t crc) {
    const char* name = Manager()->GetArchiveManager()->HashToCString(crc);
    return name ? RawPointer(name) : Manager()->GetResourceRawPointer(crc);
}

std::shared_ptr<Ship::IResource> LoadResource(const char* path) {
    if (!gAlt) {
        if (auto t = LoadTexture(Clean(path))) {
            return t;
        }
    }
    Trace("load", path);
    return Manager()->LoadResourceProcess(path);
}

void Unload(const char* path) {
    const std::string p = Clean(path);
    std::lock_guard<std::mutex> lock(gMutex);
    gBinary.erase(p);
    gTexture.erase(p);
    gNot.erase("b:" + p);
    gNot.erase("t:" + p);
}

void SetAltAssets(bool enabled) {
    gAlt = enabled;
}
} // namespace NsoRes
#endif
