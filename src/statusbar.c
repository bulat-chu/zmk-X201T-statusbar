/*
 * X201 Tablet status bar: what the eleven panel LEDs show.
 *   Caps Lock, Num Lock : host keyboard LEDs (off while the host sleeps)
 *   Power, Sleep        : set by the PC (daemon of linux/: power on while running and until
 *                         the PC is off, sleep before suspend, both off at hibernate). While
 *                         the bus is suspended (sleep, or a PC that is off but keeps USB
 *                         powered) the PC's power LED is not shown. Until the PC
 *                         sends its first report after power-up or a USB reset: power = USB host
 *                         awake, sleep = USB host suspended.
 *   AC, battery orange / green, drive, Wi-Fi, Bluetooth, WWAN : set by the PC through the
 *                         status bar HID interface (CONFIG_X201T_STATUSBAR_HOST_LEDS, hid_leds.c)
 * While the host sleeps the panel buttons are not read, only the sleep LED is lit (blinking
 * with CONFIG_X201T_STATUSBAR_SLEEP_BLINK; AC / battery too with ..._POWER_LEDS_IN_SLEEP).
 * With CONFIG_X201T_STATUSBAR_BOOT_TEST every LED lights alone once at power-up.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/logging/log.h>

#include <zmk/event_manager.h>
#include <zmk/events/hid_indicators_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/usb.h>

#include <x201t_statusbar.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

/* standard keyboard LED report bits */
#define IND_NUM_LOCK BIT(0)
#define IND_CAPS_LOCK BIT(1)

/* written from the USB stack, the event manager and the panel thread; everything that sets
 * LEDs runs on the system work queue */
static atomic_t indicators;
static atomic_t host_bits;
static atomic_t host_managed; /* the PC has sent a report since power-up / the last USB reset */
static atomic_t suspended;
static atomic_t boot_test_running = ATOMIC_INIT(IS_ENABLED(CONFIG_X201T_STATUSBAR_BOOT_TEST));

static const struct {
    uint16_t host;
    uint16_t led;
} host_map[] = {
    {X201T_HOST_AC, X201T_LED_AC},
    {X201T_HOST_BAT_ORANGE, X201T_LED_BAT_ORANGE},
    {X201T_HOST_BAT_GREEN, X201T_LED_BAT_GREEN},
    {X201T_HOST_DISK, X201T_LED_DISK},
    {X201T_HOST_WIFI, X201T_LED_WIFI},
    {X201T_HOST_BLUETOOTH, X201T_LED_BLUETOOTH},
    {X201T_HOST_WWAN, X201T_LED_WWAN},
};

#define HOST_KEPT_IN_SLEEP (X201T_HOST_AC | X201T_HOST_BAT_ORANGE | X201T_HOST_BAT_GREEN)

static uint16_t compute_leds(void) {
    const bool sleeping = atomic_get(&suspended);
    const zmk_hid_indicators_t ind = (zmk_hid_indicators_t)atomic_get(&indicators);
    uint16_t host = (uint16_t)atomic_get(&host_bits);
    uint16_t lit = 0;

    if (!sleeping) {
        if (ind & IND_CAPS_LOCK) {
            lit |= X201T_LED_CAPS;
        }
        if (ind & IND_NUM_LOCK) {
            lit |= X201T_LED_NUM;
        }
    }

    if (atomic_get(&host_managed)) {
        /* sleeping: the PC is asleep or off (it may have left its power LED set at shutdown) */
        if ((host & X201T_HOST_POWER) && !sleeping) {
            lit |= X201T_LED_POWER;
        }
        if (host & X201T_HOST_SLEEP) {
            lit |= X201T_LED_SLEEP;
        }
    } else {
        lit |= sleeping ? X201T_LED_SLEEP : X201T_LED_POWER;
    }

    if (sleeping) {
        host &= IS_ENABLED(CONFIG_X201T_STATUSBAR_POWER_LEDS_IN_SLEEP) ? HOST_KEPT_IN_SLEEP : 0;
    }
    for (size_t i = 0; i < ARRAY_SIZE(host_map); i++) {
        if (host & host_map[i].host) {
            lit |= host_map[i].led;
        }
    }
    return lit;
}

/* ------------------------------------------------------- blinking sleep LED */

#if IS_ENABLED(CONFIG_X201T_STATUSBAR_SLEEP_BLINK)
BUILD_ASSERT(CONFIG_X201T_STATUSBAR_SLEEP_BLINK_ON_MS < CONFIG_X201T_STATUSBAR_SLEEP_BLINK_PERIOD_MS,
             "the on time must be shorter than the period");

