#include "boot64_core.h"

#define PROC64_MAX_TASKS 16U
#define PROC64_STACK_SIZE 16384U

typedef struct {
    u64 saved_rsp;
    proc64_entry_t entry;
    u64 argument;
    u64 switches;
    u32 state;
    char name[16];
} proc64_task_t;

static proc64_task_t tasks[PROC64_MAX_TASKS];
static u8 task_stacks[PROC64_MAX_TASKS][PROC64_STACK_SIZE]
    __attribute__((aligned(16)));
static volatile u32 current_task;
static u32 round_robin_cursor;
static int scheduler_initialized;

extern void context_switch64(u64 *old_rsp, u64 new_rsp);
void proc64_trampoline(void);

static void copy_name(char *destination, const char *source) {
    u32 i = 0;
    if (source == (const char *)0) source = "task";
    for (; i < 15U && source[i] != 0; ++i) destination[i] = source[i];
    destination[i] = 0;
    for (++i; i < 16U; ++i) destination[i] = 0;
}

static int has_ready_tasks(void) {
    for (u32 i = 1; i < PROC64_MAX_TASKS; ++i)
        if (tasks[i].state == PROC64_READY) return 1;
    return 0;
}

static void reap_zombies(void) {
    for (u32 i = 1; i < PROC64_MAX_TASKS; ++i) {
        if (tasks[i].state == PROC64_ZOMBIE) {
            tasks[i].entry = (proc64_entry_t)0;
            tasks[i].argument = 0ULL;
            tasks[i].saved_rsp = 0ULL;
            tasks[i].switches = 0ULL;
            tasks[i].name[0] = 0;
            tasks[i].state = PROC64_FREE;
        }
    }
}

void proc64_init(void) {
    for (u32 i = 0; i < PROC64_MAX_TASKS; ++i) {
        tasks[i].saved_rsp = 0ULL;
        tasks[i].entry = (proc64_entry_t)0;
        tasks[i].argument = 0ULL;
        tasks[i].switches = 0ULL;
        tasks[i].state = PROC64_FREE;
        tasks[i].name[0] = 0;
    }
    copy_name(tasks[0].name, "kernel");
    tasks[0].state = PROC64_RUNNING;
    current_task = 0U;
    round_robin_cursor = 0U;
    scheduler_initialized = 1;
}

int proc64_spawn(const char *name, proc64_entry_t entry, u64 argument) {
    if (!scheduler_initialized || entry == (proc64_entry_t)0) return -1;

    u32 slot = 0;
    for (u32 i = 1; i < PROC64_MAX_TASKS; ++i) {
        if (tasks[i].state == PROC64_FREE) {
            slot = i;
            break;
        }
    }
    if (slot == 0U) return -2;

    tasks[slot].entry = entry;
    tasks[slot].argument = argument;
    tasks[slot].switches = 0ULL;
    copy_name(tasks[slot].name, name);

    /* A fresh context is laid out exactly as context_switch64 will restore it:
     * six callee-saved registers followed by a return address.  After RET,
     * RSP is 8 mod 16, as required at a System V AMD64 function entry. */
    u64 top = (u64)(unsigned long)&task_stacks[slot][PROC64_STACK_SIZE];
    top &= ~15ULL;
    top -= 8ULL;
    u64 *sp = (u64 *)(unsigned long)top;
    *--sp = (u64)(unsigned long)proc64_trampoline;
    *--sp = 0ULL; /* r15 */
    *--sp = 0ULL; /* r14 */
    *--sp = 0ULL; /* r13 */
    *--sp = 0ULL; /* r12 */
    *--sp = 0ULL; /* rbp */
    *--sp = 0ULL; /* rbx */
    tasks[slot].saved_rsp = (u64)(unsigned long)sp;
    tasks[slot].state = PROC64_READY;
    return (int)slot;
}

void proc64_yield(void) {
    if (!scheduler_initialized) return;

    u32 previous = current_task;
    if (previous < PROC64_MAX_TASKS && tasks[previous].state == PROC64_RUNNING)
        tasks[previous].state = PROC64_READY;

    u32 next = 0U;
    for (u32 offset = 1; offset < PROC64_MAX_TASKS; ++offset) {
        u32 candidate = 1U + ((round_robin_cursor + offset - 1U) % (PROC64_MAX_TASKS - 1U));
        if (tasks[candidate].state == PROC64_READY) {
            next = candidate;
            break;
        }
    }

    tasks[next].state = PROC64_RUNNING;
    current_task = next;
    round_robin_cursor = next == 0U ? round_robin_cursor : next;
    if (previous < PROC64_MAX_TASKS) ++tasks[previous].switches;

    if (previous != next)
        context_switch64(&tasks[previous].saved_rsp, tasks[next].saved_rsp);
}

void proc64_trampoline(void) {
    u32 slot = current_task;
    if (slot == 0U || slot >= PROC64_MAX_TASKS) {
        for (;;) __asm__ volatile ("hlt");
    }

    proc64_entry_t entry = tasks[slot].entry;
    u64 argument = tasks[slot].argument;
    if (entry != (proc64_entry_t)0) entry(argument);

    tasks[slot].state = PROC64_ZOMBIE;
    proc64_yield();
    for (;;) __asm__ volatile ("hlt");
}

void proc64_run(void) {
    if (!scheduler_initialized) return;

    for (;;) {
        reap_zombies();
        if (!has_ready_tasks()) break;
        proc64_yield();
    }
    reap_zombies();
}

u32 proc64_active_count(void) {
    u32 count = 0U;
    for (u32 i = 1; i < PROC64_MAX_TASKS; ++i)
        if (tasks[i].state != PROC64_FREE) ++count;
    return count;
}

int proc64_get_info(u32 slot, proc64_info_t *out) {
    if (slot >= PROC64_MAX_TASKS || out == (proc64_info_t *)0) return -1;
    out->id = slot;
    out->state = tasks[slot].state;
    out->switches = tasks[slot].switches;
    for (u32 i = 0; i < 16U; ++i) out->name[i] = tasks[slot].name[i];
    return 0;
}
