/* NSO: own ZIP reader + inflate (see nsozip.h). No libzip, no zlib. */
#include "ship/resource/archive/nsozip.h"

#include <stdlib.h>
#include <string.h>

/* raylib's file API (the NSO host exports it; mk64run links raylib): declared here, so raylib.h's types stay
 * out of the game's headers. */
extern unsigned char* LoadFileData(const char* fileName, int* dataSize);
extern void UnloadFileData(unsigned char* data);

typedef struct {
    uint32_t nameOff;   /* into names */
    uint32_t csize, usize, lho;
    uint16_t method;
} NzEntry;

struct NsoZip {
    unsigned char* data;
    size_t size;
    NzEntry* e;
    int count;
    char* names;          /* NUL-terminated names, one after another */
    int* table;           /* open-addressing hash: entry index + 1, 0 = empty */
    uint32_t tableSize;   /* power of two */
};

static uint16_t rd16(const unsigned char* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const unsigned char* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static uint32_t hashName(const char* s) {   /* FNV-1a */
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

void nsozip_close(NsoZip* z) {
    if (!z) return;
    if (z->data) UnloadFileData(z->data);
    free(z->e);
    free(z->names);
    free(z->table);
    free(z);
}

NsoZip* nsozip_open(const char* path) {
    int n = 0;
    unsigned char* d = LoadFileData(path, &n);
    if (!d || n < 22) { if (d) UnloadFileData(d); return NULL; }
    NsoZip* z = (NsoZip*)calloc(1, sizeof(*z));
    if (!z) { UnloadFileData(d); return NULL; }
    z->data = d;
    z->size = (size_t)n;

    /* end of central directory: the last 22 bytes + comment */
    long eocd = -1;
    for (long i = (long)n - 22, lim = (long)n - 22 - 65535 < 0 ? 0 : (long)n - 22 - 65535; i >= lim; i--)
        if (rd32(d + i) == 0x06054b50u) { eocd = i; break; }
    if (eocd < 0) goto fail;
    const int total = rd16(d + eocd + 10);
    const uint32_t cdSize = rd32(d + eocd + 12), cdOff = rd32(d + eocd + 16);
    if (total == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOff == 0xFFFFFFFFu) goto fail;   /* ZIP64: not used by .o2r */
    if ((size_t)cdOff + cdSize > z->size) goto fail;

    z->e = (NzEntry*)calloc((size_t)total ? (size_t)total : 1, sizeof(NzEntry));
    z->names = (char*)malloc(cdSize + (size_t)total + 1);   /* names are never longer than the directory */
    if (!z->e || !z->names) goto fail;
    size_t p = cdOff, np = 0;
    for (int i = 0; i < total; i++) {
        if (p + 46 > z->size || rd32(d + p) != 0x02014b50u) goto fail;
        const unsigned nl = rd16(d + p + 28), el = rd16(d + p + 30), cl = rd16(d + p + 32);
        if (p + 46 + nl > z->size) goto fail;
        NzEntry* e = &z->e[i];
        e->method = rd16(d + p + 10);
        e->csize = rd32(d + p + 20);
        e->usize = rd32(d + p + 24);
        e->lho = rd32(d + p + 42);
        e->nameOff = (uint32_t)np;
        memcpy(z->names + np, d + p + 46, nl);
        np += nl;
        z->names[np++] = '\0';
        p += 46 + nl + el + cl;
        z->count++;
    }
    z->tableSize = 16;
    while (z->tableSize < (uint32_t)z->count * 2u) z->tableSize <<= 1;
    z->table = (int*)calloc(z->tableSize, sizeof(int));
    if (!z->table) goto fail;
    for (int i = 0; i < z->count; i++) {
        uint32_t h = hashName(z->names + z->e[i].nameOff) & (z->tableSize - 1);
        while (z->table[h]) h = (h + 1) & (z->tableSize - 1);
        z->table[h] = i + 1;
    }
    return z;
fail:
    nsozip_close(z);
    return NULL;
}

int nsozip_count(const NsoZip* z) { return z ? z->count : 0; }

const char* nsozip_name(const NsoZip* z, int i) {
    return (z && i >= 0 && i < z->count) ? z->names + z->e[i].nameOff : NULL;
}

int nsozip_find(const NsoZip* z, const char* name) {
    if (!z || !name || !z->table) return -1;
    uint32_t h = hashName(name) & (z->tableSize - 1);
    while (z->table[h]) {
        const int i = z->table[h] - 1;
        if (strcmp(z->names + z->e[i].nameOff, name) == 0) return i;
        h = (h + 1) & (z->tableSize - 1);
    }
    return -1;
}

size_t nsozip_size(const NsoZip* z, int i) { return (z && i >= 0 && i < z->count) ? z->e[i].usize : 0; }

/* ---- inflate (RFC 1951): canonical Huffman codes decoded by count/symbol tables ---- */
typedef struct { const unsigned char* in; size_t inLen, inPos; uint32_t buf; int cnt; unsigned char* out; size_t outLen, outPos; } Inf;
typedef struct { short count[16]; short symbol[288]; } Huff;

static int getBits(Inf* s, int need) {
    uint32_t v = s->buf;
    while (s->cnt < need) {
        if (s->inPos >= s->inLen) return -1;
        v |= (uint32_t)s->in[s->inPos++] << s->cnt;
        s->cnt += 8;
    }
    s->buf = v >> need;
    s->cnt -= need;
    return (int)(v & ((1u << need) - 1u));
}

static int decode(Inf* s, const Huff* h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        const int b = getBits(s, 1);
        if (b < 0) return -1;
        code |= b;
        const int count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int construct(Huff* h, const short* length, int n) {   /* < 0 over-subscribed, > 0 incomplete, 0 complete */
    short offs[16];
    for (int l = 0; l <= 15; l++) h->count[l] = 0;
    for (int i = 0; i < n; i++) h->count[length[i]]++;
    if (h->count[0] == n) return 0;
    int left = 1;
    for (int l = 1; l <= 15; l++) {
        left <<= 1;
        left -= h->count[l];
        if (left < 0) return left;
    }
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (short)(offs[l] + h->count[l]);
    for (int i = 0; i < n; i++)
        if (length[i] != 0) h->symbol[offs[length[i]]++] = (short)i;
    return left;
}

static const short kLenBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short kLenExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short kDistBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short kDistExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static bool codes(Inf* s, const Huff* lc, const Huff* dc) {
    for (;;) {
        int sym = decode(s, lc);
        if (sym < 0) return false;
        if (sym < 256) {
            if (s->outPos >= s->outLen) return false;
            s->out[s->outPos++] = (unsigned char)sym;
        } else if (sym == 256) {
            return true;
        } else {
            sym -= 257;
            if (sym >= 29) return false;
            int e = getBits(s, kLenExtra[sym]);
            if (e < 0) return false;
            const int len = kLenBase[sym] + e;
            sym = decode(s, dc);
            if (sym < 0 || sym >= 30) return false;
            e = getBits(s, kDistExtra[sym]);
            if (e < 0) return false;
            const size_t dist = (size_t)kDistBase[sym] + (size_t)e;
            if (dist > s->outPos || s->outPos + (size_t)len > s->outLen) return false;
            for (int i = 0; i < len; i++, s->outPos++) s->out[s->outPos] = s->out[s->outPos - dist];
        }
    }
}

static bool inflateRaw(const unsigned char* in, size_t inLen, unsigned char* out, size_t outLen) {
    Inf s = { in, inLen, 0, 0, 0, out, outLen, 0 };
    static Huff fixedL, fixedD;   /* built once, then only read */
    static bool fixedReady;       /* (a racy first build writes identical values) */
    int last;
    do {
        last = getBits(&s, 1);
        const int type = getBits(&s, 2);
        if (last < 0 || type < 0) return false;
        if (type == 0) {
            s.buf = 0;
            s.cnt = 0;
            if (s.inPos + 4 > s.inLen) return false;
            const unsigned len = rd16(in + s.inPos), nlen = rd16(in + s.inPos + 2);
            s.inPos += 4;
            if (len != (~nlen & 0xFFFFu) || s.inPos + len > s.inLen || s.outPos + len > s.outLen) return false;
            memcpy(out + s.outPos, in + s.inPos, len);
            s.inPos += len;
            s.outPos += len;
        } else if (type == 1) {
            if (!fixedReady) {
                short l[288];
                int i = 0;
                for (; i < 144; i++) l[i] = 8;
                for (; i < 256; i++) l[i] = 9;
                for (; i < 280; i++) l[i] = 7;
                for (; i < 288; i++) l[i] = 8;
                construct(&fixedL, l, 288);
                for (i = 0; i < 30; i++) l[i] = 5;
                construct(&fixedD, l, 30);
                fixedReady = true;
            }
            if (!codes(&s, &fixedL, &fixedD)) return false;
        } else if (type == 2) {
            static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            short lengths[320];
            Huff lc, dc;
            const int nlen = getBits(&s, 5) + 257, ndist = getBits(&s, 5) + 1, ncode = getBits(&s, 4) + 4;
            if (nlen < 257 || ndist < 1 || ncode < 4 || nlen > 286 || ndist > 30) return false;
            int i = 0;
            for (; i < ncode; i++) {
                const int b = getBits(&s, 3);
                if (b < 0) return false;
                lengths[order[i]] = (short)b;
            }
            for (; i < 19; i++) lengths[order[i]] = 0;
            if (construct(&lc, lengths, 19) != 0) return false;
            i = 0;
            while (i < nlen + ndist) {
                int sym = decode(&s, &lc);
                if (sym < 0) return false;
                if (sym < 16) {
                    lengths[i++] = (short)sym;
                } else {
                    int len = 0, rep, extra;
                    if (sym == 16) {
                        if (i == 0) return false;
                        len = lengths[i - 1];
                        extra = getBits(&s, 2);
                        rep = 3 + extra;
                    } else if (sym == 17) {
                        extra = getBits(&s, 3);
                        rep = 3 + extra;
                    } else {
                        extra = getBits(&s, 7);
                        rep = 11 + extra;
                    }
                    if (extra < 0 || i + rep > nlen + ndist) return false;
                    while (rep--) lengths[i++] = (short)len;
                }
            }
            if (lengths[256] == 0) return false;
            const int errL = construct(&lc, lengths, nlen);
            if (errL < 0 || (errL > 0 && nlen - lc.count[0] != 1)) return false;
            const int errD = construct(&dc, lengths + nlen, ndist);
            if (errD < 0 || (errD > 0 && ndist - dc.count[0] != 1)) return false;
            if (!codes(&s, &lc, &dc)) return false;
        } else {
            return false;
        }
    } while (!last);
    return s.outPos == outLen;
}

bool nsozip_read(const NsoZip* z, int i, void* out) {
    if (!z || i < 0 || i >= z->count || !out) return false;
    const NzEntry* e = &z->e[i];
    const size_t lho = e->lho;
    if (lho + 30 > z->size || rd32(z->data + lho) != 0x04034b50u) return false;
    const size_t start = lho + 30 + rd16(z->data + lho + 26) + rd16(z->data + lho + 28);
    if (start + e->csize > z->size) return false;
    const unsigned char* src = z->data + start;
    if (e->method == 0) {
        if (e->csize != e->usize) return false;
        memcpy(out, src, e->usize);
        return true;
    }
    if (e->method == 8) return inflateRaw(src, e->csize, (unsigned char*)out, e->usize);
    return false;
}
