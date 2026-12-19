#include <stdio.h>
#include <stdlib.h>
#include <simavr/sim_avr.h>
#include <simavr/avr_ioport.h>
static avr_t *a;
static void run(long cyc){ long end=a->cycle+cyc; while(a->cycle<end){int s=avr_run(a); if(s==cpu_Done||s==cpu_Crashed){printf("CPU state %d\n",s);exit(1);}}}
static void show(const char*t){printf("%-22s DDRD=%02x PORTD=%02x r14A=%02x\n",t,a->data[0x2A],a->data[0x2B],a->data[0x14A]);}
int main(int c,char**v){
  a=avr_make_mcu_by_name("atmega48"); avr_init(a); a->frequency=1000000;
  FILE*f=fopen(v[1],"rb"); int n=fread(a->flash,1,4096,f); fclose(f); for(int i=n;i<4096;i++)a->flash[i]=0xff;
  for(int p=0;p<8;p++){avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_IOPORT_GETIRQ('D'),p),1); if(p<6)avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_IOPORT_GETIRQ('C'),p),1);}
  run(300000); printf("reg22=%02x chk=%02x\n",a->data[0x122],a->data[0x106]);
  show("after reset (all off)");
  a->data[0x184]=0xF4; run(50000); show("0x84=F4 (all on)");
  a->data[0x184]=0x04; run(50000); show("0x84=04 (PD2 on)");
  a->data[0x184]=0x40; run(50000); show("0x84=40 (PD6 on)");
  avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_IOPORT_GETIRQ('D'),3),0); run(50000); show("PD3 pressed");
  avr_raise_irq(avr_io_getirq(a,AVR_IOCTL_IOPORT_GETIRQ('D'),7),0); run(50000); show("PD7 pulled low ext.");
  return 0;}
