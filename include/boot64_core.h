#ifndef VECTORD_BOOT64_CORE_H
#define VECTORD_BOOT64_CORE_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef int i32;

#define BOOT64_PAGE_SIZE 4096ULL
#define BOOT64_PHYS_LIMIT 0x100000000ULL

typedef struct {
    u64 usable_bytes;
    u64 free_bytes;
    u64 max_physical_address;
    u32 map_entries;
    u32 usable_regions;
    int ready;
} boot64_memory_stats_t;

int boot64_memory_init(u64 multiboot_info, u64 kernel_start, u64 kernel_end);
u64 boot64_frame_alloc(void);
int boot64_frame_free(u64 physical_address);
const boot64_memory_stats_t *boot64_memory_stats(void);

typedef void (*proc64_entry_t)(u64 argument);

enum proc64_state {
    PROC64_FREE = 0,
    PROC64_READY = 1,
    PROC64_RUNNING = 2,
    PROC64_ZOMBIE = 3
};

typedef struct {
    u32 id;
    u32 state;
    u64 switches;
    char name[16];
} proc64_info_t;

void proc64_init(void);
int proc64_spawn(const char *name, proc64_entry_t entry, u64 argument);
void proc64_yield(void);
void proc64_run(void);
u32 proc64_active_count(void);
int proc64_get_info(u32 slot, proc64_info_t *out);

#endif
