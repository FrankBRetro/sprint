/*
 * vectest.c - does the system survive a program that takes the interrupts and dies?
 *
 * SpriNT ("Sprint is Not TOS") - Copyright (C) 2026 Francis C Bullen
 * GNU GPL v2 or later
 *
 * It hooks the clock (200 Hz), the VBL, the keyboard, Timer B and etv_timer, never
 * tells the MFP that they are done, and then writes to address 0 in user mode.
 * After that the desktop has to work as before.
 */
#include <osbind.h>

extern void ack_never(void);
__asm__("_ack_never:\n\taddq.l #1,_count\n\trte\n");
extern void tick(void);
__asm__("_tick:\n\taddq.l #1,_count\n\trts\n");
volatile long count __asm__("_count") __attribute__((used));

static long hook(void)
{
    *(volatile long *)0x114 = (long)ack_never;
    *(volatile long *)0x70 = (long)ack_never;
    *(volatile long *)0x118 = (long)ack_never;
    *(volatile long *)0x120 = (long)ack_never;
    *(volatile long *)0x400 = (long)tick;
    *(volatile unsigned char *)0xfffffa1bL = 0;
    *(volatile unsigned char *)0xfffffa21L = 1;
    *(volatile unsigned char *)0xfffffa07L |= 1;
    *(volatile unsigned char *)0xfffffa13L |= 1;
    *(volatile unsigned char *)0xfffffa1bL = 7;
    return 0;
}

int main(void)
{
    long i;

    Supexec(hook);
    for (i = 0; i < 3000000 && count < 3; i++)
        ;
    *(volatile long *)0 = 1;
    return 0;
}
