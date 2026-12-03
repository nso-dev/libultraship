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
#include <list>
#include <algorithm>

#include <stb_image.h>

#include "fast/resource/ResourceType.h"
#include "fast/resource/type/Texture.h"
#include "fast/ucodehandlers.h"
#include "libultraship/libultra/gbi.h"
#include "fast/lus_gbi.h"
#include "ship/Context.h"
#include "ship/resource/File.h"
#include "ship/resource/ResourceManager.h"
#include "ship/resource/archive/ArchiveManager.h"
#include "ship/resource/ResourceFactory.h"
#include "ship/resource/factory/JsonFactory.h"
#include "ship/resource/factory/ShaderFactory.h"
#include "ship/utils/binarytools/MemoryStream.h"
#include "ship/utils/binarytools/BinaryReader.h"
#include <tinyxml2.h>
#include <spdlog/spdlog.h>

/* NSO: pictures are decoded by the host's raylib (LoadImageFromMemory, exported by NSO like LoadFileData in nsozip.c). Same
 * stb_image underneath, so PNG/BMP give the same pixels as the stbi_load_from_memory call it replaces. struct NsoImage is raylib's
 * Image. The host raylib has no JPEG decoder, so .jpg/.jpeg stay on stbi (see LoadTexture). */
struct NsoImage {
    void* data;
    int width, height, mipmaps, format;
};
extern "C" NsoImage LoadImageFromMemory(const char* fileType, const unsigned char* fileData, int dataSize);
extern "C" void UnloadImage(NsoImage image);
extern "C" void ImageFormat(NsoImage* image, int newFormat);

/* A picture as a new[]'d RGBA8 buffer (w * h * 4), nullptr if it cannot be decoded. fileType is ".png" or ".bmp". */
uint8_t* NsoDecodeRgba(const char* fileType, const void* data, size_t size, int* w, int* h) {
    *w = *h = 0;
    NsoImage img = LoadImageFromMemory(fileType, (const unsigned char*)data, (int)size);
    if (img.data == nullptr) {
        return nullptr;
    }
    ImageFormat(&img, 7);   // PIXELFORMAT_UNCOMPRESSED_R8G8B8A8: gray, gray+alpha and RGB get alpha 255 and equal channels, as stbi's 4 channel request does
    const size_t bytes = (size_t)img.width * img.height * 4;
    uint8_t* out = new uint8_t[bytes];
    memcpy(out, img.data, bytes);
    *w = img.width;
    *h = img.height;
    UnloadImage(img);
    return out;
}

namespace Fast {
int8_t GetEndOpcodeByUCode(UcodeHandlers ucode) {   // was in DisplayListFactory.cpp
    switch (ucode) {
        case ucode_f3d:
        case ucode_f3db:
        case ucode_f3dex:
        case ucode_f3dexb:
            return F3DEX_G_ENDDL;
        case ucode_f3dex2:
        case ucode_s2dex:
            return F3DEX2_G_ENDDL;
        default:
            return -1;
    }
}
}

