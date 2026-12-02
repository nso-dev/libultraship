#pragma once
/* NSO: Fast3D's renderer on raylib's rlgl, in NSO's own GL context (PORT_CONTRACT.md 1: the
 * module calls NSO's raylib / rlgl, never OpenGL itself, never SDL). It replaces gfx_opengl in
 * the NSO build (NSO_CORE_GL): the same work, through rlgl's calls. What rlgl has no call for
 * is done in the shaders:
 *   - polygon offset (decal z-mode): a second program per combiner writes gl_FragDepth with the
 *     same slope-scaled bias glPolygonOffset gave;
 *   - depth clamp: the vertex shader keeps z inside the clip range of what is in front of the
 *     camera, so near geometry is not cut off;
 *   - depth func: rlgl's GL_LEQUAL throughout (gfx_opengl used GL_LESS outside decals).
 * No MSAA (NSO scales the picture itself) and no depth readback (GetPixelDepth answers "far"). */
#if defined(NSO_CORE_GL)
#include "gfx_rendering_api.h"
#include "../interpreter.h"

#include <map>
#include <string>
#include <vector>

namespace Fast {
struct ShaderProgram {
    unsigned int prog[2];         /* [0] normal, [1] decal (gl_FragDepth with the offset); 0 = not built */
    std::string vs, fs;           /* kept for the decal program, built the first time it is needed */
    uint8_t numInputs;
    bool usedTextures[SHADER_MAX_TEXTURES];
    uint8_t numFloats;
    uint8_t attribSizes[16];
    const char* attribNames[16];
    int attribLocations[2][16];
    uint8_t numAttribs;
    int frameCountLocation[2], noiseScaleLocation[2], primDepthLocation[2];
    int textureWidthLocation[2], textureHeightLocation[2], textureFilteringLocation[2];
    int zSlopeLocation, zUnitsLocation;   /* decal program */
    bool usedSampler[6];
};

struct FramebufferRL {
    uint32_t width = 0, height = 0;
    bool has_depth_buffer = false;
    bool invertY = false;
    unsigned int fbo = 0, colorTex = 0, depthTex = 0;
    uint32_t texHandle = 0;   /* its colour texture as one of Fast3D's texture ids */
};

struct TextureRL {
    unsigned int id = 0;      /* rlgl / GL texture */
    uint16_t width = 0, height = 0;
    uint16_t filtering = 0;
    int minMag = 0, wrapS = 0, wrapT = 0;   /* 0 = rlgl's defaults */
};

class GfxRenderingAPIRlgl final : public GfxRenderingAPI {
  public:
    ~GfxRenderingAPIRlgl() override = default;
    const char* GetName() override;
    int GetMaxTextureSize() override;
    GfxClipParameters GetClipParameters() override;
    void UnloadShader(ShaderProgram* oldPrg) override;
    void LoadShader(ShaderProgram* newPrg) override;
    ShaderProgram* CreateAndLoadNewShader(uint64_t shaderId0, uint64_t shaderId1) override;
    ShaderProgram* LookupShader(uint64_t shaderId0, uint64_t shaderId1) override;
    void ShaderGetInfo(ShaderProgram* prg, uint8_t* numInputs, bool usedTextures[2]) override;
    void ClearShaderCache() override;
    uint32_t NewTexture() override;
    void SelectTexture(int tile, uint32_t textureId) override;
    void UploadTexture(const uint8_t* rgba32Buf, uint32_t width, uint32_t height) override;
    void SetSamplerParameters(int sampler, bool linear_filter, uint32_t cms, uint32_t cmt) override;
    void SetDepthTestAndMask(bool depth_test, bool z_upd) override;
    void SetCurrentPrimDepth(float depth) override;
    void SetZmodeDecal(bool decal) override;
    void SetViewport(int x, int y, int width, int height) override;
    void SetScissor(int x, int y, int width, int height) override;
    void SetUseAlpha(bool useAlpha) override;
    void DrawTriangles(float buf_vbo[], size_t buf_vbo_len, size_t buf_vbo_num_tris) override;
    void Init() override;
    void OnResize() override;
    void StartFrame() override;
    void EndFrame() override;
    void FinishRender() override;
    int CreateFramebuffer() override;
    void UpdateFramebufferParameters(int fb_id, uint32_t width, uint32_t height, uint32_t msaa_level,
                                     bool opengl_invertY, bool render_target, bool has_depth_buffer,
                                     bool can_extract_depth) override;
    void StartDrawToFramebuffer(int fbId, float noiseScale) override;
    void CopyFramebuffer(int fbDstId, int fbSrcId, int srcX0, int srcY0, int srcX1, int srcY1, int dstX0, int dstY0,
                         int dstX1, int dstY1) override;
    void ClearFramebuffer(bool color, bool depth) override;
    void ClearDepthRegion(int x, int y, int w, int h) override;
    void ReadFramebufferToCPU(int fbId, uint32_t width, uint32_t height, uint16_t* rgba16Buf) override;
    void ResolveMSAAColorBuffer(int fbIdTarger, int fbIdSrc) override;
    std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff>
    GetPixelDepth(int fb_id, const std::set<std::pair<float, float>>& coordinates) override;
    void* GetFramebufferTextureId(int fbId) override;
    void SelectTextureFb(int fbId) override;
    void DeleteTexture(uint32_t texId) override;
    void SetTextureFilter(FilteringMode mode) override;
    FilteringMode GetTextureFilter() override;
    void SetSrgbMode() override;
    ImTextureID GetTextureById(int id) override;
    /* NSO: the finished picture (GL texture id of a framebuffer's colour texture). */
    bool NsoFrameTexture(int fbId, uint32_t* tex, int* width, int* height, bool* flipY);

  private:
    std::string BuildFsShader(const CCFeatures& cc_features);
    bool BuildProgram(ShaderProgram* prg, int variant);
    void BindProgram(ShaderProgram* prg, int variant);
    void BindTexture(int slot, uint32_t handle);
    void RebindAfterRl();
    void ApplySampler(uint32_t handle);
    void ApplyDepthState();
    void BindCurrentFramebuffer();

    std::vector<TextureRL> mTextures;           /* by Fast3D texture id (handle); [0] unused */
    std::vector<uint32_t> mFreeHandles;
    uint32_t mCurrentTextureIds[SHADER_MAX_TEXTURES] = {};
    uint32_t mBoundTex[SHADER_MAX_TEXTURES] = {};   /* GL ids bound per slot (~0 = unknown) */
    uint8_t mCurrentTile = 0;
    int8_t mActiveSlot = -1;
    int8_t mLastBlendEnabled = -1;

    std::map<std::pair<uint64_t, uint64_t>, ShaderProgram> mShaderProgramPool;
    ShaderProgram* mCurrentShaderProgram = nullptr;
    ShaderProgram* mBoundShader = nullptr;
    int mBoundVariant = -1;

    unsigned int mVao = 0, mVbo = 0;
    size_t mVboSize = 0, mVboPos = 0;

    uint32_t mFrameCount = 0;
    std::vector<FramebufferRL> mFrameBuffers;
    size_t mCurrentFrameBuffer = 0;
    float mCurrentNoiseScale = 0.0f;
    FilteringMode mCurrentFilterMode = FILTER_THREE_POINT;
    int mScissor[4] = { 0, 0, 0, 0 };
    unsigned int mHostFbo = 0;
    bool mInFrame = false;
    uint64_t mDepthAlwaysDraws = 0;   /* z-update without z-compare: no rlgl depth func for it */
};
} // namespace Fast
#endif
