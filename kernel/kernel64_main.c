#include "boot64_core.h"

static volatile u16 *const vga_buffer = (volatile u16 *)0xB8000;
static u32 vga_x;
static u32 vga_y;

static void vga_scroll(void) {
    for (u32 row = 1; row < 24; row++) {
        for (u32 column = 0; column < 80; column++) {
            vga_buffer[(row - 1) * 80 + column] = vga_buffer[row * 80 + column];
        }
    }
    for (u32 column = 0; column < 80; column++) vga_buffer[23 * 80 + column] = 0x0F20;
    vga_y = 23;
}

static void vga_putc(char value) {
    if (value == '\n') {
        vga_x = 0;
        if (++vga_y >= 24) vga_scroll();
        return;
    }
    if (value == '\r') {
        vga_x = 0;
        return;
    }
    if (value == '\b') {
        if (vga_x > 0) vga_x--;
        vga_buffer[vga_y * 80 + vga_x] = 0x0F20;
        return;
    }
    if (value < 32 || value > 126) return;
    vga_buffer[vga_y * 80 + vga_x] = (u16)(0x0F00 | (u8)value);
    if (++vga_x >= 80) {
        vga_x = 0;
        if (++vga_y >= 24) vga_scroll();
    }
}

static void vga_clear(void) {
    vga_x = 0;
    vga_y = 0;
    for (u32 i = 0; i < 80 * 24; i++) vga_buffer[i] = 0x0F20;
}

static void kmain_outb(u16 port, u8 value) {
    __asm__ volatile ("outb %b0, %w1" : : "a"(value), "Nd"(port));
}

static u8 kmain_inb(u16 port) {
    u8 value;
    __asm__ volatile ("inb %w1, %b0" : "=a"(value) : "Nd"(port));
    return value;
}

static void kmain_putc(char value) {
    for (volatile u32 i = 0; i < 100000; i++) {
        if (kmain_inb(0x3F8 + 5) & 0x20) break;
    }
    kmain_outb(0x3F8, (u8)value);
    vga_putc(value);
}

static void kmain_puts(const char *text) {
    while (*text) kmain_putc(*text++);
}

static void kmain_puthex(u64 value) {
    const char digits[] = "0123456789ABCDEF";
    char buffer[19];
    buffer[0] = '0';
    buffer[1] = 'x';
    for (int i = 0; i < 16; i++) {
        buffer[2 + i] = digits[(value >> ((15 - i) * 4)) & 0xF];
    }
    for (int i = 0; i < 18; i++) kmain_putc(buffer[i]);
}

static void kmain_putdec(u32 value) {
    char buffer[12];
    int length = 0;
    if (value == 0) {
        kmain_putc('0');
        return;
    }
    while (value > 0 && length < 11) {
        buffer[length++] = (char)('0' + value % 10);
        value /= 10;
    }
    while (length > 0) kmain_putc(buffer[--length]);
}

static void kmain_putdec_signed(i32 value) {
    if (value < 0) {
        kmain_putc('-');
        kmain_putdec((u32)(-value));
        return;
    }
    kmain_putdec((u32)value);
}

static int kmain_getc(void) {
    if (kmain_inb(0x3F8 + 5) & 0x01) return kmain_inb(0x3F8);
    return -1;
}

static void serial_init(void) {
    kmain_outb(0x3F8 + 1, 0x00);
    kmain_outb(0x3F8 + 3, 0x80);
    kmain_outb(0x3F8 + 0, 0x01);
    kmain_outb(0x3F8 + 1, 0x00);
    kmain_outb(0x3F8 + 3, 0x03);
    kmain_outb(0x3F8 + 2, 0xC7);
    kmain_outb(0x3F8 + 4, 0x0B);
}

static int ps2_wait_output(void) {
    for (volatile u32 i = 0; i < 100000; i++) {
        if (!(kmain_inb(0x64) & 0x02)) return 1;
    }
    return 0;
}

static int ps2_wait_input(void) {
    for (volatile u32 i = 0; i < 100000; i++) {
        if (kmain_inb(0x64) & 0x01) return 1;
    }
    return 0;
}

static void ps2_command(u8 command) {
    ps2_wait_output();
    kmain_outb(0x64, command);
}

static u8 ps2_read_data(void) {
    if (!ps2_wait_input()) return 0xFF;
    return kmain_inb(0x60);
}

