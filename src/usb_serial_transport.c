#include "usb_serial_transport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico/bootrom.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "gb_printer.h"
#include "globals.h"
#include "remote.h"

extern bool debug_enable;
extern uint32_t last_file_len;
extern uint32_t picture_count;
extern bool is_printing;

static datafile_t *replay_file = NULL;
static datafile_t *send_file = NULL;
static datablock_t *send_block = NULL;
static uint32_t send_block_offset = 0;
static uint32_t send_payload_remaining = 0;
static uint32_t send_crc = 0;
static uint8_t send_type = 0;
static uint16_t send_flags = 0;
static bool sending_crc = false;
static bool connected = false;
static bool banner_sent = false;

static uint8_t line_buffer[64];
static uint32_t line_len = 0;
static uint8_t small_payload[64];
static uint8_t small_frame[sizeof(small_payload) + PGBS_HEADER_SIZE + PGBS_CRC_SIZE];
static uint32_t small_frame_len = 0;
static uint32_t small_frame_offset = 0;

static void reset_connection_state(void) {
    send_file = NULL;
    send_block = NULL;
    send_block_offset = 0;
    send_payload_remaining = 0;
    sending_crc = false;
    connected = false;
    banner_sent = false;
    line_len = 0;
    small_frame_len = 0;
    small_frame_offset = 0;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, uint32_t len) {
    crc = ~crc;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint32_t bit = 0; bit < 8; bit++) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

static void put_u16(uint8_t *dst, uint16_t value) {
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *dst, uint32_t value) {
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
    dst[2] = (uint8_t)(value >> 16);
    dst[3] = (uint8_t)(value >> 24);
}

static void make_header(uint8_t *dst, uint8_t type, uint16_t flags, uint32_t length) {
    dst[0] = 'P';
    dst[1] = 'G';
    dst[2] = 'B';
    dst[3] = 'S';
    dst[4] = PGBS_FRAME_VERSION;
    dst[5] = type;
    put_u16(dst + 6, flags);
    put_u32(dst + 8, length);
}

static bool write_bytes(const uint8_t *data, uint32_t len, uint32_t *offset) {
    while (*offset < len) {
        uint32_t available = tud_cdc_write_available();
        if (!available) {
            tud_cdc_write_flush();
            return false;
        }

        uint32_t chunk = len - *offset;
        if (chunk > available) chunk = available;
        tud_cdc_write(data + *offset, chunk);
        *offset += chunk;
    }

    tud_cdc_write_flush();
    return true;
}

static void start_small_frame(uint8_t type, uint16_t flags, const uint8_t *payload, uint32_t length) {
    if (length > sizeof(small_payload)) length = sizeof(small_payload);

    make_header(small_frame, type, flags, length);
    if (length) memcpy(small_frame + PGBS_HEADER_SIZE, payload, length);

    uint32_t crc = crc32_update(0, payload, length);
    put_u32(small_frame + PGBS_HEADER_SIZE + length, crc);

    small_frame_len = PGBS_HEADER_SIZE + length + PGBS_CRC_SIZE;
    small_frame_offset = 0;
}

static void start_file_frame(datafile_t *file, uint16_t flags) {
    uint8_t header[PGBS_HEADER_SIZE];

    send_file = file;
    send_block = file->first;
    send_block_offset = 0;
    send_payload_remaining = file->size;
    send_crc = 0;
    send_type = PGBS_TYPE_JOB;
    send_flags = flags;
    sending_crc = false;

    make_header(header, send_type, send_flags, file->size);
    start_small_frame(PGBS_TYPE_JOB, send_flags, NULL, 0);
    memcpy(small_frame, header, PGBS_HEADER_SIZE);
    small_frame_len = PGBS_HEADER_SIZE;
}

static void finish_file_frame(void) {
    uint8_t crc_bytes[PGBS_CRC_SIZE];
    put_u32(crc_bytes, send_crc);
    start_small_frame(PGBS_TYPE_JOB, send_flags, NULL, 0);
    memcpy(small_frame, crc_bytes, PGBS_CRC_SIZE);
    small_frame_len = PGBS_CRC_SIZE;
    small_frame_offset = 0;
    sending_crc = true;
}

static void free_queue(void) {
    datafile_t *file;
    while ((file = pop_file()) != NULL) {
        free_file(file);
    }
    picture_count = 0;
}

void usb_serial_transport_clear(void) {
    free_queue();
    if (replay_file) {
        free_file(replay_file);
        replay_file = NULL;
    }
}

static void send_status(void) {
    uint32_t offset = 0;
    put_u32(small_payload + offset, picture_count);
    offset += 4;
    put_u32(small_payload + offset, last_file_len);
    offset += 4;
    put_u32(small_payload + offset, replay_file ? replay_file->size : 0);
    offset += 4;
    small_payload[offset++] = is_printing ? 1 : 0;
    small_payload[offset++] = replay_file ? 1 : 0;
    small_payload[offset++] = debug_enable ? 1 : 0;
    small_payload[offset++] = 0;
    start_small_frame(PGBS_TYPE_STATUS, 0, small_payload, offset);
}

