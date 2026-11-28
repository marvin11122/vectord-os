#include <stdio.h>
#include "boot64_core.h"

static char sequence[64];
static unsigned used;

static void task(u64 id) {
    for (u64 tick = 1; tick <= 3; ++tick) {
        sequence[used++] = (char)('0' + id);
        sequence[used++] = (char)('0' + tick);
        proc64_yield();
    }
}

int main(void) {
    proc64_init();
    if (proc64_spawn("alpha", task, 1) != 1) return 1;
    if (proc64_spawn("beta", task, 2) != 2) return 2;

    proc64_run();
    sequence[used] = 0;

    const char expected[] = "112112221323";
    if (used != sizeof(expected) - 1U) {
        printf("bad number of task events: %u\n", used);
        return 3;
    }
    for (unsigned i = 0; i < used; ++i) {
        if (sequence[i] != expected[i]) {
            printf("round-robin mismatch at %u: got %s\n", i, sequence);
            return 4;
        }
    }

    if (proc64_active_count() != 0) return 5;
    proc64_info_t info;
    if (proc64_get_info(1, &info) != 0 || info.state != PROC64_FREE) return 6;
    if (proc64_get_info(0, &info) != 0 || info.state != PROC64_RUNNING) return 7;

    puts("PASS: task stacks, AMD64 context switch, round robin, exit and zombie reap");
    return 0;
}