static bool blink_active, blink_on;
static void apply_now(void);
static void blink_cb(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(blink_work, blink_cb);

static void blink_cb(struct k_work *work) {
    blink_on = !blink_on;
    k_work_schedule(&blink_work, K_MSEC(blink_on ? CONFIG_X201T_STATUSBAR_SLEEP_BLINK_ON_MS
                                                 : CONFIG_X201T_STATUSBAR_SLEEP_BLINK_PERIOD_MS -
                                                       CONFIG_X201T_STATUSBAR_SLEEP_BLINK_ON_MS));
    apply_now();
}

/* the sleep LED blinks only while the host really sleeps (USB suspended) */
static uint16_t blink(uint16_t lit) {
    const bool want = atomic_get(&suspended) && (lit & X201T_LED_SLEEP);
    if (want && !blink_active) {
        blink_active = blink_on = true; /* start lit */
        k_work_schedule(&blink_work, K_MSEC(CONFIG_X201T_STATUSBAR_SLEEP_BLINK_ON_MS));
    } else if (!want && blink_active) {
        blink_active = false;
        k_work_cancel_delayable(&blink_work);
    }
    return (blink_active && !blink_on) ? (lit & ~X201T_LED_SLEEP) : lit;
}
#else
static uint16_t blink(uint16_t lit) { return lit; }
#endif

/* --------------------------------------------------------------- apply */

static void apply_now(void) {
    if (!atomic_get(&boot_test_running)) {
        x201t_statusbar_set_leds(blink(compute_leds()));
    }
}

static void apply_work_cb(struct k_work *work) { apply_now(); }
static K_WORK_DEFINE(apply_work, apply_work_cb);
static void statusbar_apply(void) { k_work_submit(&apply_work); }

void x201t_statusbar_host_report(uint16_t bits) {
    atomic_set(&host_bits, bits);
    atomic_set(&host_managed, 1);
    LOG_DBG("Status bar: host report 0x%04x", bits);
    statusbar_apply();
}

/* -------------------------------------------------------- power-up running light */

#if IS_ENABLED(CONFIG_X201T_STATUSBAR_BOOT_TEST)
/* order of the running light; one entry may light several LEDs (X201T_LED_A | X201T_LED_B) */
static const uint16_t boot_test_order[] = {
    X201T_LED_WIFI,  X201T_LED_BLUETOOTH, X201T_LED_WWAN,      X201T_LED_NUM,
    X201T_LED_CAPS,  X201T_LED_DISK,      X201T_LED_POWER,     X201T_LED_BAT_GREEN,
    X201T_LED_BAT_ORANGE, X201T_LED_AC,   X201T_LED_SLEEP,
};
static size_t boot_test_step;

static void boot_test_cb(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(boot_test_work, boot_test_cb);

static void boot_test_cb(struct k_work *work) {
    if (boot_test_step < ARRAY_SIZE(boot_test_order)) {
        x201t_statusbar_set_leds(boot_test_order[boot_test_step++]);
        k_work_schedule(&boot_test_work, K_MSEC(CONFIG_X201T_STATUSBAR_BOOT_TEST_STEP_MS));
        return;
    }
    atomic_set(&boot_test_running, 0);
    apply_now();
}

/* the panel answered for the first time since power-up: its LEDs can be driven now */
void x201t_statusbar_panel_online(void) { k_work_schedule(&boot_test_work, K_NO_WAIT); }
#else
void x201t_statusbar_panel_online(void) {}
#endif

/* ------------------------------------------------------------------ events */

static int statusbar_indicators_listener(const zmk_event_t *eh) {
    const struct zmk_hid_indicators_changed *ev = as_zmk_hid_indicators_changed(eh);
    if (ev) {
        atomic_set(&indicators, ev->indicators);
        statusbar_apply();
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(x201t_statusbar, statusbar_indicators_listener);
ZMK_SUBSCRIPTION(x201t_statusbar, zmk_hid_indicators_changed);

static int statusbar_usb_listener(const zmk_event_t *eh) {
    const enum usb_dc_status_code status = zmk_usb_get_status();
    const bool now = status == USB_DC_SUSPEND;

    switch (status) {
    case USB_DC_CONFIGURED: /* new enumeration: host rebooted or adapter replugged */
    case USB_DC_DISCONNECTED:
        atomic_set(&host_managed, 0);
        break;
    case USB_DC_RESUME: /* awake again: do not wait for the PC to clear its sleep LED */
        if (atomic_get(&host_managed)) {
            atomic_and(&host_bits, ~X201T_HOST_SLEEP);
            atomic_or(&host_bits, X201T_HOST_POWER);
        }
        break;
    default:
        break;
    }

    if (now != (bool)atomic_get(&suspended)) {
        atomic_set(&suspended, now);
        x201t_statusbar_panel_sleep(now); /* no button polling while the host sleeps */
    }
    statusbar_apply();
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(x201t_statusbar_usb, statusbar_usb_listener);
ZMK_SUBSCRIPTION(x201t_statusbar_usb, zmk_usb_conn_state_changed);

static int statusbar_init(void) {
    statusbar_apply(); /* with the boot test: shown after the running light */
    return 0;
}

SYS_INIT(statusbar_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