static void send_ack(const char *message) {
    start_small_frame(PGBS_TYPE_ACK, 0, (const uint8_t *)message, strlen(message));
}

static void send_error(const char *message) {
    start_small_frame(PGBS_TYPE_ERROR, 0, (const uint8_t *)message, strlen(message));
}

static void send_next_file(void) {
    datafile_t *file = pop_last_file();
    if (!file) {
        send_status();
        return;
    }

    if (picture_count) picture_count--;
    if (replay_file) free_file(replay_file);
    replay_file = file;
    start_file_frame(file, 0);
}

static void send_replay_file(void) {
    if (!replay_file) {
        send_status();
        return;
    }

    start_file_frame(replay_file, PGBS_FLAG_REPLAY);
}

static bool command_equals(const char *command, const char *expected) {
    return strcmp(command, expected) == 0;
}

static void handle_line_command(char *command) {
    char *arg = strchr(command, ' ');
    if (arg) *arg++ = 0;

    if (command_equals(command, "STATUS")) {
        send_status();
    } else if (command_equals(command, "GET_NEXT")) {
        send_next_file();
    } else if (command_equals(command, "GET_LAST")) {
        send_replay_file();
    } else if (command_equals(command, "CLEAR")) {
        usb_serial_transport_clear();
        send_ack("CLEAR");
    } else if (command_equals(command, "DEBUG")) {
        debug_enable = arg && (arg[0] == '1' || arg[0] == 'Y' || arg[0] == 'y');
        send_status();
    } else if (command_equals(command, "CLICK")) {
        if (!arg) {
            send_error("CLICK requires a key mask");
            return;
        }
        keys_click((uint8_t)strtoul(arg, NULL, 0));
        send_ack("CLICK");
    } else if (command_equals(command, "BOOTSEL")) {
        if (debug_enable) {
            send_ack("BOOTSEL");
            tud_cdc_write_flush();
            reset_usb_boot(0, 0);
        } else {
            send_error("BOOTSEL requires DEBUG 1");
        }
    } else {
        send_error("Unknown command");
    }
}

static void read_commands(void) {
    while (tud_cdc_available()) {
        uint8_t ch;
        tud_cdc_read(&ch, 1);

        if (ch == '\r') continue;
        if (ch == '\n') {
            line_buffer[line_len] = 0;
            if (line_len) handle_line_command((char *)line_buffer);
            line_len = 0;
            continue;
        }

        if (line_len < sizeof(line_buffer) - 1) {
            line_buffer[line_len++] = ch;
        } else {
            line_len = 0;
            send_error("Command too long");
        }
    }
}

static bool service_small_frame(void) {
    if (!small_frame_len) return true;
    if (!write_bytes(small_frame, small_frame_len, &small_frame_offset)) return false;
    small_frame_len = 0;
    small_frame_offset = 0;
    return true;
}

static void service_file_frame(void) {
    if (!send_file) return;
    if (!service_small_frame()) return;

    while (send_block && send_payload_remaining) {
        uint32_t available = tud_cdc_write_available();
        if (!available) {
            tud_cdc_write_flush();
            return;
        }

        uint32_t chunk = send_block->size - send_block_offset;
        if (chunk > send_payload_remaining) chunk = send_payload_remaining;
        if (chunk > available) chunk = available;

        const uint8_t *data = send_block->data + send_block_offset;
        tud_cdc_write(data, chunk);
        send_crc = crc32_update(send_crc, data, chunk);
        send_block_offset += chunk;
        send_payload_remaining -= chunk;

        if (send_block_offset >= send_block->size) {
            send_block = send_block->next;
            send_block_offset = 0;
        }
    }

    if (send_payload_remaining) {
        tud_cdc_write_flush();
        return;
    }

    if (!sending_crc) finish_file_frame();
    if (!service_small_frame()) return;

    send_file = NULL;
    send_block = NULL;
    sending_crc = false;
}

void usb_serial_transport_init(void) {
    tusb_init();
}

void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts) {
    (void)itf;
    (void)rts;

    if (!dtr) {
        reset_connection_state();
        return;
    }

    connected = false;
    banner_sent = false;
    line_len = 0;
}

void usb_serial_transport_task(void) {
    bool now_connected = tud_cdc_connected();
    if (!now_connected) {
        connected = false;
        banner_sent = false;
        line_len = 0;
        return;
    }

    if (!connected) {
        connected = true;
        banner_sent = false;
    }

    if (!send_file && !small_frame_len) read_commands();

    if (!banner_sent && !small_frame_len && !send_file) {
        static const char banner[] = "PICO GB SERIAL v1\r\n";
        tud_cdc_write(banner, sizeof(banner) - 1);
        tud_cdc_write_flush();
        start_small_frame(PGBS_TYPE_HELLO, 0, (const uint8_t *)"PICO GB SERIAL v1", 17);
        banner_sent = true;
    }

    if (send_file) {
        service_file_frame();
        return;
    }

    if (!service_small_frame()) return;

    if (files_allocated()) {
        send_next_file();
        service_file_frame();
    }
}