static void ps2_write_data(u8 data) {
    ps2_wait_output();
    kmain_outb(0x60, data);
}

static u8 ps2_configure(void) {
    ps2_command(0xAE);
    ps2_command(0xA8);
    ps2_command(0x20);
    u8 config = ps2_read_data();
    config |= 0x03;
    config |= 0x20;
    ps2_command(0x60);
    ps2_write_data(config);
    for (volatile u32 i = 0; i < 10000 && (kmain_inb(0x64) & 0x01); i++) {
        (void)kmain_inb(0x60);
    }
    return config;
}

static int mouse_present;
static u8 mouse_packet[3];
static u8 mouse_packet_size;
static i32 mouse_x;
static i32 mouse_y;
static u8 mouse_buttons;
static u32 mouse_bytes;

static int mouse_init(void) {
    mouse_present = 0;
    ps2_command(0xD4);
    ps2_write_data(0xFF);
    u8 ack = ps2_read_data();
    if (ack != 0xFA) {
        kmain_puts("Mouse reset ACK: ");
        kmain_puthex(ack);
        kmain_puts("\r\n");
        return -1;
    }
    (void)ps2_read_data();
    (void)ps2_read_data();
    ps2_command(0xD4);
    ps2_write_data(0xF3);
    (void)ps2_read_data();
    ps2_write_data(100);
    (void)ps2_read_data();
    ps2_command(0xD4);
    ps2_write_data(0xF4);
    (void)ps2_read_data();
    kmain_outb(0xA1, kmain_inb(0xA1) & (u8)~0x02);
    mouse_packet_size = 0;
    mouse_present = 1;
    return 0;
}

static u8 shift_down;
static u8 caps_lock;

static char keyboard_map(u8 scancode) {
    const char normal[] = "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*0 \0";
    const char shifted[] = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*0 \0";
    if (scancode >= sizeof(normal) - 1) return 0;
    char value = shift_down ? shifted[scancode] : normal[scancode];
    if (caps_lock && value >= 'a' && value <= 'z') value = (char)(value - 'a' + 'A');
    return value;
}

static char keyboard_buffer[256];
static u8 keyboard_head;
static u8 keyboard_tail;

static void keyboard_handle(u8 scancode) {
    if (scancode == 0xE0) return;
    if (scancode & 0x80) {
        u8 released = scancode & 0x7F;
        if (released == 0x2A || released == 0x36) shift_down = 0;
        return;
    }
    if (scancode == 0x2A || scancode == 0x36) {
        shift_down = 1;
        return;
    }
    if (scancode == 0x3A) {
        caps_lock = (u8)!caps_lock;
        return;
    }
    char value = keyboard_map(scancode);
    if (!value) return;
    u8 next = (u8)((keyboard_head + 1) & 255);
    if (next != keyboard_tail) {
        keyboard_buffer[keyboard_head] = value;
        keyboard_head = next;
    }
}

static int keyboard_getchar(void) {
    if (keyboard_head == keyboard_tail) return -1;
    char value = keyboard_buffer[keyboard_tail];
    keyboard_tail = (u8)((keyboard_tail + 1) & 255);
    return value;
}

static void mouse_handle(u8 byte) {
    if (!mouse_present) return;
    mouse_bytes++;
    mouse_packet[mouse_packet_size++] = byte;
    if (mouse_packet_size != 3) return;
    mouse_packet_size = 0;
    u8 status = mouse_packet[0];
    if (status & 0xC0) return;
    i32 dx = (i32)(signed char)mouse_packet[1];
    i32 dy = -(i32)(signed char)mouse_packet[2];
    mouse_x += dx;
    mouse_y += dy;
    mouse_buttons = status & 0x07;
}

static void ps2_poll(void) {
    u8 status = kmain_inb(0x64);
    if (!(status & 0x01)) return;
    u8 data = kmain_inb(0x60);
    if (status & 0x20) mouse_handle(data);
    else keyboard_handle(data);
}

static char line_buffer[128];
static u8 line_length;

static int line_equals(const char *line, const char *command) {
    while (*command) {
        if (*line++ != *command++) return 0;
    }
    return *line == 0;
}

