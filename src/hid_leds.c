/*
 * Own USB HID interface of the X201 Tablet status bar (CONFIG_X201T_STATUSBAR_HID_DEVICE):
 * one vendor-defined output report of 2 bytes with the LEDs the PC drives (X201T_HOST_*), and a
 * 1-byte feature report with the protocol version (X201T_HOST_PROTOCOL_VERSION) the PC can check.
 * Linux binds only hidraw to it, so the keyboard LED report of ZMK is not touched and nothing
 * else on the PC (desktop, console, other keyboards) writes these LEDs.
 * Without the PC (no daemon) the firmware drives power and sleep by itself.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_hid.h>
#include <zephyr/logging/log.h>

#include <x201t_statusbar.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define REPORT_LEN 2

/* Usage page 0xFF00, usage 0x58 ('X'): the PC finds the interface by this descriptor. */
static const uint8_t sb_report_desc[] = {
    0x06, 0x00, 0xFF,       /* Usage Page (Vendor 0xFF00) */
    0x09, 0x58,             /* Usage (0x58) */
    0xA1, 0x01,             /* Collection (Application) */
    0x09, 0x01,             /*   Usage (0x01) */
    0x15, 0x00,             /*   Logical Minimum (0) */
    0x26, 0xFF, 0x00,       /*   Logical Maximum (255) */
    0x75, 0x08,             /*   Report Size (8) */
    0x95, REPORT_LEN,       /*   Report Count (2) */
    0x91, 0x02,             /*   Output (Data, Var, Abs) */
    0x09, 0x02,             /*   Usage (0x02) */
    0x95, 0x01,             /*   Report Count (1) */
    0xB1, 0x02,             /*   Feature (Data, Var, Abs): protocol version */
    0xC0,                   /* End Collection */
};

static uint8_t last_report[REPORT_LEN];
static uint8_t version_report[1] = {X201T_HOST_PROTOCOL_VERSION};

#define HID_REPORT_TYPE_OUTPUT 0x200
#define HID_REPORT_TYPE_FEATURE 0x300
#define HID_REPORT_TYPE_MASK 0xff00

static int set_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    if ((setup->wValue & HID_REPORT_TYPE_MASK) != HID_REPORT_TYPE_OUTPUT || *len < 1) {
        return -ENOTSUP;
    }
    last_report[0] = (*data)[0];
    last_report[1] = *len >= 2 ? (*data)[1] : 0;
    x201t_statusbar_host_report(sys_get_le16(last_report));
    return 0;
}

static int get_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    switch (setup->wValue & HID_REPORT_TYPE_MASK) {
    case HID_REPORT_TYPE_OUTPUT:
        *data = last_report;
        *len = REPORT_LEN;
        return 0;
    case HID_REPORT_TYPE_FEATURE: /* read only: a SET of it is refused by set_report_cb */
        *data = version_report;
        *len = sizeof(version_report);
        return 0;
    default:
        return -ENOTSUP;
    }
}

static const struct hid_ops sb_hid_ops = {
    .get_report = get_report_cb,
    .set_report = set_report_cb,
};

static int sb_hid_init(void) {
    const struct device *hid_dev = device_get_binding(CONFIG_X201T_STATUSBAR_HID_DEVICE);
    if (hid_dev == NULL) {
        LOG_ERR("Status bar: no USB HID device \"%s\" (CONFIG_USB_HID_DEVICE_COUNT too small?)",
                CONFIG_X201T_STATUSBAR_HID_DEVICE);
        return -EINVAL;
    }
    usb_hid_register_device(hid_dev, sb_report_desc, sizeof(sb_report_desc), &sb_hid_ops);
    return usb_hid_init(hid_dev);
}

/* must run before ZMK enables USB */
SYS_INIT(sb_hid_init, APPLICATION, CONFIG_ZMK_USB_HID_INIT_PRIORITY);
