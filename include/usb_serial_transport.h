#ifndef _USB_SERIAL_TRANSPORT_H_INCLUDE_
#define _USB_SERIAL_TRANSPORT_H_INCLUDE_

#include <stdbool.h>
#include <stdint.h>

#include "datablocks.h"

#define PGBS_FRAME_VERSION 1
#define PGBS_HEADER_SIZE 12
#define PGBS_CRC_SIZE 4

#define PGBS_FLAG_REPLAY 0x0001u
#define PGBS_FLAG_TRANSFER 0x0002u

#define PGBS_TYPE_HELLO 0x01u
#define PGBS_TYPE_STATUS 0x02u
#define PGBS_TYPE_JOB 0x10u
#define PGBS_TYPE_ACK 0x20u
#define PGBS_TYPE_ERROR 0x7fu

void usb_serial_transport_init(void);
void usb_serial_transport_task(void);
void usb_serial_transport_clear(void);

#endif
