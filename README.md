# zmk-X201T-statusbar

ZMK module for the bezel status bar panel of the ThinkPad X201 Tablet: its four buttons and
eleven LEDs on a ZMK keyboard, with the LEDs the PC knows about (power, sleep, AC, battery,
drive, Wi-Fi, Bluetooth, WWAN) driven by a small Linux daemon.

- `src/`, `include/`, `dts/`, `Kconfig`: the ZMK module
- [`linux/`](linux/README.md): the daemon `x201t-statusbar`, systemd service, sleep hook
- [`panel-firmware/`](panel-firmware/README.md): patch for the panel ATmega48 (five more LEDs)

## Hardware

The panel has an ATmega48 (1 MHz) as I2C slave 0x10. It is read with software I2C at about
40 kHz on two GPIOs of the keyboard MCU (panel PC4 = SDA, PC5 = SCL), so any two pins work.
Power the panel from 3.3 V; 4.7 kOhm pull-ups to 3.3 V on SDA and SCL are recommended. The INT
line of the panel is not used.

Registers: 0x81 = LEDs PB0..PB5 (0 = on), 0x84 = the five extra LEDs (patched firmware,
1 = on), 0x49 / 0x4A = raw PINC / PIND (buttons, 0 = pressed).

## Solder an additional wiring for "DISK WWAN POWER BLUETOOTH WIFI" LEDs


| Pin | On the panel board | LED |
|---|---|---|
| PD2 | TP11 | DISK |
| PD4 | TP7 | WWAN |
| PD5 | TP8 | POWER |
| PD6 | pin 10 of the ATmega | BLUETOOTH |
| PD7 | TP9 |  WIFI |


<img width="360" src="https://github.com/user-attachments/assets/5dcda767-59aa-433f-b2b8-a73c5554c56a" />

<img width="360" src="https://github.com/user-attachments/assets/3e2dede9-74af-48da-881b-fa30f48bb090" />

<img width="360" src="https://github.com/user-attachments/assets/2c7d5dfd-b827-443e-bab5-1ebb38b0b026" />

<img width="360" src="https://github.com/user-attachments/assets/17899445-90f4-4977-9de8-a33cc368ab74" />

Cut this (red) bridge between PD6 and PD7 (between blue pins)

<img width="360" src="https://github.com/user-attachments/assets/b94f0434-4539-4f14-bac4-4763a2e2055f" />

<img width="360" src="https://github.com/user-attachments/assets/7d9923bc-a9bf-497e-ba73-2988505e2bc5" />




## Firmware

What it does:

- Buttons: a kscan device with one row; column i = panel input `inputs[i]` (default: tablet
  menu PD0, lock PD1, rotate PD3, undo arrow PC0). Put it into a `zmk,kscan-composite` row.
- Caps Lock and Num Lock follow the keyboard LEDs of the host.
- Own USB HID interface (`CONFIG_X201T_STATUSBAR_HOST_LEDS`): a vendor-defined 2-byte output
  report with the LEDs the PC drives (`X201T_HOST_*` in `include/x201t_statusbar.h`) and a feature
  report with the protocol version (1). The ZMK keyboard and its LED report are not changed;
  Linux binds only hidraw to it. Until the PC sends (and after every USB reset) power is on while
  the host is awake and sleep while it is suspended.
- While the host sleeps the panel is not polled (its buttons do not wake the host) and only the
  sleep LED is lit, blinking 2 s on / 2 s off.
- At power-up, as soon as the panel answers, every LED lights alone once, one after the other.

### Use it

`config/west.yml` of your ZMK config:

```yaml
  remotes:
    - name: bulat-chu
      url-base: https://github.com/bulat-chu
  projects:
    - name: zmk-X201T-statusbar
      remote: bulat-chu
      revision: main
```

(or `-DZMK_EXTRA_MODULES=/path/to/zmk-X201T-statusbar` for a local build). Needs ZMK with the
legacy USB device stack and `CONFIG_ZMK_USB_HID_INIT_PRIORITY` (current ZMK).

Devicetree (shield overlay):

```dts
/ {
    kscan_panel: kscan_panel {
        compatible = "zmk,kscan-x201t-panel";
        sda-gpios = <&gpio0 4 (GPIO_ACTIVE_HIGH | GPIO_PULL_UP)>;
        scl-gpios = <&gpio0 5 (GPIO_ACTIVE_HIGH | GPIO_PULL_UP)>;
        inputs = <0 1 3 8>;           /* menu, lock, rotate, undo arrow */
    };
};

&kscan_composite {
    rows = <...>;                     /* one more */
    panel {
        kscan = <&kscan_panel>;
        row-offset = <...>;           /* the new row */
    };
};
```

The node switches the module on (`CONFIG_X201T_STATUSBAR`). The own HID interface needs one more
USB HID device: raise `CONFIG_USB_HID_DEVICE_COUNT` by one and, if `HID_1` is taken (a touchpad
module, say), set `CONFIG_X201T_STATUSBAR_HID_DEVICE="HID_2"`. Then add the four keys of the new
row to the keymap.

Options (`.conf`):

| Option | Default | |
|---|---|---|
| `CONFIG_X201T_STATUSBAR_HOST_LEDS` | y | own HID interface for the PC-driven LEDs |
| `CONFIG_X201T_STATUSBAR_HID_DEVICE` | "HID_1" | USB HID device of that interface |
| `CONFIG_X201T_STATUSBAR_POWER_LEDS_IN_SLEEP` | n | keep AC / battery lit while the host sleeps |
| `CONFIG_X201T_STATUSBAR_SLEEP_BLINK` | y | sleep LED blinks (n: steady) |
| `CONFIG_X201T_STATUSBAR_SLEEP_BLINK_PERIOD_MS` / `_ON_MS` | 4000 / 2000 | blink period and on time |
| `CONFIG_X201T_STATUSBAR_BOOT_TEST` | y | running light at power-up |
| `CONFIG_X201T_STATUSBAR_BOOT_TEST_STEP_MS` | 120 | time per LED |

The order of the running light is `boot_test_order[]` in `src/statusbar.c`.

## How to change keymap

To change the keymap see this file `~/zmk-workspace/zmk-thinkpad-keyboard-rp2350b/config/boards/shields/thinkpad_keyboard_statusbar/thinkpad_keyboard_statusbar.keymap`

## Linux

See [`linux/README.md`](linux/README.md): the daemon creates kernel LEDs `x201t::*` with uleds
and sends them to the HID interface. Drive (SATA trigger or NVMe statistics), Wi-Fi (off /
flashing while not connected / on / blinking on traffic), Bluetooth, WWAN, AC, battery (green /
orange, steady or blinking as the battery LED of a ThinkPad), power, and sleep through a
system-sleep hook.

## License

GPL-3.0, see `LICENSE`.
