#include "boot64_core.h"

#define FRAME_COUNT (BOOT64_PHYS_LIMIT / BOOT64_PAGE_SIZE)
#define BITMAP_BYTES (FRAME_COUNT / 8ULL)
#define MAX_MODULES 64U

typedef struct __attribute__((packed)) {
    u32 type;
    u32 size;
} mb2_tag_t;

typedef struct __attribute__((packed)) {
    u32 type;
    u32 size;
    u32 entry_size;
    u32 entry_version;
} mb2_mmap_tag_t;

typedef struct __attribute__((packed)) {
    u64 base;
    u64 length;
    u32 type;
    u32 reserved;
} mb2_mmap_entry_t;

typedef struct __attribute__((packed)) {
    u32 type;
    u32 size;
    u32 module_start;
    u32 module_end;
} mb2_module_tag_t;

/* A frame is allocatable only when managed=1 and allocated=0.
 * reserved distinguishes firmware/kernel/boot-owned pages from allocations. */
static u8 managed_bitmap[BITMAP_BYTES] __attribute__((aligned(16)));
static u8 allocated_bitmap[BITMAP_BYTES] __attribute__((aligned(16)));
static u8 reserved_bitmap[BITMAP_BYTES] __attribute__((aligned(16)));
static boot64_memory_stats_t memory_stats;
static u32 allocation_hint;
static int memory_initialized;

static int bit_test(const u8 *bitmap, u32 frame) {
    return (bitmap[frame >> 3] & (u8)(1U << (frame & 7U))) != 0;
}

static void bit_set(u8 *bitmap, u32 frame) {
    bitmap[frame >> 3] |= (u8)(1U << (frame & 7U));
}

static void bit_clear(u8 *bitmap, u32 frame) {
    bitmap[frame >> 3] &= (u8)~(1U << (frame & 7U));
}

static void bitmap_fill(u8 *bitmap, u8 value) {
    for (u64 i = 0; i < BITMAP_BYTES; ++i) bitmap[i] = value;
}

static void mark_usable_range(u64 start, u64 end) {
    if (start >= BOOT64_PHYS_LIMIT || end <= start) return;
    if (end > BOOT64_PHYS_LIMIT) end = BOOT64_PHYS_LIMIT;

    u64 first = (start + BOOT64_PAGE_SIZE - 1ULL) / BOOT64_PAGE_SIZE;
    u64 last = end / BOOT64_PAGE_SIZE;
    if (first >= FRAME_COUNT) return;
    if (last > FRAME_COUNT) last = FRAME_COUNT;

    for (u64 f = first; f < last; ++f) {
        u32 frame = (u32)f;
        if (!bit_test(managed_bitmap, frame)) {
            bit_set(managed_bitmap, frame);
            bit_clear(allocated_bitmap, frame);
            bit_clear(reserved_bitmap, frame);
        }
    }
}

static void reserve_range(u64 start, u64 end) {
    if (start >= BOOT64_PHYS_LIMIT || end <= start) return;
    if (end > BOOT64_PHYS_LIMIT) end = BOOT64_PHYS_LIMIT;

    u64 first = start / BOOT64_PAGE_SIZE;
    u64 last = (end + BOOT64_PAGE_SIZE - 1ULL) / BOOT64_PAGE_SIZE;
    if (last > FRAME_COUNT) last = FRAME_COUNT;

    for (u64 f = first; f < last; ++f) {
        u32 frame = (u32)f;
        if (bit_test(managed_bitmap, frame)) {
            bit_set(allocated_bitmap, frame);
            bit_set(reserved_bitmap, frame);
        }
    }
}

static void recalculate_stats(void) {
    u64 usable = 0;
    u64 free_frames = 0;
    for (u32 f = 0; f < (u32)FRAME_COUNT; ++f) {
        if (bit_test(managed_bitmap, f)) {
            ++usable;
            if (!bit_test(allocated_bitmap, f)) ++free_frames;
        }
    }
    memory_stats.usable_bytes = usable * BOOT64_PAGE_SIZE;
    memory_stats.free_bytes = free_frames * BOOT64_PAGE_SIZE;
}

