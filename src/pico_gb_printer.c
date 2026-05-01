#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/timer.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "tusb.h"

#include "globals.h"

#include "gb_printer.h"
#include "linkcable.h"
#include "datablocks.h"
#include "remote.h"
#include "usb_serial_transport.h"

bool debug_enable = ENABLE_DEBUG;

datafile_t *allocated_file = NULL;
uint32_t last_file_len = 0;
uint32_t picture_count = 0;
bool is_printing = false;

static bool double_init = false;

void receive_data_reset(void) {
    is_printing = false;
    if (!allocated_file) return;
    last_file_len = allocated_file->size;
    if (push_file(allocated_file)) picture_count++;
    allocated_file = NULL;
}

void receive_data_init(void) {
    if (double_init) receive_data_reset();
    double_init = true;
}

void receive_data_write(uint8_t b) {
    double_init = false;
    datablock_t *block;
    if (!allocated_file) {
        allocated_file = allocate_file();
        if (!allocated_file) return;
    }
    block = allocated_file->last;
    if (!block) {
        block = allocate_block();
        if (!block) return;
        allocated_file->first = allocated_file->last = block;
    }
    if (block->size >= DATABLOCK_SIZE) {
        block = allocate_block();
        if (!block) return;
        allocated_file->last->next = block;
        allocated_file->last = block;
    }
    block->data[block->size++] = b;
    allocated_file->size++;
}

void receive_data_commit(uint8_t cmd) {
    if (cmd == CAM_COMMAND_TRANSFER) receive_data_reset();
}

static bool next_reset = false;
static bool link_cable_data_received = false;

void link_cable_ISR(void) {
    linkcable_slave_send(protocol_data_process(linkcable_slave_receive()));
    link_cable_data_received = true;
    is_printing = true;
}

int64_t link_cable_watchdog(alarm_id_t id, void *user_data) {
    (void)id;
    (void)user_data;
    next_reset = true;
    return MS(300);
}

static bool next_key = false;

int64_t remote_control(alarm_id_t id, void *user_data) {
    (void)id;
    (void)user_data;
    next_key = true;
    return MS(17);
}

volatile uint8_t old_joypad = 0, joypad = 0;
const uint8_t joypad_pins[32] = {
    [PIN_A]       = J_A,
    [PIN_A_ALT]   = J_A,
    [PIN_B]       = J_B,
    [PIN_START]   = J_START,
    [PIN_SELECT]  = J_SELECT,
    [PIN_UP]      = J_UP,
    [PIN_DOWN]    = J_DOWN,
    [PIN_LEFT]    = J_LEFT,
    [PIN_RIGHT]   = J_RIGHT
};

static void keyboard_callback(uint gpio, uint32_t events) {
    if (events == GPIO_IRQ_EDGE_RISE) joypad |= joypad_pins[(gpio & 0x1fu)]; else joypad &= ~joypad_pins[(gpio & 0x1fu)];
}

int main(void) {
    speed_240_MHz = set_sys_clock_khz(240000, false);

    LED_INIT;
    LED_ON;

    reset_data_blocks();

    for (uint8_t i = 0; i != LENGTH(joypad_pins); ++i) {
        if (joypad_pins[i]) {
            gpio_init(i);
            gpio_pull_down(i);
            gpio_set_dir(i, GPIO_IN);
            gpio_set_irq_enabled_with_callback(i, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true, &keyboard_callback);
        }
    }

    usb_serial_transport_init();
    linkcable_init(link_cable_ISR);

    add_alarm_in_us(MS(300), link_cable_watchdog, NULL, true);
    add_alarm_in_us(MS(17), remote_control, NULL, true);

    LED_OFF;

    while (true) {
#ifdef LED_PIN
        if (is_printing) LED_ON; else LED_OFF;
#endif
        static uint8_t keys;
        if (next_key) {
            if (old_joypad != joypad) {
                keys_push(old_joypad = joypad);
            }
            if (!is_printing && keys_pop(&keys)) remote_send(keys);
            next_key = false;
        }

        if (next_reset) {
            if (!link_cable_data_received) {
                linkcable_reset(true);
                protocol_reset();
                receive_data_reset();
            } else {
                link_cable_data_received = false;
            }
            next_reset = false;
        }

        tud_task();
        usb_serial_transport_task();
    }

    return 0;
}
