#define _GNU_SOURCE
#include <sys/mman.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "boot64_core.h"

struct tag {
    uint32_t type;
    uint32_t size;
} __attribute__((packed));

struct mmap_tag {
    uint32_t type;
    uint32_t size;
    uint32_t entry_size;
    uint32_t entry_version;
} __attribute__((packed));

struct mmap_entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t reserved;
} __attribute__((packed));

struct module_tag {
    uint32_t type;
    uint32_t size;
    uint32_t start;
    uint32_t end;
} __attribute__((packed));

int main(void) {
    unsigned char *p = mmap((void *)0x30000000, 4096,
                            PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
                            -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap for synthetic Multiboot2 block");
        return 2;
    }
    memset(p, 0, 4096);

    uint32_t *header = (uint32_t *)p;
    struct mmap_tag *m = (struct mmap_tag *)(p + 8);
    m->type = 6;
    m->size = 16 + 3 * sizeof(struct mmap_entry);
    m->entry_size = sizeof(struct mmap_entry);
    m->entry_version = 0;

    struct mmap_entry *entries = (struct mmap_entry *)(p + 8 + 16);
    entries[0] = (struct mmap_entry){0, 0x400000, 2, 0};
    entries[1] = (struct mmap_entry){0x400000, 0xC00000, 1, 0};
    /* Deliberately overlap an available range: reserved firmware wins. */
    entries[2] = (struct mmap_entry){0x480000, 0x20000, 2, 0};

    struct module_tag *module = (struct module_tag *)(p + 8 + m->size);
    module->type = 3;
    module->size = 17;
    ((unsigned char *)module)[16] = 0;
    module->start = 0x440000;
    module->end = 0x480000;

    struct tag *end = (struct tag *)((unsigned char *)module + 24);
    end->type = 0;
    end->size = 8;
    header[0] = 8 + m->size + 24 + 8;
    header[1] = 0;

    int rc = boot64_memory_init((uint64_t)(uintptr_t)p, 0x400000, 0x420000);
    const boot64_memory_stats_t *stats = boot64_memory_stats();
    if (rc != 0 || !stats->ready || stats->map_entries != 3) {
        printf("memory initialization failed: rc=%d entries=%u\n",
               rc, stats->map_entries);
        munmap(p, 4096);
        return 1;
    }

    /* Allocate through the module reservation and ensure no module page leaks. */
    uint64_t frames[256];
    unsigned count = 0;
    while (count < 256) {
        uint64_t frame = boot64_frame_alloc();
        if (frame == 0 || frame >= 0x1000000 || (frame & 4095)) {
            puts("allocator returned an invalid frame");
            munmap(p, 4096);
            return 1;
        }
        if ((frame >= 0x440000 && frame < 0x480000) ||
            (frame >= 0x480000 && frame < 0x4A0000)) {
            printf("allocator returned reserved module frame %#llx\n",
                   (unsigned long long)frame);
            munmap(p, 4096);
            return 1;
        }
        frames[count++] = frame;
        if (frame >= 0x480000) break;
    }

    if (count == 0 || frames[count - 1] < 0x480000) {
        puts("allocator did not advance beyond the reserved module");
        munmap(p, 4096);
        return 1;
    }

    uint64_t last = frames[count - 1];
    if (boot64_frame_free(last) != 0 || boot64_frame_free(last) != -4) {
        puts("free/double-free invariant failed");
        munmap(p, 4096);
        return 1;
    }
    for (unsigned i = 0; i + 1 < count; ++i)
        (void)boot64_frame_free(frames[i]);

    if (boot64_frame_free(0x400000) != -5) {
        puts("reserved kernel frame was not protected");
        munmap(p, 4096);
        return 1;
    }

    printf("PASS: Multiboot2 map, kernel/module reservations, frame alloc/free, "
           "double-free guard (usable=%llu bytes)\n",
           (unsigned long long)stats->usable_bytes);
    munmap(p, 4096);
    return 0;
}
