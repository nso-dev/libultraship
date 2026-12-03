#pragma once
/* NSO: NsoRes, a raw-pointer loader for the binary Texture, Vertex, DisplayList and Matrix resources the game uses
 * (RLGL build). The Fast3D interpreter calls it directly; it reads the archive file itself and keeps its own
 * cache. Anything it does not handle (XML resources, alt assets, other types) goes to the old ResourceManager. */
#if defined(NSO_RLGL)
#include <cstdint>
#include <memory>

namespace Ship {
class IResource;
}

namespace NsoRes {
/* Vtx* / Gfx* / Mtx* of the resource at path ("__OTR__" prefix allowed), else the ResourceManager's raw pointer. */
void* RawPointer(const char* path);
void* BinaryPointer(const char* path);   /* only NsoRes' own Vertex/DisplayList/Matrix/Light, else nullptr */
void* RawPointer(uint64_t crc);   /* by the path hash */
/* The resource as the interpreter's Fast::Texture (an IResource), else the ResourceManager's. */
std::shared_ptr<Ship::IResource> LoadResource(const char* path);
void Unload(const char* path);
void SetAltAssets(bool enabled); /* alt assets on: NsoRes steps aside so the ResourceManager resolves "alt/" paths */
} // namespace NsoRes
#endif