static void mouse_status(void) {
    kmain_puts("Mouse status:\n  Present: ");
    kmain_puts(mouse_present ? "YES\n" : "NO\n");
    kmain_puts("  Position: (");
    kmain_putdec_signed(mouse_x);
    kmain_puts(", ");
    kmain_putdec_signed(mouse_y);
    kmain_puts(")\n  Buttons: ");
    kmain_putdec(mouse_buttons & 1);
    kmain_puts(" ");
    kmain_putdec((mouse_buttons >> 1) & 1);
    kmain_puts(" ");
    kmain_putdec((mouse_buttons >> 2) & 1);
    kmain_puts("\n  Bytes: ");
    kmain_putdec(mouse_bytes);
    kmain_puts("\n");
}

static void memory_report(void) {
    const boot64_memory_stats_t *stats = boot64_memory_stats();
    if (!stats->ready) {
        kmain_puts("PMM64: not ready\n");
        return;
    }
    kmain_puts("Physical memory manager: READY\n");
    kmain_puts("  Usable bytes: ");
    kmain_puthex(stats->usable_bytes);
    kmain_puts("\n  Free bytes:   ");
    kmain_puthex(stats->free_bytes);
    kmain_puts("\n  Max physical: ");
    kmain_puthex(stats->max_physical_address);
    kmain_puts("\n  Map entries:  ");
    kmain_putdec(stats->map_entries);
    kmain_puts("\n");
}

static void proc_demo_task(u64 argument) {
    for (u32 tick = 1; tick <= 3; ++tick) {
        kmain_puts("task ");
        kmain_putdec((u32)argument);
        kmain_puts(" tick ");
        kmain_putdec(tick);
        kmain_puts("\n");
        proc64_yield();
    }
}

static const char *proc_state_name(u32 state) {
    if (state == PROC64_READY) return "READY";
    if (state == PROC64_RUNNING) return "RUNNING";
    if (state == PROC64_ZOMBIE) return "ZOMBIE";
    return "FREE";
}

static void proc_list(void) {
    proc64_info_t info;
    kmain_puts("PROC64 tasks: ");
    kmain_putdec(proc64_active_count());
    kmain_puts("\n");
    for (u32 slot = 0; slot < 16; ++slot) {
        if (proc64_get_info(slot, &info) == 0 && info.state != PROC64_FREE) {
            kmain_puts("  #");
            kmain_putdec(info.id);
            kmain_puts(" ");
            kmain_puts(info.name);
            kmain_puts(" ");
            kmain_puts(proc_state_name(info.state));
            kmain_puts(" switches=");
            kmain_puthex(info.switches);
            kmain_puts("\n");
        }
    }
}

static void proc_demo(void) {
    int first = proc64_spawn("alpha", proc_demo_task, 1ULL);
    int second = proc64_spawn("beta", proc_demo_task, 2ULL);
    if (first < 0 || second < 0) {
        kmain_puts("PROC64: task creation failed\n");
        return;
    }
    kmain_puts("PROC64: spawned alpha and beta\n");
    proc64_run();
    kmain_puts("PROC64: demo complete\n");
}

static void memory_test(void) {
    u64 frame = boot64_frame_alloc();
    if (frame == 0ULL) {
        kmain_puts("FRAME TEST: FAIL (no free frame)\n");
        return;
    }

    /* The bootstrap identity map must make this physical frame directly usable. */
    volatile u64 *probe = (volatile u64 *)(unsigned long)frame;
    u64 saved0 = probe[0];
    u64 saved1 = probe[1];
    probe[0] = 0x564543544F524436ULL;
    probe[1] = 0x4D454D4F52595445ULL;
    int memory_ok = probe[0] == 0x564543544F524436ULL &&
                    probe[1] == 0x4D454D4F52595445ULL;
    probe[0] = saved0;
    probe[1] = saved1;

    int free_result = boot64_frame_free(frame);
    int double_free_result = boot64_frame_free(frame);
    if (memory_ok && free_result == 0 && double_free_result == -4) {
        kmain_puts("FRAME TEST: PASS (identity map, allocate/free, double-free guard)\n");
    } else {
        kmain_puts("FRAME TEST: FAIL (memory access or allocator invariant)\n");
    }
}

static void akasha_status(void) {
    kmain_puts("AKASHA x64 bridge: READY\n");
    kmain_puts("Seed concepts: 3\n");
    kmain_puts("Hypervector core: staged for native port\n");
}

