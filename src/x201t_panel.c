/*
 * ThinkPad X201 Tablet bezel panel as a ZMK kscan device.
 *
 * The panel has an ATmega48 (I2C slave, address 0x10) that reads the buttons and drives six
 * LEDs, eleven with the patched panel firmware (x201t_panel_leds.hex). It runs at 1 MHz, so
 * its TWI slave only works reliably below ~60 kHz; the hardware I2C of the RP2350 is not used,
 * the bus is driven in software at ~40 kHz by a low-priority thread that owns it:
 *   - every poll-period-ms: two bytes read from register 0x49 = raw PINC & 0x0F, raw PIND
 *     (the panel firmware auto-increments once, so 0x49 then 0x4A);
 *   - while the host sleeps (x201t_statusbar_panel_sleep()) the buttons are not read at all:
 *     the thread only wakes up to write a changed LED state (the blinking sleep LED);
 *   - the LED registers are written on change and, while awake, once a second:
 *     0x81 (bit = PB pin, 0 = LED on) and 0x84 (bit = PD pin 2, 4..7, 1 = LED on; the original
 *     panel firmware only stores 0x84 in RAM, so writing it is harmless there).
 * The panel's own event queue and INT line are not used.
 */

#define DT_DRV_COMPAT zmk_kscan_x201t_panel

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/kscan.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#include <x201t_statusbar.h>

LOG_MODULE_REGISTER(x201t_panel, CONFIG_KSCAN_LOG_LEVEL);

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) <= 1, "only one X201T panel is supported");

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

#define INST DT_DRV_INST(0)
#define PANEL_ADDR DT_PROP(INST, address)
#define HALF_US DT_PROP(INST, half_period_us)
#define POLL_MS DT_PROP(INST, poll_period_ms)
#define NCOLS DT_PROP_LEN(INST, inputs)

#define REG_PINC 0x49 /* followed by 0x4A = PIND */
#define REG_LEDS 0x81     /* PB0..PB5, 0 = on */
#define REG_LEDS_EXT 0x84 /* PD2, PD4..PD7, 1 = on (patched panel firmware) */

#define SCL_STRETCH_US 2000 /* the ATmega holds SCL low while its TWI interrupt runs */

BUILD_ASSERT(NCOLS <= 12, "at most 12 panel inputs");

static const struct gpio_dt_spec sda = GPIO_DT_SPEC_GET(INST, sda_gpios);
static const struct gpio_dt_spec scl = GPIO_DT_SPEC_GET(INST, scl_gpios);
static const uint8_t inputs[] = DT_PROP(INST, inputs);

static const struct device *self;
static kscan_callback_t callback;
static atomic_t enabled;
static atomic_t leds_lit; /* X201T_LED_* */
static atomic_t sleeping;
static K_SEM_DEFINE(wake, 0, 1);

void x201t_statusbar_set_leds(uint16_t lit) {
    if ((uint16_t)atomic_set(&leds_lit, lit) != lit) {
        k_sem_give(&wake);
    }
}

void x201t_statusbar_panel_sleep(bool sleep) {
    atomic_set(&sleeping, sleep);
    k_sem_give(&wake);
}

static inline uint8_t reg_leds_of(uint16_t lit) { return 0xC0 | (~lit & 0x3F); }
static inline uint8_t reg_leds_ext_of(uint16_t lit) { return (lit >> 8) & 0xF4; }

/* ------------------------------------------------------------ software I2C */

static inline void dly(void) { k_busy_wait(HALF_US); }
static inline void sda_set(int v) { gpio_pin_set_raw(sda.port, sda.pin, v); }
static inline int sda_get(void) { return gpio_pin_get_raw(sda.port, sda.pin); }
static inline void scl_low(void) { gpio_pin_set_raw(scl.port, scl.pin, 0); }

static int scl_high(void) {
    gpio_pin_set_raw(scl.port, scl.pin, 1);
    for (int i = 0; i < SCL_STRETCH_US; i++) {
        if (gpio_pin_get_raw(scl.port, scl.pin)) {
            return 0;
        }
        k_busy_wait(1);
    }
    return -ETIMEDOUT;
}