namespace NsoRes {
namespace {
struct Binary {   // one parsed Vertex / DisplayList / Matrix; the vectors never change after loading
    std::vector<Vtx> vtx;
    std::vector<Gfx> gfx;
    std::array<uint32_t, 16> mtx{};
    std::vector<char> raw;   // Light: the LightEntry bytes
    std::list<std::string> strs;   // XML DisplayList: the paths its commands point at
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

// XML DisplayList / Vertex (custom tracks, the HM intro). The old XML factories stay under #else.
#define NSO_NAME(x) { #x, (uint64_t)(x) }
#if defined(NSO_RLGL_STDMAP)   /* the original table; define this to bring it back */
const std::unordered_map<std::string, uint64_t> kNames = {   // G_* macro names the XML uses, by name
#else
/* NSO: a plain constant table (looked up one by one, XML display lists are rare). The unordered_map built ~150 strings at
 * startup and its initializer was ~11 KB of code. */
const std::pair<const char*, uint64_t> kNames[] = {   // G_* macro names the XML uses, by name
#endif
    NSO_NAME(G_MTX_PUSH), NSO_NAME(G_MTX_NOPUSH), NSO_NAME(G_MTX_LOAD), NSO_NAME(G_MTX_MUL),
    NSO_NAME(G_MTX_MODELVIEW), NSO_NAME(G_MTX_PROJECTION), NSO_NAME(G_SETOTHERMODE_H), NSO_NAME(G_SETOTHERMODE_L),
    NSO_NAME(G_IM_FMT_RGBA), NSO_NAME(G_IM_FMT_YUV), NSO_NAME(G_IM_FMT_CI), NSO_NAME(G_IM_FMT_IA), NSO_NAME(G_IM_FMT_I),
    NSO_NAME(G_IM_SIZ_4b), NSO_NAME(G_IM_SIZ_8b), NSO_NAME(G_IM_SIZ_16b), NSO_NAME(G_IM_SIZ_32b), NSO_NAME(G_IM_SIZ_DD),
    NSO_NAME(G_IM_SIZ_8b_LOAD_BLOCK), { "G_IM_SIZ_16b_LOAD_BLOCK", G_IM_SIZ_16b }, NSO_NAME(G_TX_MIRROR),
    NSO_NAME(G_TX_CLAMP), NSO_NAME(G_TT_NONE), NSO_NAME(G_TT_RGBA16), NSO_NAME(G_TT_IA16),
    NSO_NAME(G_SHADE), NSO_NAME(G_LIGHTING), NSO_NAME(G_SHADING_SMOOTH), NSO_NAME(G_ZBUFFER), NSO_NAME(G_TEXTURE_GEN),
    NSO_NAME(G_TEXTURE_GEN_LINEAR), NSO_NAME(G_CULL_BACK), NSO_NAME(G_CULL_FRONT), NSO_NAME(G_CULL_BOTH),
    NSO_NAME(G_FOG), NSO_NAME(G_CLIPPING), NSO_NAME(G_AD_PATTERN), NSO_NAME(G_AD_NOTPATTERN), NSO_NAME(G_AD_DISABLE),
    NSO_NAME(G_AD_NOISE), NSO_NAME(G_CD_MAGICSQ), NSO_NAME(G_CD_BAYER), NSO_NAME(G_CD_NOISE), NSO_NAME(G_CK_NONE),
    NSO_NAME(G_CK_KEY), NSO_NAME(G_TC_CONV), NSO_NAME(G_TC_FILTCONV), NSO_NAME(G_TC_FILT), NSO_NAME(G_TF_POINT),
    NSO_NAME(G_TF_AVERAGE), NSO_NAME(G_TF_BILERP), NSO_NAME(G_TL_TILE), NSO_NAME(G_TL_LOD), NSO_NAME(G_TD_CLAMP),
    NSO_NAME(G_TD_SHARPEN), NSO_NAME(G_TD_DETAIL), NSO_NAME(G_TP_NONE), NSO_NAME(G_TP_PERSP), NSO_NAME(G_CYC_1CYCLE),
    NSO_NAME(G_CYC_COPY), NSO_NAME(G_CYC_FILL), NSO_NAME(G_CYC_2CYCLE), NSO_NAME(G_PM_1PRIMITIVE),
    NSO_NAME(G_PM_NPRIMITIVE), NSO_NAME(G_ZS_PIXEL), NSO_NAME(G_ZS_PRIM), NSO_NAME(G_RM_FOG_SHADE_A),
    NSO_NAME(G_RM_FOG_PRIM_A), NSO_NAME(G_RM_PASS), NSO_NAME(G_RM_ADD), NSO_NAME(G_RM_ADD2), NSO_NAME(G_RM_NOOP),
    NSO_NAME(G_RM_OPA_SURF), NSO_NAME(G_RM_ZB_OPA_SURF), NSO_NAME(G_RM_ZB_OPA_SURF2), NSO_NAME(G_RM_ZB_OPA_DECAL),
    NSO_NAME(G_RM_ZB_OPA_DECAL2), NSO_NAME(G_RM_ZB_XLU_SURF), NSO_NAME(G_RM_ZB_XLU_SURF2), NSO_NAME(G_RM_ZB_XLU_DECAL),
    NSO_NAME(G_RM_ZB_XLU_DECAL2), NSO_NAME(G_RM_ZB_CLD_SURF), NSO_NAME(G_RM_ZB_CLD_SURF2),
    NSO_NAME(G_RM_AA_ZB_OPA_SURF), NSO_NAME(G_RM_AA_ZB_OPA_SURF2), NSO_NAME(G_RM_AA_ZB_XLU_SURF),
    NSO_NAME(G_RM_AA_ZB_XLU_SURF2), NSO_NAME(G_RM_AA_ZB_OPA_DECAL), NSO_NAME(G_RM_AA_ZB_OPA_DECAL2),
    NSO_NAME(G_RM_AA_ZB_XLU_DECAL), NSO_NAME(G_RM_AA_ZB_XLU_DECAL2), NSO_NAME(G_RM_AA_ZB_OPA_INTER),
    NSO_NAME(G_RM_AA_ZB_OPA_INTER2), NSO_NAME(G_RM_AA_ZB_XLU_INTER), NSO_NAME(G_RM_AA_ZB_XLU_INTER2),
    NSO_NAME(G_RM_AA_ZB_XLU_LINE), NSO_NAME(G_RM_AA_ZB_XLU_LINE2), NSO_NAME(G_RM_AA_ZB_DEC_LINE),
    NSO_NAME(G_RM_AA_ZB_DEC_LINE2), NSO_NAME(G_RM_AA_ZB_TEX_EDGE), NSO_NAME(G_RM_AA_ZB_TEX_EDGE2),
    NSO_NAME(G_RM_AA_ZB_TEX_INTER), NSO_NAME(G_RM_AA_ZB_TEX_INTER2), NSO_NAME(G_RM_AA_ZB_SUB_SURF),
    NSO_NAME(G_RM_AA_ZB_SUB_SURF2), NSO_NAME(G_RM_AA_ZB_PCL_SURF), NSO_NAME(G_RM_AA_ZB_PCL_SURF2),
    NSO_NAME(G_RM_AA_ZB_OPA_TERR), NSO_NAME(G_RM_AA_ZB_OPA_TERR2), NSO_NAME(G_RM_AA_ZB_TEX_TERR),
    NSO_NAME(G_RM_AA_ZB_TEX_TERR2), NSO_NAME(G_RM_AA_ZB_SUB_TERR), NSO_NAME(G_RM_AA_ZB_SUB_TERR2),
};
const std::pair<const char*, uint64_t> kCombine[] = {   // matched by prefix, in this order (as the factory did)
    NSO_NAME(G_CCMUX_COMBINED), NSO_NAME(G_CCMUX_TEXEL0), NSO_NAME(G_CCMUX_TEXEL1), NSO_NAME(G_CCMUX_PRIMITIVE),
    NSO_NAME(G_CCMUX_SHADE), NSO_NAME(G_CCMUX_ENVIRONMENT), NSO_NAME(G_CCMUX_1), NSO_NAME(G_CCMUX_NOISE),
    NSO_NAME(G_CCMUX_0), NSO_NAME(G_CCMUX_CENTER), NSO_NAME(G_CCMUX_K4), NSO_NAME(G_CCMUX_SCALE),
    NSO_NAME(G_CCMUX_COMBINED_ALPHA), NSO_NAME(G_CCMUX_TEXEL0_ALPHA), NSO_NAME(G_CCMUX_TEXEL1_ALPHA),
    NSO_NAME(G_CCMUX_PRIMITIVE_ALPHA), NSO_NAME(G_CCMUX_SHADE_ALPHA), NSO_NAME(G_CCMUX_ENV_ALPHA),
    NSO_NAME(G_CCMUX_LOD_FRACTION), NSO_NAME(G_CCMUX_PRIM_LOD_FRAC), NSO_NAME(G_CCMUX_K5), NSO_NAME(G_ACMUX_COMBINED),
    NSO_NAME(G_ACMUX_TEXEL0), NSO_NAME(G_ACMUX_TEXEL1), NSO_NAME(G_ACMUX_PRIMITIVE), NSO_NAME(G_ACMUX_SHADE),
    NSO_NAME(G_ACMUX_ENVIRONMENT), NSO_NAME(G_ACMUX_1), NSO_NAME(G_ACMUX_0), NSO_NAME(G_ACMUX_LOD_FRACTION),
    NSO_NAME(G_ACMUX_PRIM_LOD_FRAC),
};
#if defined(NSO_RLGL_STDMAP)
uint64_t Name(const char* s, uint64_t def = 0) {
    auto it = s ? kNames.find(s) : kNames.end();
    return it != kNames.end() ? it->second : def;
}
#else
uint64_t Name(const char* s, uint64_t def = 0) {
    if (s) {
        for (const auto& [name, value] : kNames) {   // first match, as the map's initializer kept the first of a duplicate
            if (strcmp(s, name) == 0) return value;
        }
    }
    return def;
}
#endif
uint32_t Combine(const char* s) {
    for (const auto& [name, value] : kCombine) {
        if (s && strncmp(s, name, strlen(name)) == 0) return (uint32_t)value;
    }
    return G_CCMUX_1;
}
uint64_t Flags(const tinyxml2::XMLElement* e) {   // <SetGeometryMode G_ZBUFFER="1" .../>: OR of the attribute names
    uint64_t f = 0;
    for (auto a = e->FirstAttribute(); a; a = a->Next()) f |= Name(a->Name());
    return f;
}
bool Segmented(const std::string& p) {   // ">0x0700..." is a segment address, anything else a resource path
    return p.size() > 2 && p[0] == '>' && p[1] == '0' && (p[2] == 'x' || p[2] == 'X');
}

bool ParseXml(const std::vector<char>& b, Binary* out) {
    tinyxml2::XMLDocument doc;
    if (doc.Parse(b.data(), b.size()) != tinyxml2::XML_SUCCESS || doc.FirstChildElement() == nullptr) return false;
    const std::string root = doc.FirstChildElement()->Name();
    if (root == "Vertex") {
        for (auto c = doc.FirstChildElement()->FirstChildElement("Vtx"); c; c = c->NextSiblingElement("Vtx")) {
            Vtx v{};
            v.v.ob[0] = c->IntAttribute("X"), v.v.ob[1] = c->IntAttribute("Y"), v.v.ob[2] = c->IntAttribute("Z");
            v.v.tc[0] = c->IntAttribute("S"), v.v.tc[1] = c->IntAttribute("T");
            v.v.cn[0] = c->IntAttribute("R"), v.v.cn[1] = c->IntAttribute("G"), v.v.cn[2] = c->IntAttribute("B");
            v.v.cn[3] = c->IntAttribute("A");
            out->vtx.push_back(v);
        }
        out->ptr = out->vtx.empty() ? (void*)out->mtx.data() : (void*)out->vtx.data();
        return true;
    }
    if (root != "DisplayList") return false;
    std::vector<Gfx>& dl = out->gfx;
    auto str = [&](const char* s) { return (uintptr_t)out->strs.emplace_back(s ? s : "").c_str(); };
    for (auto c = doc.FirstChildElement()->FirstChildElement(); c; c = c->NextSiblingElement()) {
        const std::string n = c->Name();
        auto I = [&](const char* a) { return c->IntAttribute(a); };
        auto N = [&](const char* a, uint64_t def = 0) { return (uint32_t)Name(c->Attribute(a), def); };
        auto path = [&](const char* a) { const char* p = c->Attribute(a); return std::string(p ? p : ""); };
        auto tri = [&](int v0, int v1, int v2, int flag) {
            Gfx t = gsSP1TriangleOTR(v0, v1, v2, flag);
            t.words.w0 = (t.words.w0 & 0xFF000000) | v0;
            t.words.w1 |= (v1 << 16) | v2;
            return t;
        };
        auto otrPath = [&](Gfx t, uint32_t op, const std::string& p) {   // the command with a path instead of an address
            t.words.w0 = (t.words.w0 & 0x00FFFFFF) + (op << 24);
            t.words.w1 = str(p.c_str());
            return t;
        };
        Gfx g = gsDPPipeSync();
        if (n == "PipeSync") {
        } else if (n == "Texture") {
            g = gsSPTexture(I("S"), I("T"), I("Level"), I("Tile"), I("On"));
        } else if (n == "SetPrimColor") {
            g = gsDPSetPrimColor(I("M"), I("L"), I("R"), I("G"), I("B"), I("A"));
        } else if (n == "SetPrimDepth") {
            g = gsDPSetPrimDepth(I("Z"), I("DZ"));
        } else if (n == "SetFillColor") {
            g = gsDPSetFillColor(I("C"));
        } else if (n == "SetFogColor") {
            g = gsDPSetFogColor(I("R"), I("G"), I("B"), I("A"));
        } else if (n == "SetBlendColor") {
            g = gsDPSetBlendColor(I("R"), I("G"), I("B"), I("A"));
        } else if (n == "SetEnvColor") {
            g = gsDPSetEnvColor(I("R"), I("G"), I("B"), I("A"));
        } else if (n == "Grayscale") {
            g = gsSPGrayscale(c->BoolAttribute("Enabled"));
        } else if (n == "SetGrayscaleColor") {
            g = gsDPSetGrayscaleColor(I("R"), I("G"), I("B"), I("A"));
        } else if (n == "SetDepthSource") {
            g = gsDPSetDepthSource(I("Mode"));
        } else if (n == "SetAlphaCompare") {
            g = gsDPSetAlphaCompare(I("Mode"));
        } else if (n == "SetAlphaDither") {
            g = gsDPSetAlphaDither(I("Type"));
        } else if (n == "SetColorDither") {
            g = gsDPSetColorDither(I("Type"));
        } else if (n == "SetCombineKey") {
            g = gsDPSetCombineKey(I("Type"));
        } else if (n == "SetTextureFilter") {
            g = gsDPSetTextureFilter(I("Mode"));
        } else if (n == "SetTextureLOD") {
            g = gsDPSetTextureLOD(I("Mode"));
        } else if (n == "SetTextureDetail") {
            g = gsDPSetTextureDetail(I("Type"));
        } else if (n == "SetTexturePersp") {
            g = gsDPSetTexturePersp(I("Enable"));
        } else if (n == "PerspNormalize") {
            g = gsSPPerspNormalize(I("S"));
        } else if (n == "FogPosition") {
            g = gsSPFogPosition(I("Min"), I("Max"));
        } else if (n == "FogFactor") {
            g = gsSPFogFactor(I("FM"), I("FO"));
        } else if (n == "NumLites") {
            g = gsSPNumLights(I("Lites"));
        } else if (n == "Segment") {
            g = gsSPSegment(I("Seg"), I("Base"));
        } else if (n == "Matrix") {
            const std::string p = path("Path");
            if (Segmented(p)) {
                g = gsSPMatrix(strtol(p.c_str() + 1, NULL, 16) | 1, N("Param"));
            } else {
                g = otrPath({ gsSPMatrix(0, N("Param")) }, G_MTX_OTR_FILEPATH, p);
            }
        } else if (n == "PopMatrix") {
            g = gsSPPopMatrix(N("Param"));
        } else if (n == "SetCycleType") {
            g = gsDPSetCycleType(Flags(c));
        } else if (n == "PipelineMode") {
            g = gsDPPipelineMode(Flags(c));
        } else if (n == "TileSync") {
            g = gsDPTileSync();
        } else if (n == "LoadTile") {
            g = gsDPLoadTile(I("T"), I("Uls"), I("Ult"), I("Lrs"), I("Lrt"));
        } else if (n == "SetTextureLUT") {
            g = gsDPSetTextureLUT(N("Mode"));
        } else if (n == "LoadTLUTCmd") {
            g = gsDPLoadTLUTCmd(I("Tile"), I("Count"));
        } else if (n == "SetCombineLERP") {
            auto C = [&](const char* a) { return Combine(c->Attribute(a)); };
            g = gsDPSetCombineLERP_NoMacros(C("A0"), C("B0"), C("C0"), C("D0"), C("Aa0"), C("Ab0"), C("Ac0"), C("Ad0"),
                                            C("A1"), C("B1"), C("C1"), C("D1"), C("Aa1"), C("Ab1"), C("Ac1"), C("Ad1"));
        } else if (n == "LoadSync") {
            g = gsDPLoadSync();
        } else if (n == "LoadBlock") {
            g = gsDPLoadBlock(I("Tile"), I("Uls"), I("Ult"), I("Lrs"), I("Dxt"));
        } else if (n == "LoadBlockWide") {
            Gfx t[2] = { gsDPLoadBlockWide(I("Tile"), I("Uls"), I("Ult"), I("Lrs"), I("Dxt")) };
            dl.push_back(t[0]);
            g = t[1];
        } else if (n == "Triangle1") {
            g = tri(I("V00"), I("V01"), I("V02"), I("Flag0"));
        } else if (n == "Triangles2") {
#ifdef F3DEX_GBI_2
            g = gsSP2Triangles(I("V00"), I("V01"), I("V02"), I("Flag0"), I("V10"), I("V11"), I("V12"), I("Flag1"));
#else
            dl.push_back(tri(I("V00"), I("V01"), I("V02"), I("Flag0")));
            g = tri(I("V10"), I("V11"), I("V12"), I("Flag1"));
#endif
        } else if (n == "LoadVertices") {   // two words: the path, then count / buffer index / offset
            g.words.w0 = (uintptr_t)G_VTX_OTR_FILEPATH << 24;
            g.words.w1 = str(c->Attribute("Path"));
            dl.push_back(g);
            g.words.w0 = (uintptr_t)I("Count");
            g.words.w1 = (uintptr_t)((I("VertexBufferIndex") << 16) | I("VertexOffset"));
        } else if (n == "SetTextureImage") {
            const std::string p = path("Path");
            const uint32_t fmt = N("Format"), siz = N("Size", G_IM_SIZ_32b), width = I("Width");
            if (Segmented(p)) {
                g = { gsDPSetTextureImage(fmt, siz, width, std::stoul(p.substr(1), nullptr, 16) | 1) };
            } else {
                g = otrPath({ gsDPSetTextureImage(fmt, siz, width, 0) }, G_SETTIMG_OTR_FILEPATH, p);
            }
            dl.push_back(g);
            g = gsDPPipeSync();
        } else if (n == "SetTile") {
            g = gsDPSetTile(N("Format"), N("Size", G_IM_SIZ_32b), I("Line"), I("TMem"), I("Tile"), I("Palette"),
                            N("Cmt0") | N("Cmt1"), I("MaskT"), I("ShiftT"), N("Cms0") | N("Cms1"), I("MaskS"),
                            I("ShiftS"));
        } else if (n == "SetTileSize") {
            g = gsDPSetTileSize(I("T"), I("Uls"), I("Ult"), I("Lrs"), I("Lrt"));
        } else if (n == "SetOtherMode") {
            g = gsSPSetOtherMode(N("Cmd"), I("Sft"), I("Length"), (uint32_t)Flags(c));
        } else if (n == "LoadTextureBlock") {   // G_TX_NOMIRROR and G_TX_WRAP are 0
            const uint32_t fmt = I("Format"), siz = I("Size"), w = I("Width"), h = I("Height");
            const uint32_t cms = (c->Attribute("CMS_TXMirror") ? G_TX_MIRROR : 0) | (c->Attribute("CMS_TXClamp") ? G_TX_CLAMP : 0);
            const uint32_t cmt = (c->Attribute("CMT_TXMirror") ? G_TX_MIRROR : 0) | (c->Attribute("CMT_TXClamp") ? G_TX_CLAMP : 0);
            Gfx t[7] = {};
#define NSO_LTB(S) { Gfx x[7] = { gsDPLoadTextureBlock(0, fmt, G_IM_SIZ_##S, w, h, 0, cms, cmt, I("MaskS"), I("MaskT"), I("ShiftS"), I("ShiftT")) }; std::copy(x, x + 7, t); }
            if (siz == 0) NSO_LTB(4b) else if (siz == 1) NSO_LTB(8b) else if (siz == 2) NSO_LTB(16b) else if (siz == 3) NSO_LTB(32b)
            dl.push_back(otrPath({ gsDPSetTextureImage(fmt, siz, w, 0) }, G_SETTIMG_OTR_FILEPATH, path("Path")));
            dl.insert(dl.end(), t + 1, t + 7);
        } else if (n == "EndDisplayList") {
            g = gsSPEndDisplayList();
        } else if (n == "CullDisplayList") {
            g = gsSPCullDisplayList(I("Start"), I("End"));
        } else if (n == "ClipRatio") {   // then the PipeSync below, as the factory did
            Gfx t[4] = {};
            switch (I("Start")) {
#define NSO_CR(k) case k: { Gfx x[4] = { gsSPClipRatio(FRUSTRATIO_##k) }; std::copy(x, x + 4, t); } break;
                NSO_CR(1) NSO_CR(2) NSO_CR(3) NSO_CR(4) NSO_CR(5) NSO_CR(6)
            }
            dl.insert(dl.end(), t, t + 4);
        } else if (n == "JumpToDisplayList" || n == "CallDisplayList") {
            const std::string p = path("Path");
            const bool jump = n == "JumpToDisplayList";
            if (Segmented(p) && jump) {
                g = { gsSPBranchListOTRHash(std::stoul(p.substr(1), nullptr, 16) | 1) };
            } else if (Segmented(p)) {
                g = { gsSPDisplayList(std::stoul(p.substr(1), nullptr, 16) | 1) };
            } else if (jump) {
                g = gsSPBranchListOTRFilePath((char*)str(p.c_str()));
            } else {
                g = gsSPDisplayListOTRFilePath((char*)str(p.c_str()));
            }
        } else if (n == "ClearGeometryMode") {
            g = gsSPClearGeometryMode(Flags(c));
        } else if (n == "SetGeometryMode") {
            g = gsSPSetGeometryMode(Flags(c));
        } else if (n == "LightColor") {   // then the PipeSync below, as the factory did
            const uint32_t col = I("Col");
            Gfx t[2] = {};
            switch (I("N")) {
#define NSO_LC(k) case k: { Gfx x[2] = { gsSPLightColor(LIGHT_##k, col) }; std::copy(x, x + 2, t); } break;
                NSO_LC(1) NSO_LC(2) NSO_LC(3) NSO_LC(4) NSO_LC(5) NSO_LC(6) NSO_LC(7) NSO_LC(8)
            }
            dl.insert(dl.end(), t, t + 2);
        } else if (n == "SetRenderMode") {
            g = gsDPSetRenderMode(N("Mode1"), N("Mode2"));
        } else if (n == "PushShader" || n == "PopShader") {   // then the PipeSync below, as the factory did
            const char* shader = n == "PushShader" ? c->Attribute("Shader") : nullptr;
            Gfx t;
            t.words.w0 = (uintptr_t)_SHIFTL(n == "PushShader" ? G_PUSH_SHADER : G_POP_SHADER, 24, 8);
            t.words.w1 = shader ? str(shader) : 0;
            dl.push_back(t);
        } else {
            printf("DisplayListXML: Unknown node %s\n", n.c_str());
        }
        dl.push_back(g);
    }
    out->ptr = dl.data();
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
    if (file && file->Buffer && !file->Buffer->empty() && (*file->Buffer)[0] == '<') {   // XML DisplayList / Vertex
        auto out = std::make_unique<Binary>();
        std::lock_guard<std::mutex> lock(gMutex);
        if (!ParseXml(*file->Buffer, out.get())) {
            gNot.insert("b:" + path);
            return nullptr;
        }
        auto& slot = gBinary[path];
        if (!slot) slot = std::move(out);
        return slot.get();
    }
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
#if defined(NSO_RLGL_STBI)   /* the original; define this to bring it back */
            uint8_t* px = stbi_load_from_memory((const stbi_uc*)img->Buffer->data(), (int)img->Buffer->size(), &w, &h,
                                                nullptr, 4);
#else
            const bool jpeg = ext[1] == 'j' || ext[1] == 'J';   // .jpg .JPG .jpeg .JPEG: the host raylib cannot decode these
            uint8_t* px = jpeg ? stbi_load_from_memory((const stbi_uc*)img->Buffer->data(), (int)img->Buffer->size(), &w, &h,
                                                       nullptr, 4)
                               : NsoDecodeRgba(ext[1] == 'p' || ext[1] == 'P' ? ".png" : ".bmp", img->Buffer->data(),
                                               img->Buffer->size(), &w, &h);
#endif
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
    void* p = Manager()->GetResourceRawPointer(path);
    if (p == nullptr && gAlt) {   // alt assets on: XML display lists have no ResourceLoader factory, read them here (editor gizmo)
        if (Binary* b = LoadBinary(Clean(path))) {
            return b->ptr;
        }
        if (auto t = LoadTexture(Clean(path))) {   // a texture by pointer: the manager has no Texture factory either
            return t->GetRawPointer();
        }
    }
    return p;
}

void* BinaryPointer(const char* path) {
    const std::string p = Clean(path);
    if (gAlt) {   // alt assets on: an alt/ copy wins, otherwise read the normal file here (the manager has no DisplayList factory)
        if (Binary* b = LoadBinary("alt/" + p)) {
            return b->ptr;
        }
    }
    Binary* b = LoadBinary(p);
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
    auto res = Manager()->LoadResourceProcess(path);
    if (res == nullptr && gAlt) {   // alt assets on skipped LoadTexture above, and the manager has no Texture factory: read it here
        if (auto t = LoadTexture(Clean(path))) {
            return t;
        }
    }
    return res;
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
/* The ResourceManager and ResourceLoader of the RLGL build: one synchronous cache (path -> resource) and the
 * (format, type, version) -> factory table. The old ResourceManager.cpp / ResourceLoader.cpp stay under #else. */
namespace Ship {
ResourceIdentifier::ResourceIdentifier(const std::string& path, const uintptr_t owner, const std::shared_ptr<Archive> parent)
    : Path(path), Owner(owner), Parent(parent), mHash(CalculateHash()) {
}
ResourceIdentifier::ResourceIdentifier(std::string&& path, const uintptr_t owner, const std::shared_ptr<Archive> parent)
    : Path(std::move(path)), Owner(owner), Parent(parent), mHash(CalculateHash()) {
}
bool ResourceIdentifier::operator==(const ResourceIdentifier& rhs) const {
    return Owner == rhs.Owner && Path == rhs.Path && Parent == rhs.Parent;
}
size_t ResourceIdentifier::GetHash() const {
    return mHash;
}
size_t ResourceIdentifier::CalculateHash() {
    return std::hash<std::string>{}(Path) ^ (Owner * 31) ^ std::hash<void*>{}(Parent.get());
}
size_t ResourceIdentifierHash::operator()(const ResourceIdentifier& rcd) const {
    return rcd.GetHash();
}

ResourceLoader::ResourceLoader() {
    RegisterResourceFactory(std::make_shared<ResourceFactoryBinaryJsonV0>(), RESOURCE_FORMAT_BINARY, "Json",
                            static_cast<uint32_t>(ResourceType::Json), 0);
    RegisterResourceFactory(std::make_shared<ResourceFactoryBinaryShaderV0>(), RESOURCE_FORMAT_BINARY, "Shader",
                            static_cast<uint32_t>(ResourceType::Shader), 0);
}
ResourceLoader::~ResourceLoader() {
}
bool ResourceLoader::RegisterResourceFactory(std::shared_ptr<ResourceFactory> factory, uint32_t format,
                                             std::string typeName, uint32_t type, uint32_t version) {
    mResourceTypes.emplace(typeName, type);
    return mFactories.emplace(ResourceFactoryKey{ format, type, version }, factory).second;
}
uint32_t ResourceLoader::GetResourceType(const std::string& type) {
    auto it = mResourceTypes.find(type);
    return it != mResourceTypes.end() ? it->second : static_cast<uint32_t>(ResourceType::None);
}
std::shared_ptr<IResource> ResourceLoader::LoadResource(std::string filePath, std::shared_ptr<File> file,
                                                        std::shared_ptr<ResourceInitData> init) {
    if (file == nullptr || file->Buffer == nullptr || file->Buffer->empty()) {
        return nullptr;
    }
    const std::vector<char>& b = *file->Buffer;
    std::shared_ptr<tinyxml2::XMLDocument> xml;
    if (b[0] == '<') {
        xml = std::make_shared<tinyxml2::XMLDocument>();
        if (xml->Parse(b.data(), b.size()) != tinyxml2::XML_SUCCESS) {
            SPDLOG_ERROR("NsoRes: bad XML in {}", filePath);
            return nullptr;
        }
    }
    if (init == nullptr) {   // no init data given: read it from the OTR header or the XML root
        init = std::make_shared<ResourceInitData>();
        init->Path = filePath;
        init->Format = xml ? RESOURCE_FORMAT_XML : RESOURCE_FORMAT_BINARY;
        init->ByteOrder = Endianness::Native;
        init->IsCustom = xml != nullptr;
        init->Id = 0;
        if (xml) {
            init->Type = GetResourceType(xml->FirstChildElement()->Name());
            init->ResourceVersion = xml->FirstChildElement()->IntAttribute("Version");
        } else {
            if (b.size() < OTR_HEADER_SIZE) {
                return nullptr;
            }
            init->ByteOrder = (Endianness)b[0];
            init->IsCustom = b[1] != 0;
            auto stream = std::make_shared<MemoryStream>(file->Buffer);
            BinaryReader header(stream);
            header.SetEndianness(init->ByteOrder);
            header.Seek(4, SeekOffsetType::Start);
            init->Type = header.ReadUInt32();
            init->ResourceVersion = header.ReadUInt32();
            init->Id = header.ReadUInt64();
            file->BufferOffset = OTR_HEADER_SIZE;
        }
    }
    if (init->Format == RESOURCE_FORMAT_XML) {
        file->Reader = xml;
    } else {
        auto reader = std::make_shared<BinaryReader>(std::make_shared<MemoryStream>(file->Buffer, file->BufferOffset));
        reader->SetEndianness(init->ByteOrder);
        file->Reader = reader;
    }
    auto it = mFactories.find(ResourceFactoryKey{ init->Format, init->Type, (uint32_t)init->ResourceVersion });
    if (it == mFactories.end()) {
        SPDLOG_ERROR("NsoRes: no factory for type 0x{:X} v{} ({})", init->Type, init->ResourceVersion, filePath);
        return nullptr;
    }
    return it->second->ReadResource(file, init);
}

ResourceManager::ResourceManager() {
}
ResourceManager::~ResourceManager() {
}
void ResourceManager::Init(const std::vector<std::string>& archivePaths, const std::unordered_set<uint32_t>& validHashes,
                           int32_t) {
    mResourceLoader = std::make_shared<ResourceLoader>();
    mArchiveManager = std::make_shared<ArchiveManager>();
    mArchiveManager->Init(archivePaths, validHashes);
}
bool ResourceManager::IsLoaded() {
    return mArchiveManager != nullptr && mArchiveManager->IsLoaded();
}
std::shared_ptr<File> ResourceManager::LoadFileProcess(const std::string& filePath) {
    return mArchiveManager->LoadFile(filePath);
}
std::shared_ptr<File> ResourceManager::LoadFileProcess(const ResourceIdentifier& id) {
    return id.Parent ? id.Parent->LoadFile(id.Path) : mArchiveManager->LoadFile(id.Path);
}
std::shared_ptr<IResource> ResourceManager::LoadResourceProcess(const ResourceIdentifier& id, bool loadExact,
                                                                std::shared_ptr<ResourceInitData> init) {
    if (OtrSignatureCheck(id.Path.c_str())) {
        return LoadResourceProcess({ id.Path.substr(7), id.Owner, id.Parent }, loadExact, init);
    }
    if (!loadExact && mAltAssetsEnabled && !id.Path.starts_with(IResource::gAltAssetPrefix)) {
        if (auto alt = LoadResourceProcess({ IResource::gAltAssetPrefix + id.Path, id.Owner, id.Parent }, true, init)) {
            return alt;
        }
    }
    {
        std::lock_guard<std::mutex> lock(mMutex);
        auto it = mResourceCache.find(id);
        if (it != mResourceCache.end() && std::holds_alternative<std::shared_ptr<IResource>>(it->second)) {
            auto cached = std::get<std::shared_ptr<IResource>>(it->second);
            if (cached != nullptr && !cached->IsDirty()) {
                return cached;
            }
        }
    }
    auto resource = mResourceLoader->LoadResource(id.Path, LoadFileProcess(id), init);   // no lock: factories load children
    if (resource != nullptr) {
        std::lock_guard<std::mutex> lock(mMutex);
        mResourceCache.insert_or_assign(id, resource);
    }
    return resource;
}
std::shared_ptr<IResource> ResourceManager::LoadResourceProcess(const std::string& filePath, bool loadExact,
                                                                std::shared_ptr<ResourceInitData> init) {
    return LoadResourceProcess({ filePath, mDefaultCacheOwner, mDefaultCacheArchive }, loadExact, init);
}
std::shared_ptr<IResource> ResourceManager::LoadResource(const ResourceIdentifier& id, bool loadExact,
                                                         std::shared_ptr<ResourceInitData> init) {
    return LoadResourceProcess(id, loadExact, init);
}
std::shared_ptr<IResource> ResourceManager::LoadResource(const std::string& filePath, bool loadExact,
                                                         std::shared_ptr<ResourceInitData> init) {
    return LoadResourceProcess({ filePath, mDefaultCacheOwner, mDefaultCacheArchive }, loadExact, init);
}
std::shared_ptr<IResource> ResourceManager::LoadResource(uint64_t crc, bool loadExact,
                                                         std::shared_ptr<ResourceInitData> init) {
    const char* path = mArchiveManager->HashToCString(crc);
    return path ? LoadResource(std::string(path), loadExact, init) : nullptr;
}
std::shared_ptr<ArchiveManager> ResourceManager::GetArchiveManager() {
    return mArchiveManager;
}
std::shared_ptr<ResourceLoader> ResourceManager::GetResourceLoader() {
    return mResourceLoader;
}
size_t ResourceManager::UnloadResource(const ResourceIdentifier& id) {
    NsoRes::Unload(id.Path.c_str());
    std::lock_guard<std::mutex> lock(mMutex);
    return mResourceCache.erase(id);
}
size_t ResourceManager::UnloadResource(const std::string& filePath) {
    return UnloadResource({ filePath, mDefaultCacheOwner, mDefaultCacheArchive });
}
bool ResourceManager::OtrSignatureCheck(const char* fileName) {
    return strncmp(fileName, "__OTR__", 7) == 0;
}
void ResourceManager::SetAltAssetsEnabled(bool isEnabled) {
    NsoRes::SetAltAssets(isEnabled);
    mAltAssetsEnabled = isEnabled;
}
size_t ResourceManager::GetResourceSize(const char* name) {
    auto r = LoadResource(std::string(name));
    return r ? r->GetPointerSize() : 0;
}
size_t ResourceManager::GetResourceSize(uint64_t crc) {
    auto r = LoadResource(crc);
    return r ? r->GetPointerSize() : 0;
}
bool ResourceManager::GetResourceIsCustom(const char* name) {
    auto r = LoadResource(std::string(name));
    return r && r->GetInitData()->IsCustom;
}
bool ResourceManager::GetResourceIsCustom(uint64_t crc) {
    auto r = LoadResource(crc);
    return r && r->GetInitData()->IsCustom;
}
void* ResourceManager::GetResourceRawPointer(const char* name) {
    auto r = LoadResource(std::string(name));
    return r ? r->GetRawPointer() : nullptr;
}
void* ResourceManager::GetResourceRawPointer(uint64_t crc) {
    auto r = LoadResource(crc);
    return r ? r->GetRawPointer() : nullptr;
}
std::shared_ptr<std::vector<std::shared_ptr<IResource>>> ResourceManager::LoadResources(const std::string& searchMask) {
    auto out = std::make_shared<std::vector<std::shared_ptr<IResource>>>();
    for (const auto& path : *mArchiveManager->ListFiles(searchMask)) {
        out->push_back(LoadResource(path));
    }
    return out;
}
void ResourceManager::DirtyResources(const std::string& searchMask) {
    for (const auto& path : *mArchiveManager->ListFiles(searchMask)) {
        UnloadResource(path);   // the next load reads it again
    }
}
void ResourceManager::UnloadResources(const std::string& searchMask) {
    DirtyResources(searchMask);
}
#if defined(NSO_RLGL_WRITES)   /* NSO: no caller is linked (the scene editor writes through it); set this to bring the body back */
bool ResourceManager::WriteResource(const ResourceIdentifier& id, const std::vector<uint8_t>& data, bool unloadFile) {
    auto archive = id.Parent ? id.Parent : mArchiveManager->GetArchiveFromFile(id.Path);
    if (!archive || !mArchiveManager->WriteFile(archive, id.Path, data)) {
        return false;
    }
    if (unloadFile) {
        UnloadResource(id);
    }
    return true;
}
#else
bool ResourceManager::WriteResource(const ResourceIdentifier& id, const std::vector<uint8_t>& data, bool unloadFile) {
    return false;
}
#endif
} // namespace Ship
#endif