int boot64_memory_init(u64 multiboot_info, u64 kernel_start, u64 kernel_end) {
    memory_initialized = 0;
    memory_stats.usable_bytes = 0;
    memory_stats.free_bytes = 0;
    memory_stats.max_physical_address = 0;
    memory_stats.map_entries = 0;
    memory_stats.usable_regions = 0;
    memory_stats.ready = 0;
    allocation_hint = 0;

    bitmap_fill(managed_bitmap, 0x00);
    bitmap_fill(allocated_bitmap, 0xFF);
    bitmap_fill(reserved_bitmap, 0x00);

    if (multiboot_info == 0 || multiboot_info >= BOOT64_PHYS_LIMIT ||
        (multiboot_info & 7ULL) != 0ULL) return -1;
    if (kernel_start >= kernel_end || kernel_end > BOOT64_PHYS_LIMIT) return -2;

    const volatile u32 *mbi_header = (const volatile u32 *)(unsigned long)multiboot_info;
    u32 total_size = mbi_header[0];
    if (total_size < 16U || total_size > (16U * 1024U * 1024U) ||
        (total_size & 7U) != 0U) return -3;
    if (multiboot_info + (u64)total_size > BOOT64_PHYS_LIMIT) return -4;

    u64 module_starts[MAX_MODULES];
    u64 module_ends[MAX_MODULES];
    u32 module_count = 0;
    const mb2_mmap_tag_t *mmap_tag = (const mb2_mmap_tag_t *)0;
    u32 saw_end_tag = 0;

    u64 cursor = multiboot_info + 8ULL;
    u64 limit = multiboot_info + (u64)total_size;
    while (cursor + 8ULL <= limit) {
        const mb2_tag_t *tag = (const mb2_tag_t *)(unsigned long)cursor;
        if (tag->size < 8U || cursor + (u64)tag->size > limit) return -5;

        if (tag->type == 0U) {
            if (tag->size != 8U || cursor + 8ULL != limit) return -6;
            saw_end_tag = 1;
            break;
        }

        if (tag->type == 6U) {
            if (mmap_tag != (const mb2_mmap_tag_t *)0) return -7;
            if (tag->size < 16U) return -8;
            mmap_tag = (const mb2_mmap_tag_t *)tag;
        } else if (tag->type == 3U) {
            const mb2_module_tag_t *module = (const mb2_module_tag_t *)tag;
            if (tag->size < 17U) return -9;
            u32 module_name_terminated = 0U;
            const u8 *module_name = (const u8 *)module + 16;
            for (u32 j = 0; j < tag->size - 16U; ++j) {
                if (module_name[j] == 0U) {
                    module_name_terminated = 1U;
                    break;
                }
            }
            if (!module_name_terminated) return -10;
            if (module_count >= MAX_MODULES) return -11;
            if (module->module_end < module->module_start) return -12;
            module_starts[module_count] = module->module_start;
            module_ends[module_count] = module->module_end;
            ++module_count;
        }

        u64 next = (cursor + (u64)tag->size + 7ULL) & ~7ULL;
        if (next <= cursor || next > limit) return -13;
        cursor = next;
    }

    if (!saw_end_tag || mmap_tag == (const mb2_mmap_tag_t *)0) return -14;
    if (mmap_tag->entry_size < sizeof(mb2_mmap_entry_t) ||
        (mmap_tag->entry_size & 7U) != 0U || mmap_tag->entry_version != 0U) return -15;

    u32 payload_size = mmap_tag->size - 16U;
    if (payload_size % mmap_tag->entry_size != 0U) return -16;

    u32 entry_count = payload_size / mmap_tag->entry_size;
    const u8 *entry_bytes = (const u8 *)mmap_tag + 16;
    for (u32 i = 0; i < entry_count; ++i) {
        const mb2_mmap_entry_t *entry =
            (const mb2_mmap_entry_t *)(entry_bytes + ((u64)i * mmap_tag->entry_size));
        ++memory_stats.map_entries;

        if (entry->type != 1U || entry->length == 0ULL) continue;

        u64 end = entry->base + entry->length;
        if (end < entry->base) end = BOOT64_PHYS_LIMIT;
        if (end > BOOT64_PHYS_LIMIT) end = BOOT64_PHYS_LIMIT;
        if (entry->base < BOOT64_PHYS_LIMIT && end > entry->base) {
            mark_usable_range(entry->base, end);
            ++memory_stats.usable_regions;
            if (end > memory_stats.max_physical_address)
                memory_stats.max_physical_address = end;
        }
    }

    /* A non-available map entry wins if firmware reports overlapping ranges. */
    for (u32 i = 0; i < entry_count; ++i) {
        const mb2_mmap_entry_t *entry =
            (const mb2_mmap_entry_t *)(entry_bytes + ((u64)i * mmap_tag->entry_size));
        if (entry->type == 1U || entry->length == 0ULL) continue;

        u64 end = entry->base + entry->length;
        if (end < entry->base) end = BOOT64_PHYS_LIMIT;
        if (entry->base < BOOT64_PHYS_LIMIT && end > entry->base)
            reserve_range(entry->base, end);
    }

    /* Reserve the first MiB, kernel image/BSS, Multiboot2 handoff, and modules. */
    reserve_range(0ULL, 0x100000ULL);
    reserve_range(kernel_start, kernel_end);
    reserve_range(multiboot_info, limit);
    for (u32 i = 0; i < module_count; ++i)
        reserve_range(module_starts[i], module_ends[i]);

    recalculate_stats();
    if (memory_stats.usable_bytes == 0ULL || memory_stats.free_bytes == 0ULL)
        return -17;

    memory_initialized = 1;
    memory_stats.ready = 1;
    for (u32 f = 0; f < (u32)FRAME_COUNT; ++f) {
        if (bit_test(managed_bitmap, f) && !bit_test(allocated_bitmap, f)) {
            allocation_hint = f;
            break;
        }
    }
    return 0;
}

