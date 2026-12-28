/**
 * Strictly-aligned overrides for picolibc's RISC-V machine string routines.
 *
 * Debian/Ubuntu's prebuilt picolibc-riscv64-unknown-elf (rv32imac/ilp32/libc.a)
 * is compiled with GCC's default __riscv_misaligned_slow rather than -mstrict-align
 * (__riscv_misaligned_avoid). Its RISC-V assembly/C overrides for strcmp, strcpy,
 * and stpcpy issue unaligned 32-bit lw/sw on their very first memory access without
 * checking pointer alignment.
 *
 * The CH32V307's QingKe V4F core does NOT support unaligned word/halfword loads or
 * stores: any unaligned lw/sw immediately raises a Load/Store Address Misaligned
 * exception (HardFault_Handler -> infinite loop). For example, SfpInfo.part sits at
 * struct offset 29 (mod 4 == 1), so known_copper(info->part) -> strcmp() hard-faulted
 * on every module whose EEPROM did not short-circuit on the 1000BASE-T bit (all 10G
 * copper and optical SFP+ modules).
 *
 * Linking these byte-wise, strictly-aligned implementations ahead of libc.a prevents
 * picolibc's unaligned strcmp.S.o, strcpy.c.o, and stpcpy.c.o from being pulled in.
 */
#include <stddef.h>
#include <stdint.h>

int strcmp(const char* a, const char* b) {
    const unsigned char* s1 = (const unsigned char*)a;
    const unsigned char* s2 = (const unsigned char*)b;
    while(*s1 && *s1 == *s2) {
        s1++;
        s2++;
    }
    return (int)*s1 - (int)*s2;
}

char* strcpy(char* dst, const char* src) {
    char* out = dst;
    while((*dst++ = *src++) != '\0') {
    }
    return out;
}

char* stpcpy(char* dst, const char* src) {
    while((*dst = *src) != '\0') {
        dst++;
        src++;
    }
    return dst;
}