static int i2c_start(void) {
    sda_set(1);
    dly();
    int err = scl_high();
    dly();
    sda_set(0);
    dly();
    scl_low();
    dly();
    return err;
}

static int i2c_restart(void) {
    sda_set(1);
    dly();
    return i2c_start();
}

static void i2c_stop(void) {
    sda_set(0);
    dly();
    scl_high();
    dly();
    sda_set(1);
    dly();
}

static int i2c_write_byte(uint8_t b) {
    int err = 0;

    for (int i = 7; i >= 0 && !err; i--) {
        sda_set((b >> i) & 1);
        dly();
        err = scl_high();
        dly();
        scl_low();
    }
    sda_set(1);
    dly();
    err = err ?: scl_high();
    const bool ack = !sda_get();
    dly();
    scl_low();
    return err ?: (ack ? 0 : -EIO);
}

static int i2c_read_byte(uint8_t *out, bool ack) {
    uint8_t v = 0;
    int err = 0;

    sda_set(1);
    for (int i = 0; i < 8 && !err; i++) {
        dly();
        err = scl_high();
        v = (v << 1) | (sda_get() ? 1 : 0);
        dly();
        scl_low();
    }
    sda_set(ack ? 0 : 1);
    dly();
    err = err ?: scl_high();
    dly();
    scl_low();
    sda_set(1);
    *out = v;
    return err;
}

/* SDA held low by a slave that lost a clock: clock it out */
static void i2c_recover(void) {
    for (int i = 0; i < 9 && !sda_get(); i++) {
        scl_low();
        dly();
        scl_high();
        dly();
    }
    i2c_stop();
}

static int panel_write(uint8_t reg, uint8_t val) {
    int err = i2c_start();
    err = err ?: i2c_write_byte(PANEL_ADDR << 1);
    err = err ?: i2c_write_byte(reg);
    err = err ?: i2c_write_byte(val);
    i2c_stop();
    if (err) {
        i2c_recover();
    }
    return err;
}

static int panel_read2(uint8_t reg, uint8_t *buf) {
    int err = i2c_start();
    err = err ?: i2c_write_byte(PANEL_ADDR << 1);
    err = err ?: i2c_write_byte(reg);
    err = err ?: i2c_restart();
    err = err ?: i2c_write_byte((PANEL_ADDR << 1) | 1);
    err = err ?: i2c_read_byte(&buf[0], true);
    err = err ?: i2c_read_byte(&buf[1], false);
    i2c_stop();
    if (err) {
        i2c_recover();
    }
    return err;
}

/* ------------------------------------------------------------------ thread */

