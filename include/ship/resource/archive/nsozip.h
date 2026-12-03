#pragma once
/* NSO: a small ZIP (.o2r) reader of our own, replacing libzip in the NSO_RLGL build. The archive file is read with
 * raylib's file API (LoadFileData, exported by the NSO host) and kept in memory; entries are stored or deflated
 * (nsozip.c has its own inflate). Read only, thread safe after open (nothing is modified by a read). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct NsoZip NsoZip;

NsoZip* nsozip_open(const char* path);                       /* nullptr when missing or not a ZIP */
void nsozip_close(NsoZip* z);
int nsozip_count(const NsoZip* z);                           /* entries, directories included */
const char* nsozip_name(const NsoZip* z, int index);         /* nullptr when out of range */
int nsozip_find(const NsoZip* z, const char* name);          /* entry index, -1 when absent */
size_t nsozip_size(const NsoZip* z, int index);              /* uncompressed size */
bool nsozip_read(const NsoZip* z, int index, void* out);     /* exactly nsozip_size bytes into out */
#ifdef __cplusplus
}
#endif