u64 boot64_frame_alloc(void) {
    if (!memory_initialized) return 0ULL;

    for (u32 scanned = 0; scanned < (u32)FRAME_COUNT; ++scanned) {
        u32 frame = allocation_hint + scanned;
        if (frame >= (u32)FRAME_COUNT) frame -= (u32)FRAME_COUNT;

        if (bit_test(managed_bitmap, frame) && !bit_test(allocated_bitmap, frame)) {
            bit_set(allocated_bitmap, frame);
            bit_clear(reserved_bitmap, frame);
            if (memory_stats.free_bytes >= BOOT64_PAGE_SIZE)
                memory_stats.free_bytes -= BOOT64_PAGE_SIZE;
            allocation_hint = frame + 1U;
            if (allocation_hint >= (u32)FRAME_COUNT) allocation_hint = 0U;
            return (u64)frame * BOOT64_PAGE_SIZE;
        }
    }
    return 0ULL;
}

int boot64_frame_free(u64 physical_address) {
    if (!memory_initialized || (physical_address & (BOOT64_PAGE_SIZE - 1ULL)) != 0ULL)
        return -1;
    if (physical_address >= BOOT64_PHYS_LIMIT) return -2;

    u32 frame = (u32)(physical_address / BOOT64_PAGE_SIZE);
    if (!bit_test(managed_bitmap, frame)) return -3;
    if (!bit_test(allocated_bitmap, frame)) return -4;
    if (bit_test(reserved_bitmap, frame)) return -5;

    bit_clear(allocated_bitmap, frame);
    memory_stats.free_bytes += BOOT64_PAGE_SIZE;
    if (frame < allocation_hint) allocation_hint = frame;
    return 0;
}

const boot64_memory_stats_t *boot64_memory_stats(void) {
    return &memory_stats;
}