static void panel_thread(void *p1, void *p2, void *p3) {
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    uint16_t stable = 0, last = 0;
    int written = -1, written_ext = -1;
    int64_t next_refresh = 0;
    bool online = true, answered = false, was_sleeping = false;

    while (true) {
        const bool sleep = atomic_get(&sleeping);
        /* awake: poll period (LED changes are written at once); asleep: only LED changes */
        k_sem_take(&wake, sleep ? K_FOREVER : K_MSEC(POLL_MS));
        if (atomic_get(&sleeping) != sleep) {
            continue; /* state changed while waiting: start over with the new one */
        }
        if (was_sleeping && !sleep) {
            next_refresh = 0; /* just woke up: write everything again */
        }
        was_sleeping = sleep;

        const uint16_t lit = (uint16_t)atomic_get(&leds_lit);
        const uint8_t want = reg_leds_of(lit), want_ext = reg_leds_ext_of(lit);
        const int64_t now = k_uptime_get();
        const bool refresh = !sleep && now >= next_refresh; /* the panel may have been reset */
        if (refresh) {
            next_refresh = now + 1000;
        }
        /* after a write the ATmega handles a STOP interrupt; until then its TWI does not ACK
         * the address (reads end without one), so every write is followed by a pause */
        if (want != written || refresh) {
            written = panel_write(REG_LEDS, want) ? -1 : want;
            k_msleep(2);
        }
        if (want_ext != written_ext || refresh) {
            written_ext = panel_write(REG_LEDS_EXT, want_ext) ? -1 : want_ext;
            k_msleep(2);
        }
        if (sleep) {
            /* the buttons are not read while the host sleeps: release what is held */
            if (stable && atomic_get(&enabled) && callback) {
                for (int i = 0; i < NCOLS; i++) {
                    if (stable & BIT(i)) {
                        callback(self, 0, i, false);
                    }
                }
            }
            stable = last = 0;
            continue;
        }

        uint8_t b[2];
        if (panel_read2(REG_PINC, b)) {
            if (online) {
                LOG_WRN("X201T panel does not answer (power? SDA/SCL? pull-ups?)");
                online = false;
            }
            written = written_ext = -1;
            continue;
        }
        if (!online) {
            LOG_INF("X201T panel answers again");
            online = true;
        }
        if (!answered) {
            answered = true;
            x201t_statusbar_panel_online();
        }

        /* bit 0..7 = PD0..PD7, bit 8..11 = PC0..PC3; a pressed button reads 0 */
        const uint16_t raw = b[1] | ((uint16_t)(b[0] & 0x0F) << 8);
        uint16_t pressed = 0;
        for (int i = 0; i < NCOLS; i++) {
            if (!((raw >> inputs[i]) & 1)) {
                pressed |= BIT(i);
            }
        }

        if (pressed == last && pressed != stable) {
            const uint16_t changed = pressed ^ stable;
            stable = pressed;
            if (atomic_get(&enabled) && callback) {
                for (int i = 0; i < NCOLS; i++) {
                    if (changed & BIT(i)) {
                        LOG_DBG("panel col %d %s", i, (pressed & BIT(i)) ? "down" : "up");
                        callback(self, 0, i, (pressed & BIT(i)) != 0);
                    }
                }
            }
        }
        last = pressed;
    }
}

K_THREAD_STACK_DEFINE(panel_stack, CONFIG_X201T_STATUSBAR_STACK_SIZE);
static struct k_thread panel_thread_data;

/* -------------------------------------------------------------- kscan API */

static int panel_configure(const struct device *dev, kscan_callback_t cb) {
    callback = cb;
    return 0;
}

static int panel_enable(const struct device *dev) {
    atomic_set(&enabled, 1);
    return 0;
}

static int panel_disable(const struct device *dev) {
    atomic_set(&enabled, 0);
    return 0;
}

static DEVICE_API(kscan, panel_api) = {
    .config = panel_configure,
    .enable_callback = panel_enable,
    .disable_callback = panel_disable,
};

static int panel_init(const struct device *dev) {
    self = dev;

    if (!gpio_is_ready_dt(&sda) || !gpio_is_ready_dt(&scl)) {
        LOG_ERR("X201T panel GPIOs not ready");
        return -ENODEV;
    }
    /* open drain: 1 = released (pull-up), 0 = driven low; input stays enabled for reading */
    int err = gpio_pin_configure_dt(&sda, GPIO_INPUT | GPIO_OUTPUT_HIGH | GPIO_OPEN_DRAIN);
    err = err ?: gpio_pin_configure_dt(&scl, GPIO_INPUT | GPIO_OUTPUT_HIGH | GPIO_OPEN_DRAIN);
    if (err) {
        LOG_ERR("X201T panel GPIO configure failed: %d", err);
        return err;
    }

    k_thread_create(&panel_thread_data, panel_stack, K_THREAD_STACK_SIZEOF(panel_stack),
                    panel_thread, NULL, NULL, NULL,
                    K_PRIO_PREEMPT(CONFIG_X201T_STATUSBAR_THREAD_PRIORITY), 0, K_MSEC(200));
    k_thread_name_set(&panel_thread_data, "x201t_panel");
    return 0;
}

DEVICE_DT_INST_DEFINE(0, panel_init, NULL, NULL, NULL, POST_KERNEL, CONFIG_KSCAN_INIT_PRIORITY,
                      &panel_api);

#else

void x201t_statusbar_set_leds(uint16_t lit) { ARG_UNUSED(lit); }
void x201t_statusbar_panel_sleep(bool sleep) { ARG_UNUSED(sleep); }

#endif
