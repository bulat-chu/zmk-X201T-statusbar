# Panel firmware (ATmega48): five more LED outputs

The original panel firmware drives six LEDs (register 0x81: AC, sleep, battery orange / green,
Caps Lock, Num Lock). The patch makes five free ATmega pins outputs, driven by one more I2C
register **0x84** (bit = 1 = LED on): drive activity, WWAN, power, Bluetooth, Wi-Fi. Without
the patch the module works as well; these five LEDs just stay dark.

| Bit of 0x84 | Pin | On the panel board | Lights at | LED (`X201T_LED_*`) |
|---|---|---|---|---|
| 0x04 | PD2 | TP11 | LOW | DISK |
| 0x10 | PD4 | TP7 | LOW | WWAN |
| 0x20 | PD5 | TP8 | LOW | POWER |
| 0x40 | PD6 | pin 10 of the MLF package | HIGH | BLUETOOTH |
| 0x80 | PD7 | TP9 | LOW | WIFI |

<img width="360" src="https://github.com/user-attachments/assets/5dcda767-59aa-433f-b2b8-a73c5554c56a" />

<img width="360" src="https://github.com/user-attachments/assets/3e2dede9-74af-48da-881b-fa30f48bb090" />

<img width="360" src="https://github.com/user-attachments/assets/2c7d5dfd-b827-443e-bab5-1ebb38b0b026" />

<img width="360" src="https://github.com/user-attachments/assets/17899445-90f4-4977-9de8-a33cc368ab74" />



Wire these pins to the LEDs at the panel connector. The polarity is handled in the firmware
(XOR 0xB4); after reset 0x84 = 0, all five off. Write: `S 20 84 val P`, then wait about 1 ms
(the ATmega does not answer its address until it has handled the STOP). PD2 / PD4..PD7 always
read as 1 in register 0x4A, so they give no button events. Nothing else is changed: buttons,
register 0x81, INT, fuses.

## Firmware
You can just download a `x201t_led_panel_new-firmware` and flash ATmega48V or try to patch it using info below.


## What the patch changes

- 0x99E: `in r23,PIND; sts 0x14A,r23` -> `rcall 0xC68; nop; nop`
- 0xC68..0xC8F: the new routine, [`ext.S`](ext.S); PORTD / DDRD are written only on a change
- 0xC90: XOR fix byte of the firmware checksum (0xAE); the marker "CHKSUK" moves to 0xC92, so the
  new code is covered by the checksum

Tested in simavr ([`sim2.c`](sim2.c)): after reset DDRD = F4, PORTD = BF (all off); with
0x84 = F4 PORTD = 4B (all on, as measured on the hardware); button PD3 is still read. And on the
hardware with the module.

## Make and flash it

The original firmware is not in this repository. Read it from your panel with an ISP
programmer (avrdude, `-p m48`; any STK500 / USBasp / Arduino-as-ISP), keep that file, then:

```bash
avrdude -c <programmer> -P <port> -p m48 -U flash:r:flash.hex:i     # your original, keep it
python3 x201t_panel_patch.py flash.hex                             # -> x201t_panel_leds.hex
avrdude -c <programmer> -P <port> -p m48 -U flash:w:x201t_panel_leds.hex:i
```

The script accepts only the known firmware (3186 bytes, SHA-256 `932e052f…768d7d`) and checks the
result (`76112e83…95fcf1`). Fuses are not touched. Back: flash your `flash.hex`.
