/* NSO: Fast3D's rendering API on raylib's rlgl (see include/fast/backends/gfx_rlgl.h). Follows
 * gfx_opengl.cpp call for call; every GL call goes through NSO's rlgl. */
#include "ship/window/Window.h"
#if defined(ENABLE_OPENGL) && defined(NSO_RLGL)

#include <stdint.h>
#include <stdio.h>
#include <algorithm>
#include <optional>

#include "fast/backends/gfx_rlgl.h"
#include "fast/backends/gfx_nso.h"
#include "fast/interpreter.h"
#include "ship/Context.h"
#include "ship/config/ConsoleVariable.h"
#include "ship/resource/factory/ShaderFactory.h"
#include <prism/processor.h>
#include <spdlog/spdlog.h>

#include <rlgl.h>   /* NSO's raylib (shared): declarations only, the calls resolve to NSO's copy */

namespace Fast {
/* gfx_opengl.cpp's combiner helpers (shared, NSO_RLGL) */
prism::ContextTypes* append_formula(prism::ContextTypes* _, prism::ContextTypes* a_arg, prism::ContextTypes* a_single,
                                    prism::ContextTypes* a_mult, prism::ContextTypes* a_mix,
                                    prism::ContextTypes* a_with_alpha, prism::ContextTypes* a_only_alpha,
                                    prism::ContextTypes* a_alpha, prism::ContextTypes* a_first_cycle);
std::optional<std::string> opengl_include_fs(const std::string& path);

namespace {
constexpr size_t kVboBytes = 16u << 20;   /* streamed vertices, written round the buffer */
constexpr int kDepthBits = 24;

uint32_t CmToRl(uint32_t val) {
    switch (val) {
        case G_TX_NOMIRROR | G_TX_CLAMP: return RL_TEXTURE_WRAP_CLAMP;
        case G_TX_MIRROR | G_TX_WRAP: return RL_TEXTURE_WRAP_MIRROR_REPEAT;
        case G_TX_MIRROR | G_TX_CLAMP: return RL_TEXTURE_WRAP_MIRROR_CLAMP;
        case G_TX_NOMIRROR | G_TX_WRAP: return RL_TEXTURE_WRAP_REPEAT;
    }
    return RL_TEXTURE_WRAP_REPEAT;
}

/* Insert text after the first line (#version) / before the last '}' (end of main). */
std::string AfterVersion(const std::string& s, const char* add) {
    const size_t nl = s.find('\n');
    if (nl == std::string::npos) return s;
    return s.substr(0, nl + 1) + add + s.substr(nl + 1);
}
std::string BeforeMainEnd(const std::string& s, const char* add) {
    const size_t end = s.rfind('}');
    if (end == std::string::npos) return s;
    return s.substr(0, end) + add + s.substr(end);
}

/* depth clamp: what is in front of the camera keeps its depth inside the clip range */
const char* kVsClamp = "    if (gl_Position.w > 0.0) gl_Position.z = clamp(gl_Position.z, -gl_Position.w, gl_Position.w);\n";
/* polygon offset for decals: factor * max depth slope + units * the smallest depth step */
const char* kFsDecalUniforms = "uniform float nso_zslope;\nuniform float nso_zunits;\n";
const char* kFsDecal =
    "    gl_FragDepth = clamp(gl_FragCoord.z + nso_zslope * max(abs(dFdx(gl_FragCoord.z)), abs(dFdy(gl_FragCoord.z)))"
    " + nso_zunits * (1.0 / 16777216.0), 0.0, 1.0);\n";

size_t sNumFloats = 0;
prism::ContextTypes* UpdateFloats(prism::ContextTypes* _, prism::ContextTypes* num) {
    sNumFloats += std::get<int>(*num);
    return nullptr;
}

std::string LoadShaderText(const CCFeatures& cc_features, const char* what) {
    auto init = std::make_shared<Ship::ResourceInitData>();
    init->Type = (uint32_t)Ship::ResourceType::Shader;
    init->ByteOrder = Ship::Endianness::Native;
    init->Format = RESOURCE_FORMAT_BINARY;
    const char* shaderName = Fast::gfx_get_shader(cc_features.shader_id);
    std::string path = "shaders/opengl/default.shader.glsl";
    if (nullptr != shaderName) {
        path = std::string(shaderName) + ".glsl";
    }
    auto res = std::static_pointer_cast<Ship::Shader>(
        Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(path, true, init));
    if (res == nullptr) {
        SPDLOG_ERROR("Failed to load default {} shader, missing f3d.o2r?", what);
        abort();
    }
    return *static_cast<std::string*>(res->GetRawPointer());
}

std::string BuildVsShader(const CCFeatures& cc_features) {
    sNumFloats = 4;
    prism::Processor processor;
    prism::ContextItems mContext = { { "VERTEX_SHADER", true },
                                     { "o_textures", M_ARRAY(cc_features.usedTextures, bool, 2) },
                                     { "o_clamp", M_ARRAY(cc_features.clamp, bool, 2, 2) },
                                     { "o_fog", cc_features.opt_fog },
                                     { "o_grayscale", cc_features.opt_grayscale },
                                     { "o_alpha", cc_features.opt_alpha },
                                     { "o_inputs", cc_features.numInputs },
                                     { "update_floats", (InvokeFunc)UpdateFloats },
                                     { "GLSL_VERSION", "#version 330 core" },
                                     { "attr", "in" },
                                     { "out", "out" },
                                     { "opengles", false } };
    processor.populate(mContext);
    processor.load(LoadShaderText(cc_features, "vertex"));
    processor.bind_include_loader(opengl_include_fs);
    return BeforeMainEnd(processor.process(), kVsClamp);
}
} // namespace

const char* GfxRenderingAPIRlgl::GetName() {
    return "OpenGL";   /* what the port's settings know; drawn through NSO's rlgl */
}

int GfxRenderingAPIRlgl::GetMaxTextureSize() {
    return 8192;   /* every GL 3.3 device; N64 textures are far smaller */
}

GfxClipParameters GfxRenderingAPIRlgl::GetClipParameters() {
    return { false, mFrameBuffers[mCurrentFrameBuffer].invertY };
}

std::string GfxRenderingAPIRlgl::BuildFsShader(const CCFeatures& cc_features) {
    prism::Processor processor;
    prism::ContextItems mContext = {
        { "VERTEX_SHADER", false },
        { "o_c", M_ARRAY(cc_features.c, int, 2, 2, 4) },
        { "o_alpha", cc_features.opt_alpha },
        { "o_fog", cc_features.opt_fog },
        { "o_texture_edge", cc_features.opt_texture_edge },
        { "o_noise", cc_features.opt_noise },
        { "o_2cyc", cc_features.opt_2cyc },
        { "o_alpha_threshold", cc_features.opt_alpha_threshold },
        { "o_invisible", cc_features.opt_invisible },
        { "o_grayscale", cc_features.opt_grayscale },
        { "o_prim_depth", cc_features.opt_prim_depth },
        { "o_textures", M_ARRAY(cc_features.usedTextures, bool, 2) },
        { "o_masks", M_ARRAY(cc_features.used_masks, bool, 2) },
        { "o_blend", M_ARRAY(cc_features.used_blend, bool, 2) },
        { "o_clamp", M_ARRAY(cc_features.clamp, bool, 2, 2) },
        { "o_inputs", cc_features.numInputs },
        { "o_do_mix", M_ARRAY(cc_features.do_mix, bool, 2, 2) },
        { "o_do_single", M_ARRAY(cc_features.do_single, bool, 2, 2) },
        { "o_do_multiply", M_ARRAY(cc_features.do_multiply, bool, 2, 2) },
        { "o_color_alpha_same", M_ARRAY(cc_features.color_alpha_same, bool, 2) },
        { "FILTER_THREE_POINT", FILTER_THREE_POINT },
        { "FILTER_LINEAR", FILTER_LINEAR },
        { "FILTER_NONE", FILTER_NONE },
        { "srgb_mode", mSrgbMode },
        { "SHADER_0", SHADER_0 },
        { "SHADER_INPUT_1", SHADER_INPUT_1 },
        { "SHADER_INPUT_2", SHADER_INPUT_2 },
        { "SHADER_INPUT_3", SHADER_INPUT_3 },
        { "SHADER_INPUT_4", SHADER_INPUT_4 },
        { "SHADER_INPUT_5", SHADER_INPUT_5 },
        { "SHADER_INPUT_6", SHADER_INPUT_6 },
        { "SHADER_INPUT_7", SHADER_INPUT_7 },
        { "SHADER_TEXEL0", SHADER_TEXEL0 },
        { "SHADER_TEXEL0A", SHADER_TEXEL0A },
        { "SHADER_TEXEL1", SHADER_TEXEL1 },
        { "SHADER_TEXEL1A", SHADER_TEXEL1A },
        { "SHADER_1", SHADER_1 },
        { "SHADER_COMBINED", SHADER_COMBINED },
        { "SHADER_NOISE", SHADER_NOISE },
        { "o_three_point_filtering", mCurrentFilterMode == FILTER_THREE_POINT },
        { "append_formula", (InvokeFunc)append_formula },
        { "GLSL_VERSION", "#version 330 core" },
        { "attr", "in" },
        { "opengles", false },
        { "core_opengl", true },
        { "texture", "texture" },
        { "vOutColor", "vOutColor" },
    };
    processor.populate(mContext);
    processor.load(LoadShaderText(cc_features, "fragment"));
    processor.bind_include_loader(opengl_include_fs);
    return processor.process();
}

bool GfxRenderingAPIRlgl::BuildProgram(ShaderProgram* prg, int v) {
    if (prg->prog[v] != 0) return true;
    std::string fs = prg->fs;
    if (v == 1) fs = BeforeMainEnd(AfterVersion(fs, kFsDecalUniforms), kFsDecal);
    const unsigned int id = rlLoadShaderProgram(prg->vs.c_str(), fs.c_str());
    if (id == 0) {
        SPDLOG_ERROR("NSO rlgl: shader program failed to build");
        abort();
    }
    prg->prog[v] = id;
    for (int i = 0; i < prg->numAttribs; i++) prg->attribLocations[v][i] = rlGetLocationAttrib(id, prg->attribNames[i]);
    prg->frameCountLocation[v] = rlGetLocationUniform(id, "frame_count");
    prg->noiseScaleLocation[v] = rlGetLocationUniform(id, "noise_scale");
    prg->primDepthLocation[v] = rlGetLocationUniform(id, "prim_depth");
    prg->textureWidthLocation[v] = rlGetLocationUniform(id, "texture_width");
    prg->textureHeightLocation[v] = rlGetLocationUniform(id, "texture_height");
    prg->textureFilteringLocation[v] = rlGetLocationUniform(id, "texture_filtering");
    if (v == 1) {
        prg->zSlopeLocation = rlGetLocationUniform(id, "nso_zslope");
        prg->zUnitsLocation = rlGetLocationUniform(id, "nso_zunits");
    }
    static const char* kSamplers[6] = { "uTex0", "uTex1", "uTexMask0", "uTexMask1", "uTexBlend0", "uTexBlend1" };
    rlEnableShader(id);
    for (int s = 0; s < 6; s++) {
        if (!prg->usedSampler[s]) continue;
        const int loc = rlGetLocationUniform(id, kSamplers[s]);
        rlSetUniform(loc, &s, RL_SHADER_UNIFORM_INT, 1);
    }
    if (mBoundShader != nullptr) {   /* the program in use changed: its attributes off */
        for (int i = 0; i < mBoundShader->numAttribs; i++)
            if (mBoundShader->attribLocations[mBoundVariant][i] >= 0)
                rlDisableVertexAttribute(mBoundShader->attribLocations[mBoundVariant][i]);
        mBoundShader = nullptr;
    }
    return true;
}

static const char* const kAttribNamesStatic[] = { "aVtxPos",      "aTexCoord0",     "aTexClampS0", "aTexClampT0",
                                                  "aTexCoord1",   "aTexClampS1",    "aTexClampT1", "aFog",
                                                  "aGrayscaleColor", "aInput1",     "aInput2",     "aInput3",
                                                  "aInput4",      "aInput5",        "aInput6",     "aInput7",
                                                  "aInput8" };

void GfxRenderingAPIRlgl::BindProgram(ShaderProgram* prg, int v) {
    if (prg == mBoundShader && v == mBoundVariant) return;
    if (mBoundShader != nullptr) {   /* the old program's attributes off */
        for (int i = 0; i < mBoundShader->numAttribs; i++)
            if (mBoundShader->attribLocations[mBoundVariant][i] >= 0)
                rlDisableVertexAttribute(mBoundShader->attribLocations[mBoundVariant][i]);
        mBoundShader = nullptr;
    }
    BuildProgram(prg, v);
    rlEnableShader(prg->prog[v]);
    rlEnableVertexBuffer(mVbo);
    const int stride = prg->numFloats * (int)sizeof(float);
    int pos = 0;
    for (int i = 0; i < prg->numAttribs; i++) {
        const int loc = prg->attribLocations[v][i];
        if (loc >= 0) {
            rlSetVertexAttribute(loc, prg->attribSizes[i], RL_FLOAT, false, stride, pos * (int)sizeof(float));
            rlEnableVertexAttribute(loc);
        }
        pos += prg->attribSizes[i];
    }
    const int frame = (int)mFrameCount;
    rlSetUniform(prg->frameCountLocation[v], &frame, RL_SHADER_UNIFORM_INT, 1);
    rlSetUniform(prg->noiseScaleLocation[v], &mCurrentNoiseScale, RL_SHADER_UNIFORM_FLOAT, 1);
    mBoundShader = prg;
    mBoundVariant = v;
}

void GfxRenderingAPIRlgl::UnloadShader(ShaderProgram* old_prg) {
    (void)old_prg;   /* attributes are switched in BindProgram */
}

void GfxRenderingAPIRlgl::LoadShader(ShaderProgram* new_prg) {
    mCurrentShaderProgram = new_prg;
    if (mBoundShader == new_prg && mBoundVariant >= 0) {   /* frame count / noise of this frame */
        const int frame = (int)mFrameCount;
        rlSetUniform(new_prg->frameCountLocation[mBoundVariant], &frame, RL_SHADER_UNIFORM_INT, 1);
        rlSetUniform(new_prg->noiseScaleLocation[mBoundVariant], &mCurrentNoiseScale, RL_SHADER_UNIFORM_FLOAT, 1);
    }
}

void GfxRenderingAPIRlgl::ClearShaderCache() {
    for (auto& [k, p] : mShaderProgramPool)
        for (unsigned int id : p.prog)
            if (id != 0) rlUnloadShaderProgram(id);
    mShaderProgramPool.clear();
    mBoundShader = nullptr;
    mBoundVariant = -1;
    mCurrentShaderProgram = nullptr;
}

ShaderProgram* GfxRenderingAPIRlgl::CreateAndLoadNewShader(uint64_t shader_id0, uint64_t shader_id1) {
    CCFeatures cc_features;
    gfx_cc_get_features(shader_id0, shader_id1, &cc_features);
    ShaderProgram* prg = &mShaderProgramPool[std::make_pair(shader_id0, shader_id1)];
    *prg = ShaderProgram{};
    prg->fs = BuildFsShader(cc_features);
    prg->vs = BuildVsShader(cc_features);

    size_t cnt = 0;
    auto add = [&](const char* name, uint8_t size) {
        prg->attribNames[cnt] = name;
        prg->attribSizes[cnt] = size;
        ++cnt;
    };
    add(kAttribNamesStatic[0], 4);
    for (int i = 0; i < 2; i++) {
        if (cc_features.usedTextures[i]) {
            add(kAttribNamesStatic[1 + i * 3], 2);
            for (int j = 0; j < 2; j++)
                if (cc_features.clamp[i][j]) add(kAttribNamesStatic[2 + i * 3 + j], 1);
        }
    }
    if (cc_features.opt_fog) add(kAttribNamesStatic[7], 4);
    if (cc_features.opt_grayscale) add(kAttribNamesStatic[8], 4);
    for (int i = 0; i < cc_features.numInputs; i++) add(kAttribNamesStatic[9 + i], cc_features.opt_alpha ? 4 : 3);

    prg->numAttribs = cnt;
    prg->numFloats = sNumFloats;
    prg->numInputs = cc_features.numInputs;
    prg->usedTextures[0] = cc_features.usedTextures[0];
    prg->usedTextures[1] = cc_features.usedTextures[1];
    prg->usedTextures[2] = cc_features.used_masks[0];
    prg->usedTextures[3] = cc_features.used_masks[1];
    prg->usedTextures[4] = cc_features.used_blend[0];
    prg->usedTextures[5] = cc_features.used_blend[1];
    for (int s = 0; s < 6; s++) prg->usedSampler[s] = prg->usedTextures[s];

    BuildProgram(prg, 0);
    LoadShader(prg);
    return prg;
}

ShaderProgram* GfxRenderingAPIRlgl::LookupShader(uint64_t shader_id0, uint64_t shader_id1) {
    auto it = mShaderProgramPool.find(std::make_pair(shader_id0, shader_id1));
    return it == mShaderProgramPool.end() ? nullptr : &it->second;
}

void GfxRenderingAPIRlgl::ShaderGetInfo(ShaderProgram* prg, uint8_t* numInputs, bool usedTextures[2]) {
    *numInputs = prg->numInputs;
    usedTextures[0] = prg->usedTextures[0];
    usedTextures[1] = prg->usedTextures[1];
}

/* ---- textures: Fast3D's ids are handles into mTextures (rlgl makes a new GL texture for a new size) ---- */

uint32_t GfxRenderingAPIRlgl::NewTexture() {
    uint32_t h;
    if (!mFreeHandles.empty()) {
        h = mFreeHandles.back();
        mFreeHandles.pop_back();
    } else {
        if (mTextures.empty()) mTextures.resize(1);   /* 0 = none */
        h = (uint32_t)mTextures.size();
        mTextures.emplace_back();
    }
    mTextures[h] = TextureRL{};
    return h;
}

void GfxRenderingAPIRlgl::DeleteTexture(uint32_t h) {
    if (h == 0 || h >= mTextures.size()) return;
    if (mTextures[h].id != 0) {
        for (auto& b : mBoundTex)
            if (b == mTextures[h].id) b = ~0u;
        rlUnloadTexture(mTextures[h].id);
    }
    mTextures[h] = TextureRL{};
    mFreeHandles.push_back(h);
}

void GfxRenderingAPIRlgl::BindTexture(int slot, uint32_t h) {
    if (mActiveSlot != slot) {
        mActiveSlot = slot;
        rlActiveTextureSlot(slot);
    }
    const unsigned int id = h < mTextures.size() ? mTextures[h].id : 0;
    if (mBoundTex[slot] != id) {
        mBoundTex[slot] = id;
        rlEnableTexture(id);
    }
}

/* rlgl's texture calls leave GL_TEXTURE_2D unbound on the active slot: bind it again */
void GfxRenderingAPIRlgl::RebindAfterRl() {
    if (mActiveSlot < 0) return;
    mBoundTex[mActiveSlot] = ~0u;
    BindTexture(mActiveSlot, mCurrentTextureIds[mActiveSlot]);
}

void GfxRenderingAPIRlgl::SelectTexture(int tile, uint32_t h) {
    if (h >= mTextures.size()) mTextures.resize(h + 1);
    BindTexture(tile, h);
    mCurrentTextureIds[tile] = h;
    mCurrentTile = tile;
}

void GfxRenderingAPIRlgl::ApplySampler(uint32_t h) {
    const TextureRL& t = mTextures[h];
    if (t.id == 0) return;
    if (t.minMag) {
        rlTextureParameters(t.id, RL_TEXTURE_MIN_FILTER, t.minMag);
        rlTextureParameters(t.id, RL_TEXTURE_MAG_FILTER, t.minMag);
    }
    if (t.wrapS) rlTextureParameters(t.id, RL_TEXTURE_WRAP_S, t.wrapS);
    if (t.wrapT) rlTextureParameters(t.id, RL_TEXTURE_WRAP_T, t.wrapT);
}

void GfxRenderingAPIRlgl::UploadTexture(const uint8_t* rgba32_buf, uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return;
    const uint32_t h = mCurrentTextureIds[mCurrentTile];
    if (h == 0 || h >= mTextures.size()) return;
    TextureRL& t = mTextures[h];
    if (t.id != 0 && t.width == width && t.height == height) {
        rlUpdateTexture(t.id, 0, 0, (int)width, (int)height, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, rgba32_buf);
    } else {
        if (t.id != 0) {
            for (auto& b : mBoundTex)
                if (b == t.id) b = ~0u;
            rlUnloadTexture(t.id);
        }
        t.id = rlLoadTexture(rgba32_buf, (int)width, (int)height, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
        t.width = width;
        t.height = height;
        ApplySampler(h);
    }
    RebindAfterRl();
}

void GfxRenderingAPIRlgl::SetSamplerParameters(int tile, bool linear_filter, uint32_t cms, uint32_t cmt) {
    const uint32_t h = mCurrentTextureIds[tile];
    if (h >= mTextures.size()) return;
    TextureRL& t = mTextures[h];
    t.minMag = linear_filter && mCurrentFilterMode == FILTER_LINEAR ? RL_TEXTURE_FILTER_LINEAR : RL_TEXTURE_FILTER_NEAREST;
    t.filtering = !linear_filter ? FILTER_LINEAR : FILTER_THREE_POINT;
    t.wrapS = (int)CmToRl(cms);
    t.wrapT = (int)CmToRl(cmt);
    if (mActiveSlot != tile) {
        mActiveSlot = tile;
        rlActiveTextureSlot(tile);
    }
    ApplySampler(h);
    RebindAfterRl();
}

/* ---- state ---- */

void GfxRenderingAPIRlgl::SetDepthTestAndMask(bool depth_test, bool z_upd) {
    mCurrentDepthTest = depth_test;
    mCurrentDepthMask = z_upd;
}

void GfxRenderingAPIRlgl::SetCurrentPrimDepth(float depth) {
    if (depth != mCurrentPrimDepth) {
        mCurrentPrimDepth = depth;
        mPrimDepthDirty = true;
    }
}

void GfxRenderingAPIRlgl::SetZmodeDecal(bool zmode_decal) {
    mCurrentZmodeDecal = zmode_decal;
}

void GfxRenderingAPIRlgl::SetViewport(int x, int y, int width, int height) {
    rlViewport(x, y, width, height);
}

void GfxRenderingAPIRlgl::SetScissor(int x, int y, int width, int height) {
    mScissor[0] = x;
    mScissor[1] = y;
    mScissor[2] = width;
    mScissor[3] = height;
    rlScissor(x, y, width, height);
}

void GfxRenderingAPIRlgl::SetUseAlpha(bool use_alpha) {
    const int8_t val = use_alpha ? 1 : 0;
    if (mLastBlendEnabled != val) {
        mLastBlendEnabled = val;
        if (use_alpha) rlEnableColorBlend();
        else rlDisableColorBlend();
    }
}

void GfxRenderingAPIRlgl::ApplyDepthState() {
    if (mCurrentDepthTest == mLastDepthTest && mCurrentDepthMask == mLastDepthMask) return;
    mLastDepthTest = mCurrentDepthTest;
    mLastDepthMask = mCurrentDepthMask;
    if (mCurrentDepthTest) {
        rlEnableDepthTest();
        if (mCurrentDepthMask) rlEnableDepthMask();
        else rlDisableDepthMask();
    } else {
        /* gfx_opengl: depth func GL_ALWAYS with writes on; rlgl has no depth func, so such
         * draws do not write depth here */
        if (mCurrentDepthMask && mDepthAlwaysDraws++ == 0)
            SPDLOG_INFO("NSO rlgl: z-update without z-compare drawn without depth writes");
        rlDisableDepthTest();
    }
}

void GfxRenderingAPIRlgl::DrawTriangles(float buf_vbo[], size_t buf_vbo_len, size_t buf_vbo_num_tris) {
    ShaderProgram* prg = mCurrentShaderProgram;
    if (prg == nullptr || buf_vbo_num_tris == 0) return;
    ApplyDepthState();
    rlEnableVertexArray(mVao);   /* core profile: an attribute pointer needs our VAO bound */

    const int v = mCurrentZmodeDecal ? 1 : 0;
    BindProgram(prg, v);
    if (v == 1) {   /* gfx_opengl's glPolygonOffset(SSDB, -2) */
        const int n64modeFactor = 120;
        const int noVanishFactor = 100;
        float ssdb = -2.0f;
        const float fbh = mCurrentFrameBuffer < mFrameBuffers.size() ? (float)mFrameBuffers[mCurrentFrameBuffer].height : 240.0f;
        switch (Ship::Context::GetRawInstance()->GetConsoleVariables()->GetInteger(CVAR_Z_FIGHTING_MODE, 0)) {
            case 1: ssdb = -1.0f * fbh / n64modeFactor; break;
            case 2: ssdb = -1.0f * fbh / noVanishFactor; break;
            default: ssdb = -2.0f; break;
        }
        const float units = -2.0f;
        rlSetUniform(prg->zSlopeLocation, &ssdb, RL_SHADER_UNIFORM_FLOAT, 1);
        rlSetUniform(prg->zUnitsLocation, &units, RL_SHADER_UNIFORM_FLOAT, 1);
    }

    rlSetUniform(prg->primDepthLocation[v], &mCurrentPrimDepth, RL_SHADER_UNIFORM_FLOAT, 1);
    if (prg->usedTextures[0] || prg->usedTextures[1]) {
        const TextureRL& t0 = mTextures[mCurrentTextureIds[0] < mTextures.size() ? mCurrentTextureIds[0] : 0];
        const TextureRL& t1 = mTextures[mCurrentTextureIds[1] < mTextures.size() ? mCurrentTextureIds[1] : 0];
        const int filtering[2] = { t0.filtering, t1.filtering };
        const int width[2] = { t0.width, t1.width };
        const int height[2] = { t0.height, t1.height };
        rlSetUniform(prg->textureFilteringLocation[v], filtering, RL_SHADER_UNIFORM_INT, 2);
        rlSetUniform(prg->textureWidthLocation[v], width, RL_SHADER_UNIFORM_INT, 2);
        rlSetUniform(prg->textureHeightLocation[v], height, RL_SHADER_UNIFORM_INT, 2);
    }

    /* the vertices go round the buffer, each draw starting on a whole vertex */
    const size_t stride = (size_t)prg->numFloats * sizeof(float);
    const size_t bytes = buf_vbo_len * sizeof(float);
    if (bytes > mVboSize) {   /* never expected (Fast3D flushes far smaller batches) */
        rlUnloadVertexBuffer(mVbo);
        mVboSize = bytes * 2;
        mVbo = rlLoadVertexBuffer(nullptr, (int)mVboSize, true);
        mVboPos = 0;
        mBoundShader = nullptr;
        BindProgram(prg, v);
    }
    size_t first = (mVboPos + stride - 1) / stride;
    if (first * stride + bytes > mVboSize) first = 0;
    rlUpdateVertexBuffer(mVbo, buf_vbo, (int)bytes, (int)(first * stride));
    rlDrawVertexArray((int)first, (int)(3 * buf_vbo_num_tris));
    mVboPos = first * stride + bytes;
}

void GfxRenderingAPIRlgl::Init() {
    mVao = rlLoadVertexArray();
    rlEnableVertexArray(mVao);
    mVboSize = kVboBytes;
    mVbo = rlLoadVertexBuffer(nullptr, (int)mVboSize, true);
    rlDisableVertexArray();
    mTextures.resize(1);
    (void)kDepthBits;

    mFrameBuffers.resize(1);   /* [0]: NSO's "screen", a texture the host draws */
    CreateFramebuffer();
    mFrameBuffers[0] = mFrameBuffers[1];
    mFrameBuffers.resize(1);
    mFrameBuffers[0].width = mFrameBuffers[0].height = 0;
}

void GfxRenderingAPIRlgl::OnResize() {
}

#if defined(__linux__)
extern "C" bool NsoLusNoiseFrame(uint32_t* frame) __attribute__((weak));
#endif

/* NSO's GL state around one game frame: its batch drawn first, its framebuffer, viewport and the
 * rlgl defaults put back at the end (EndFrame). Fast3D's caches start empty each frame. */
void GfxRenderingAPIRlgl::StartFrame() {
    rlDrawRenderBatchActive();
    mHostFbo = rlGetActiveFramebuffer();
    // rlEnableVertexArray(mVao);   (moved below: rlSetBlendMode flushes rlgl's batch, which leaves VAO 0 bound)
    rlDisableBackfaceCulling();
    rlSetBlendMode(RL_BLEND_ADDITIVE);   /* make rlgl issue the alpha blend function again */
    rlSetBlendMode(RL_BLEND_ALPHA);
    rlEnableVertexArray(mVao);
    mActiveSlot = -1;
    for (auto& t : mBoundTex) t = ~0u;
    mLastBlendEnabled = -1;
    mLastDepthTest = -1;
    mLastDepthMask = -1;
    mLastZmodeDecal = -1;
    mBoundShader = nullptr;
    mBoundVariant = -1;
    mPrimDepthDirty = true;
    mInFrame = true;
    mFrameCount++;
#if defined(__linux__)
    if (NsoLusNoiseFrame != nullptr) NsoLusNoiseFrame(&mFrameCount);
#endif
}

void GfxRenderingAPIRlgl::EndFrame() {
    if (!mInFrame) return;
    mInFrame = false;
    if (mBoundShader != nullptr)
        for (int i = 0; i < mBoundShader->numAttribs; i++)
            if (mBoundShader->attribLocations[mBoundVariant][i] >= 0)
                rlDisableVertexAttribute(mBoundShader->attribLocations[mBoundVariant][i]);
    mBoundShader = nullptr;
    rlDisableVertexArray();
    rlDisableVertexBuffer();
    rlDisableShader();
    for (int s = SHADER_MAX_TEXTURES - 1; s >= 0; s--) {
        rlActiveTextureSlot(s);
        rlDisableTexture();
    }
    mActiveSlot = 0;
    rlBindFramebuffer(RL_DRAW_FRAMEBUFFER, mHostFbo);
    rlBindFramebuffer(RL_READ_FRAMEBUFFER, mHostFbo);
    rlViewport(0, 0, rlGetFramebufferWidth(), rlGetFramebufferHeight());
    rlDisableScissorTest();
    rlDisableDepthTest();
    rlEnableDepthMask();
    rlColorMask(true, true, true, true);
    rlEnableColorBlend();
    rlEnableBackfaceCulling();   /* raylib's default */
}

bool GfxRenderingAPIRlgl::NsoFrameTexture(int fbId, uint32_t* tex, int* width, int* height, bool* flipY) {
    if (fbId < 0 || fbId >= (int)mFrameBuffers.size()) return false;
    const FramebufferRL& fb = mFrameBuffers[fbId];
    *tex = fb.colorTex;
    *width = (int)fb.width;
    *height = (int)fb.height;
    *flipY = !fb.invertY;
    return fb.colorTex != 0 && fb.width > 0;
}

void GfxRenderingAPIRlgl::FinishRender() {
}

/* ---- framebuffers: colour and depth textures on an rlgl framebuffer ---- */

void GfxRenderingAPIRlgl::BindCurrentFramebuffer() {
    rlEnableFramebuffer(mFrameBuffers[mCurrentFrameBuffer].fbo);
}

int GfxRenderingAPIRlgl::CreateFramebuffer() {
    FramebufferRL fb;
    fb.fbo = rlLoadFramebuffer();
    fb.colorTex = rlLoadTexture(nullptr, 1, 1, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8, 1);
    rlTextureParameters(fb.colorTex, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR);
    rlTextureParameters(fb.colorTex, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);
    rlFramebufferAttach(fb.fbo, fb.colorTex, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    fb.texHandle = NewTexture();
    mTextures[fb.texHandle].id = fb.colorTex;
    mTextures[fb.texHandle].width = mTextures[fb.texHandle].height = 1;
    const size_t i = mFrameBuffers.size();
    mFrameBuffers.push_back(fb);
    if (mInFrame) BindCurrentFramebuffer();
    RebindAfterRl();
    return (int)i;
}

void GfxRenderingAPIRlgl::UpdateFramebufferParameters(int fb_id, uint32_t width, uint32_t height, uint32_t msaa_level,
                                                      bool opengl_invertY, bool render_target, bool has_depth_buffer,
                                                      bool can_extract_depth) {
    (void)msaa_level;   /* no MSAA here */
    (void)render_target;
    (void)can_extract_depth;
    FramebufferRL& fb = mFrameBuffers[fb_id];
    width = std::max(width, 1U);
    height = std::max(height, 1U);
    const bool resized = fb.width != width || fb.height != height;
    if (resized) {
        for (auto& b : mBoundTex)
            if (b == fb.colorTex) b = ~0u;
        rlUnloadTexture(fb.colorTex);
        fb.colorTex = rlLoadTexture(nullptr, (int)width, (int)height, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8, 1);
        rlTextureParameters(fb.colorTex, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR);
        rlTextureParameters(fb.colorTex, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);
        rlFramebufferAttach(fb.fbo, fb.colorTex, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
        if (fb.texHandle < mTextures.size()) {
            mTextures[fb.texHandle].id = fb.colorTex;
            mTextures[fb.texHandle].width = width;
            mTextures[fb.texHandle].height = height;
        }
    }
    if (has_depth_buffer && (resized || fb.depthTex == 0)) {
        if (fb.depthTex != 0) rlUnloadTexture(fb.depthTex);
        fb.depthTex = rlLoadTextureDepth((int)width, (int)height, false);
        rlFramebufferAttach(fb.fbo, fb.depthTex, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    } else if (!has_depth_buffer && fb.depthTex != 0) {
        rlFramebufferAttach(fb.fbo, 0, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        rlUnloadTexture(fb.depthTex);
        fb.depthTex = 0;
    }
    fb.width = width;
    fb.height = height;
    fb.has_depth_buffer = has_depth_buffer;
    fb.invertY = opengl_invertY;
    if (mInFrame) BindCurrentFramebuffer();   /* rlFramebufferAttach leaves framebuffer 0 bound */
    RebindAfterRl();
}

void GfxRenderingAPIRlgl::StartDrawToFramebuffer(int fb_id, float noise_scale) {
    if (noise_scale != 0.0f) mCurrentNoiseScale = 1.0f / noise_scale;
    mCurrentFrameBuffer = fb_id;
    BindCurrentFramebuffer();
}

void GfxRenderingAPIRlgl::ClearFramebuffer(bool color, bool depth) {
    rlDisableScissorTest();
    if (depth) rlEnableDepthMask();
    else rlDisableDepthMask();
    if (!color) rlColorMask(false, false, false, false);
    rlClearColor(0, 0, 0, 255);
    rlClearScreenBuffers();
    if (!color) rlColorMask(true, true, true, true);
    if (mCurrentDepthMask) rlEnableDepthMask();
    else rlDisableDepthMask();
    rlEnableScissorTest();
}

void GfxRenderingAPIRlgl::ClearDepthRegion(int x, int y, int w, int h) {
    rlEnableScissorTest();
    rlScissor(x, y, w, h);
    rlEnableDepthMask();
    rlColorMask(false, false, false, false);
    rlClearScreenBuffers();
    rlColorMask(true, true, true, true);
    if (mCurrentDepthMask) rlEnableDepthMask();
    else rlDisableDepthMask();
    rlScissor(mScissor[0], mScissor[1], mScissor[2], mScissor[3]);
}

void GfxRenderingAPIRlgl::ResolveMSAAColorBuffer(int fb_id_target, int fb_id_source) {
    const FramebufferRL& s = mFrameBuffers[fb_id_source];
    CopyFramebuffer(fb_id_target, fb_id_source, 0, 0, (int)s.width, (int)s.height, 0, 0,
                    (int)mFrameBuffers[fb_id_target].width, (int)mFrameBuffers[fb_id_target].height);
}

void* GfxRenderingAPIRlgl::GetFramebufferTextureId(int fb_id) {
    return (void*)(uintptr_t)mFrameBuffers[fb_id].colorTex;
}

void GfxRenderingAPIRlgl::SelectTextureFb(int fb_id) {
    SelectTexture(0, mFrameBuffers[fb_id].texHandle);
}

void GfxRenderingAPIRlgl::CopyFramebuffer(int fb_dst_id, int fb_src_id, int srcX0, int srcY0, int srcX1, int srcY1,
                                          int dstX0, int dstY0, int dstX1, int dstY1) {
    if (fb_dst_id >= (int)mFrameBuffers.size() || fb_src_id >= (int)mFrameBuffers.size()) return;
    const FramebufferRL& src = mFrameBuffers[fb_src_id];
    const FramebufferRL& dst = mFrameBuffers[fb_dst_id];
    if (!src.invertY) {   /* GL's origin is bottom left */
        const int temp = srcY1 - srcY0;
        srcY1 = (int)src.height - srcY0;
        srcY0 = srcY1 - temp;
    }
    if (src.invertY != dst.invertY) std::swap(srcY0, srcY1);
    rlDisableScissorTest();
    rlBindFramebuffer(RL_READ_FRAMEBUFFER, src.fbo);
    rlBindFramebuffer(RL_DRAW_FRAMEBUFFER, dst.fbo);
    /* rlBlitFramebuffer passes its "width/height" straight on as glBlitFramebuffer's X1/Y1 */
    rlBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, 0x00004000 /* GL_COLOR_BUFFER_BIT */);
    BindCurrentFramebuffer();
    rlEnableScissorTest();
}

void GfxRenderingAPIRlgl::ReadFramebufferToCPU(int fb_id, uint32_t width, uint32_t height, uint16_t* rgba16_buf) {
    if (fb_id >= (int)mFrameBuffers.size()) return;
    const FramebufferRL& fb = mFrameBuffers[fb_id];
    if (fb.colorTex == 0 || fb.width == 0) return;
    /* the whole colour texture (rows bottom up, as glReadPixels gave), then its lower-left part */
    auto* px = static_cast<uint8_t*>(
        rlReadTexturePixels(fb.colorTex, (int)fb.width, (int)fb.height, RL_PIXELFORMAT_UNCOMPRESSED_R8G8B8A8));
    RebindAfterRl();
    if (px == nullptr) return;
    const uint32_t w = std::min(width, fb.width), h = std::min(height, fb.height);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            const uint8_t* p = px + ((size_t)y * fb.width + x) * 4;
            const uint8_t r = (p[0] >> 3) & 0x1F, g = (p[1] >> 3) & 0x1F, b = (p[2] >> 3) & 0x1F, a = p[3] ? 1 : 0;
            rgba16_buf[y * width + x] = (r << 11) | (g << 6) | (b << 1) | a;
        }
    free(px);   /* rlgl's RL_MALLOC is malloc */
}

std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff>
GfxRenderingAPIRlgl::GetPixelDepth(int fb_id, const std::set<std::pair<float, float>>& coordinates) {
    (void)fb_id;
    static bool told = false;
    if (!told) {
        told = true;
        SPDLOG_INFO("NSO rlgl: no depth readback, GetPixelDepth answers far");
    }
    std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff> res;
    for (const auto& c : coordinates) res.emplace(c, (uint16_t)0xFFFC);
    return res;
}

void GfxRenderingAPIRlgl::SetTextureFilter(FilteringMode mode) {
    gfx_texture_cache_clear();
    mCurrentFilterMode = mode;
}

FilteringMode GfxRenderingAPIRlgl::GetTextureFilter() {
    return mCurrentFilterMode;
}

void GfxRenderingAPIRlgl::SetSrgbMode() {
    mSrgbMode = true;
}

ImTextureID GfxRenderingAPIRlgl::GetTextureById(int id) {
    return reinterpret_cast<ImTextureID>(id);
}
} // namespace Fast
#endif
