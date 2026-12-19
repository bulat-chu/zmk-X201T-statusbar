; X201T panel: 5 extra LED outputs on PD2, PD4, PD5, PD6, PD7.
; Called from 0x99E instead of "in r23,PIND; sts 0x014A,r23" (main loop).
; Register 0x84 (RAM 0x184): bit = 1 -> LED on. Default after reset 0 = all off.
; Polarity of the wiring: PD2/PD4/PD5/PD7 light at LOW, PD6 at HIGH -> XOR 0xB4.
; Only r18, r22, r23 are used (the TWI ISR saves r18 in r10 and r23 in r7).
        .equ OUTS, 0xF4         ; PD2, PD4..PD7
        .equ INV,  0xB4         ; active-low outputs
        .text
ext:    lds  r23, 0x0184
        andi r23, OUTS
        ldi  r22, INV
        eor  r23, r22
        ori  r23, 0x0B          ; PD0, PD1, PD3 (buttons): keep pull-ups
        in   r18, 0x0B
        cp   r18, r23
        breq .+2
        out  0x0B, r23          ; PORTD, only when changed
        ldi  r22, OUTS
        in   r18, 0x0A
        cp   r18, r22
        breq .+2
        out  0x0A, r22          ; DDRD (first pass after reset)
        in   r23, 0x09          ; PIND
        ori  r23, OUTS          ; outputs read as 1: no button events
        sts  0x014A, r23
        ret
