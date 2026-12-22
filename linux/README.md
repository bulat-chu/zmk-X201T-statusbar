# X201 Tablet status bar: LEDs driven by the PC (Linux)

For keyboard firmware with this module and `CONFIG_X201T_STATUSBAR_HOST_LEDS=y` (the default; see
the main README). The panel shows by itself
Caps Lock and Num Lock (keyboard LEDs of the host). Everything else comes from this PC:

| Panel LED | Kernel LED (`/sys/class/leds/…`) | Set by |
|---|---|---|
| Power | `x201t::power` | the daemon: on while it runs; system-sleep hook: off in sleep |
| Sleep | `x201t::sleep` | system-sleep hook: on in suspend (the firmware makes it blink) |
| AC adapter | `x201t::ac` | the daemon, from `/sys/class/power_supply` |
| Battery orange | `x201t::battery-orange` | the daemon, as on a ThinkPad (below) |
| Battery green | `x201t::battery-green` | the daemon, as on a ThinkPad (below) |
| Drive activity | `x201t::disk` | kernel trigger `disk-activity` if all disks are SATA; else (NVMe) the daemon polls `/sys/block/*/stat` and blinks with a period of 200 ms, `DISK_BLINK_MS` |
| Wi-Fi | `x201t::wifi` | the daemon: off while Wi-Fi is switched off (rfkill); on but not connected: a 100 ms flash every 900 ms (`WIFI_IDLE_ON_MS`, `WIFI_IDLE_PERIOD_MS`); connected: on, blinks on traffic with a period of 250 ms (`WIFI_BLINK_MS`). Link and traffic come from the `netdev` trigger on helper LEDs `x201t-helper::wifi-link` / `wifi-traffic` |
| Bluetooth | `x201t::bluetooth` | kernel trigger `bluetooth-power` (else `rfkillN`, type bluetooth) |
| WWAN | `x201t::wwan` | kernel trigger `rfkillN`, type wwan |

The battery LED (orange / green) works like the battery status LED of a ThinkPad of the X201
generation:

| Battery | LED |
|---|---|
| 20 % or more | green |
| 5..20 % | orange |
| below 5 %, or a battery error (`health`) | orange, blinking fast |
| charging, below 20 % | orange, blinking slowly |
| charging, 20..80 % | green, blinking slowly |
| charging, 80 % or more | green |
| no battery | off |

The limits are `LOW_PCT`, `CRIT_PCT`, `CHARGED_PCT`, the blink periods `BAT_SLOW_BLINK_MS` (2 s)
and `BAT_FAST_BLINK_MS` (0.5 s). Several batteries count as one (their charge together).

How it works: the firmware has its own USB HID interface for the status bar (a vendor-defined
2-byte output report; the keyboard and its LED report are not changed). Linux binds only hidraw to
it, so the desktop, the console and other keyboards never touch these LEDs. The daemon
`x201t-statusbar` creates the LEDs above with `uleds` and sends their state to the adapter
whenever one changes. They are ordinary kernel LEDs: a trigger set on them by hand works too
(`WIFI_TRIGGER` / `DISK_TRIGGER` = `none` first, else the daemon drives them). Timers only for the
battery level (once a minute), the disk statistics with NVMe (every 100 ms; reads kernel
counters, no disk access), the Wi-Fi flashes while not connected and the battery blinking.

Without the daemon (another OS, BIOS, before the service starts) the firmware shows power while
the USB host is awake and sleep while it is suspended; the other PC-driven LEDs stay off.
After a USB reset (reboot, replug) the firmware falls back to that until the daemon sends again.
While the USB host is suspended the firmware shows only the sleep LED (blinking), whatever the PC
sent before, and does not poll the panel buttons. At power-up of the adapter all panel LEDs light
one after the other once (not after resume).

The interface also has a feature report with the protocol version (now 1). The daemon reads it when
it finds the adapter and writes a warning to the journal if the firmware is older or newer.

The drive, Wi-Fi, Bluetooth, WWAN and power LEDs need the patched panel firmware
(`../panel-firmware/`).

## Requirements

- Python 3 (standard library only), systemd.
- The `uleds` kernel module (`CONFIG_LEDS_USER`, in the usual distribution kernels);
  `disk-activity` needs `CONFIG_LEDS_TRIGGER_DISK`, the Wi-Fi LED `ledtrig-netdev`
  (`CONFIG_LEDS_TRIGGER_NETDEV`; the service loads it).

## Install

Run in this folder (`linux/`):

```bash
sudo install -D -m 755 x201t-statusbar /usr/local/lib/x201t-statusbar/x201t-statusbar
sudo install -m 644 x201t-statusbar.service /etc/systemd/system/
sudo install -m 755 x201t-statusbar.sleep /usr/lib/systemd/system-sleep/x201t-statusbar
sudo install -m 644 x201t-statusbar.conf /etc/x201t-statusbar.conf    # optional, all commented out
sudo systemctl daemon-reload
sudo systemctl enable --now x201t-statusbar
```

It starts at boot (before login) and waits for the adapter; replugging is handled.

## Check

```bash
systemctl status x201t-statusbar          # "status bar at /dev/hidrawN"
ls /sys/class/leds | grep x201t
cat /sys/class/leds/x201t::bluetooth/trigger   # selected trigger in [ ]
journalctl -u x201t-statusbar -b          # "disk LED: polling ..." with NVMe
# one LED by hand (DISK_TRIGGER=none in the config and reload first when the daemon polls):
echo none | sudo tee /sys/class/leds/x201t::disk/trigger
echo 1 | sudo tee /sys/class/leds/x201t::disk/brightness    # drive LED on
sudo systemctl reload x201t-statusbar     # back to the configured triggers
```

## Settings

`/etc/x201t-statusbar.conf` (all settings are in `x201t-statusbar.conf`): triggers and blink
times of the drive and radio LEDs (e.g. `WIFI_IDLE_PERIOD_MS=2000`, or `WIFI_TRIGGER=rfkill0`: only
whether the radio is on), battery thresholds, or `POWER_LEDS=off` to drive AC / battery with your
own triggers (`AC-online`, `BAT0-charging`, ...). Apply: `sudo systemctl reload x201t-statusbar`.

## Remove

```bash
sudo systemctl disable --now x201t-statusbar
sudo rm /etc/systemd/system/x201t-statusbar.service /usr/lib/systemd/system-sleep/x201t-statusbar \
        /etc/x201t-statusbar.conf
sudo rm -r /usr/local/lib/x201t-statusbar
```
