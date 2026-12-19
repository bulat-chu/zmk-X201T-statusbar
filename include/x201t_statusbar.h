#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/sys/util.h>

/* Panel LEDs. Bits 0..5 = ATmega PB pin (register 0x81), bits 8..15 = 8 + ATmega PD pin
 * (register 0x84, patched panel firmware: panel-firmware/). */
#define X201T_LED_AC BIT(0)
#define X201T_LED_SLEEP BIT(1)
#define X201T_LED_BAT_ORANGE BIT(2)
#define X201T_LED_BAT_GREEN BIT(3)
#define X201T_LED_CAPS BIT(4)
#define X201T_LED_NUM BIT(5)
#define X201T_LED_DISK BIT(8 + 2)
#define X201T_LED_WWAN BIT(8 + 4)
#define X201T_LED_POWER BIT(8 + 5)
#define X201T_LED_BLUETOOTH BIT(8 + 6)
#define X201T_LED_WIFI BIT(8 + 7)

/* Set the lit LEDs (X201T_LED_*). Written to the panel by the polling thread. */
void x201t_statusbar_set_leds(uint16_t lit);

/* Host asleep: stop reading the panel buttons, only write LED changes. */
void x201t_statusbar_panel_sleep(bool sleep);

/* Called once by the panel thread when the panel answers for the first time after power-up. */
void x201t_statusbar_panel_online(void);

/* Output report of the status bar HID interface (2 bytes, little endian), set by the PC
 * (linux/x201t-statusbar daemon). */
#define X201T_HOST_AC BIT(0)
#define X201T_HOST_BAT_ORANGE BIT(1)
#define X201T_HOST_BAT_GREEN BIT(2)
#define X201T_HOST_DISK BIT(3)
#define X201T_HOST_WIFI BIT(4)
#define X201T_HOST_BLUETOOTH BIT(5)
#define X201T_HOST_WWAN BIT(6)
#define X201T_HOST_POWER BIT(8)
#define X201T_HOST_SLEEP BIT(9)

/* Version of this report layout; the PC reads it from the feature report of the interface. */
#define X201T_HOST_PROTOCOL_VERSION 1

/* Called by the HID interface for every output report from the PC. */
void x201t_statusbar_host_report(uint16_t bits);
