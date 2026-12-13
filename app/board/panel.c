/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * Copyright (c) 2026 珠海笙科智能科技有限公司 (M-VAVE).
 * Connect the FM1 control API to the board scanner. */
#include "smk37_hw.h"
#include "fm1_lcd_hw.h"
#include "lcd.inc"

static uint32_t virtual_leds;
static uint16_t button_leds;
/* The data line can glitch high as SPI takes it over. The LEDs count that as a
 * bit, shifting every colour, unless a full reset gap (over 280 us) follows it
 * before the first colour. */
enum { RGB_LEAD = 256, RGB_TAIL = 4 };
static uint8_t rgb_buffer[RGB_LEAD + 16 * 24 + RGB_TAIL] __attribute__((aligned(4)));
static uint32_t rgb_colors[16];
static unsigned rgb_dirty=0xffff;
static const uint8_t rgb_map[16]={0,15,14,13,12,11,10,9,1,2,3,4,5,6,7,8};
/* PH8 is an encoder input on both boards, with no fitted TRS MIDI RX. */
uint8_t fm1_io_trs_midi_enabled(void) {return 0;}
void fm1_controls_init(void) {smk37_scan_init();}
void fm1_controls_read(struct fm1_controls *state)
{
    smk37_scan_read();smk37_controls_snapshot(state);
    state->battery=smk37_battery_adc();
    for(unsigned i=0;i<16;++i) {
        unsigned key=smk37_screen_pad_key(i);
        unsigned on=key<27 && (virtual_leds&(1U<<key));
        smk37_rgb_set(i,smk37_pad_color(i,on));
    }
    smk37_rgb_service();
}
void fm1_led_set(unsigned key,int on)
{
    static const uint8_t physical[14]={4,5,14,8,9,9,13,10,12,3,6,15,16,17};
    if(key<14) {
        if(on)button_leds|=1U<<key;else button_leds&=~(1U<<key);
        /* ENV and LFO share one physical indicator. */
        smk37_led(physical[key],(key==4||key==5)?(button_leds&0x30)!=0:on);
    }
    else if(key<41) {
        unsigned bit=1U<<(key-14);
        if(on)virtual_leds|=bit;else virtual_leds&=~bit;
    }
}
void smk37_rgb_set(unsigned id,unsigned rgb)
{
    if(rgb_colors[id]!=rgb){rgb_colors[id]=rgb;rgb_dirty|=1U<<id;}
}
void smk37_rgb_service(void)
{
    if(!rgb_dirty || fm1_screen_pending())return;
    static const uint32_t nibble[16]={
        0xc0c0c0c0,0xf0c0c0c0,0xc0f0c0c0,0xf0f0c0c0,
        0xc0c0f0c0,0xf0c0f0c0,0xc0f0f0c0,0xf0f0f0c0,
        0xc0c0c0f0,0xf0c0c0f0,0xc0f0c0f0,0xf0f0c0f0,
        0xc0c0f0f0,0xf0c0f0f0,0xc0f0f0f0,0xf0f0f0f0};
    for(unsigned i=0;i<16;++i) {
        if(!(rgb_dirty&(1U<<i)))continue;
        unsigned rgb=rgb_colors[i],grb=((rgb&0xff00)<<8)|((rgb>>8)&0xff00)|(rgb&255);
        for(unsigned n=0;n<6;++n) {
            uint32_t word=nibble[(grb>>(20-4*n))&15];
            memcpy(rgb_buffer+RGB_LEAD+24*rgb_map[i]+4*n,&word,4);
        }
    }
    /* One task owns SPI1: finish LCD, keep CS high during RGB DMA, restore. */
    fm1_lcd_deselect();JL_IOMAP->CON1|=BIT(4);JL_SPI1->BAUD=8;
    JL_SPI1->CON|=BIT(14);fm1_device_fence();
    JL_SPI1->ADR=(uint32_t)(uintptr_t)rgb_buffer;JL_SPI1->CNT=sizeof rgb_buffer;
    uint32_t errors=fm1_lcd_timeouts;fm1_lcd_wait();
    JL_IOMAP->CON1&=~BIT(4);JL_SPI1->BAUD=4;
    if(errors==fm1_lcd_timeouts)rgb_dirty=0;
}