static void execute_line(char *line) {
    if (line_equals(line, "help")) {
        kmain_puts("Commands: help ver mem mem test proc list proc demo ai stats mouse status clear halt reboot\n");
    } else if (line_equals(line, "ver")) {
        kmain_puts("VECTORD OS x86-64 memory/process core 2026.2\n");
    } else if (line_equals(line, "mem") || line_equals(line, "mem stats")) {
        memory_report();
    } else if (line_equals(line, "mem test")) {
        memory_test();
    } else if (line_equals(line, "proc") || line_equals(line, "proc list")) {
        proc_list();
    } else if (line_equals(line, "proc demo")) {
        proc_demo();
    } else if (line_equals(line, "ai stats") || line_equals(line, "ai")) {
        akasha_status();
    } else if (line_equals(line, "mouse status") || line_equals(line, "mouse")) {
        mouse_status();
    } else if (line_equals(line, "clear")) {
        kmain_puts("\033[2J\033[H");
    } else if (line_equals(line, "halt")) {
        for (;;) __asm__ volatile ("hlt");
    } else if (line_equals(line, "reboot")) {
        kmain_outb(0x64, 0xFE);
        for (;;) __asm__ volatile ("hlt");
    } else if (line[0]) {
        kmain_puts("Unknown command: ");
        kmain_puts(line);
        kmain_puts("\n");
    }
}

static void process_input(int value) {
    if (value == '\r' || value == '\n') {
        line_buffer[line_length] = 0;
        kmain_putc('\n');
        execute_line(line_buffer);
        line_length = 0;
        kmain_puts("vectord64> ");
        return;
    }
    if (value == 8 || value == 127) {
        if (line_length > 0) {
            line_length--;
            kmain_puts("\b \b");
        }
        return;
    }
    if (value >= 32 && value < 127 && line_length < sizeof(line_buffer) - 1) {
        line_buffer[line_length++] = (char)value;
        kmain_putc((char)value);
    }
}

extern u8 _kernel_start[];
extern u8 _kernel_end[];

void kernel64_main(u32 boot_magic, u32 boot_info) {
    serial_init();
    vga_clear();
    int memory_result = boot64_memory_init(
        (u64)boot_info,
        (u64)(unsigned long)_kernel_start,
        (u64)(unsigned long)_kernel_end
    );
    proc64_init();
    kmain_puts("\r\n\r\n=== VECTORD OS 64-bit Mode ===\r\n");
    kmain_puts("\r\n        .-^\"-.\r\n       /  o o  \\\r\n      |    ^    |\r\n       \\  '-'  /\r\n        '-----'\r\n");
    kmain_puts("FREE INFORMATION FOR ALL SEXY GS\r\n");
    kmain_puts("The map is not the territory, but curiosity still redraws it.\r\n");
    kmain_puts("\r\n    .-\"\"\"-.        .-\"\"\"-.\r\n   /  o   o  \\      /  o   o  \\\r\n  |    _    |    |    _    |\r\n   \\  '-'  /      \\  '-'  /\r\n    '-----'        '-----'\r\n");
    kmain_puts("SOSSAGE: SIGNAL LOST // KEEP THE SIGNAL ALIVE\r\n");
    kmain_puts("When the map ends, the signal begins.\r\n");
    kmain_puts("Boot magic: ");
    kmain_puthex(boot_magic);
    kmain_puts("\r\nBoot info:  ");
    kmain_puthex(boot_info);
    kmain_puts("\r\n");
    if (memory_result == 0) {
        kmain_puts("PMM64: READY\r\n");
        memory_report();
    } else {
        kmain_puts("PMM64: ERROR ");
        kmain_putdec_signed(memory_result);
        kmain_puts("\r\n");
    }
    kmain_puts("PROC64: READY (cooperative kernel tasks)\r\n");
    ps2_configure();
    kmain_puts("PS/2 keyboard: polling ready\r\n");
    kmain_puts("PS/2 mouse: ");
    kmain_puts(mouse_init() == 0 ? "ready\r\n" : "not detected\r\n");
    akasha_status();
    kmain_puts("Type help. ESC is not required in serial mode.\r\n\r\nvectord64> ");
    for (;;) {
        ps2_poll();
        int keyboard = keyboard_getchar();
        if (keyboard >= 0) process_input(keyboard);
        int serial = kmain_getc();
        if (serial >= 0) process_input(serial);
        __asm__ volatile ("pause");
    }
}
