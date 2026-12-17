// gamemem.h - how much memory the game holds. Plain data in, a figure out: no console calls here.
// A game gets its memory in two ways. "Direct" memory is a pool of its own, taken in blocks; the kernel's list of blocks
// says what is taken, also what the game handed to the graphics side, which is in no map of the process. The rest (code,
// stacks, small things) is in the process's memory map, in pages. Not used: get_page_table_stats, which FruitStats 0.1 and
// 0.2 showed as MB. It counts page-table entries of 2 MB.
#pragma once
#include <stddef.h>
#include <stdint.h>
#define FS_BLOCKS 1024
struct fs_block { int64_t start, end; };                // taken direct memory, in order
struct fs_game_mem { int total_mb, direct_mb, rest_mb, mapped_mb, pool_mb; };   // mapped: the direct memory in the map
// map: KERN_PROC_VMMAP's records. -1: the map can't be read, or the blocks are not this process's pool
int fs_game_mem(struct fs_game_mem *out, const void *map, size_t len, const struct fs_block *b, int nb, int64_t pool);
