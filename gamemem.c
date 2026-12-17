// gamemem.c - see gamemem.h
#include "gamemem.h"
#include <stdlib.h>
#include <string.h>
#define DIRECT 4                                        // the map's type for direct memory; its offset is the place in the pool
#define PAGE_B 16384
#define RECORDS 16384
struct span { int64_t a, b; };
static int by_start(const void *x, const void *y) { const struct span *p = x, *q = y; return p->a < q->a ? -1 : p->a > q->a; }
static int mb(int64_t bytes) { return (int)((bytes + (1 << 19)) >> 20); }

int fs_game_mem(struct fs_game_mem *out, const void *map, size_t len, const struct fs_block *b, int nb, int64_t pool) {
    static struct span S[RECORDS]; const unsigned char *m = map; int n = 0, records = 0;   // (one caller: the worker)
    int64_t pages = 0, mapped = 0, taken = 0, seen = 0;
    memset(out, 0, sizeof *out); if (pool <= 0) return -1;
    for (size_t at = 0; at < len; records++) {          // size 0, type 4, start 8, end 16, offset 24, resident pages 48
        int32_t size, type, res; int64_t start, end, off;
        if (len - at < 52) return -1;
        memcpy(&size, m + at, 4); if (size < 52 || (size_t)size > len - at) return -1;
        memcpy(&type, m + at + 4, 4); memcpy(&start, m + at + 8, 8); memcpy(&end, m + at + 16, 8); memcpy(&off, m + at + 24, 8); memcpy(&res, m + at + 48, 4);
        at += (size_t)size;
        if (type != DIRECT) { if (res < 0) return -1; pages += res; continue; }
        if (n == RECORDS || end <= start || end - start > pool || off < 0 || off > pool - (end - start)) return -1;
        S[n].a = off; S[n++].b = off + (end - start);
    }
    if (!records) return -1;
    qsort(S, (size_t)n, sizeof *S, by_start);
    int k = 0; int64_t run = 0;                         // k: the stretch of touching blocks a mapping must lie in
    for (int i = 0; i < nb; i++) {
        if (b[i].start < (i ? b[i - 1].end : 0) || b[i].end <= b[i].start || b[i].end > pool) return -1;
        taken += b[i].end - b[i].start;
    }
    for (int i = 0; i < n; i++) {                       // the same memory is often mapped twice: counted once
        while (k < nb && b[k].end <= S[i].a) k++;
        if (k == nb || b[k].start > S[i].a) return -1;  // mapped, yet not taken: these blocks are somebody else's
        int j = k; run = b[k].end; while (j + 1 < nb && b[j + 1].start == run) run = b[++j].end;
        if (S[i].b > run) return -1;
        if (S[i].b > seen) { mapped += S[i].b - (S[i].a > seen ? S[i].a : seen); seen = S[i].b; }
    }
    out->direct_mb = mb(taken); out->rest_mb = mb(pages * PAGE_B); out->total_mb = mb(taken + pages * PAGE_B);
    out->mapped_mb = mb(mapped); out->pool_mb = mb(pool); return 0;
}
