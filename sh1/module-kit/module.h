/*
 * The module kit: a module for the card firmware's module slot, in C. A module defines
 * module_main(), which module.s calls once per pass of a job on a stack of the module's own, and
 * includes module.mk in its Makefile. This header gives it the card firmware's services and the
 * SH-1's 16-bit multiplies.
 *
 * module_main(pass, argument, result): pass counts from 0 at the job's start, argument is the
 * job's, and *result is published at the job's end. It returns MODULE_AGAIN to be called again,
 * MODULE_DONE or MODULE_FAILED. Each call is one bounded step: a stop, a cancel and the CD block's
 * other tasks wait for it, and the firmware's guard ends a job whose module runs on in its own code
 * for about 250 ms in one call, with reason 10.
 *
 * The SH-1 for a C programmer:
 * - Build with module.mk's flags. r14 belongs to the CD block's kernel, so -ffixed-r14, and no
 *   libgcc, whose 64-bit and float routines use r14: a link error names any call to it.
 * - GCC makes every 16 x 16 product a call to libgcc's __mulsi3 for the SH-1. muls16() and mulu16()
 *   are the instructions themselves. There is no 32 x 32 multiply and no divide.
 * - Arithmetic right shifts by a constant call libgcc too: shift unsigned values instead.
 *
 * Sectors. A job's bulk input and output are sectors in the CD buffer, which the host puts and
 * gets through the data port: module_slot_at() and module_sector_data() find the input's data,
 * module_take(), module_file() and module_give_back() make the output. The slots are the buffer's
 * 2352-byte places, numbered from 0. A sector put by 64 is mode 0, its 2048 bytes of data at +24.
 */

#ifndef MODULE_H
#define MODULE_H

#include <stdint.h>

#define MODULE_AGAIN 0
#define MODULE_DONE 1
#define MODULE_FAILED 2

uint32_t module_main(uint32_t pass, uint32_t argument, uint32_t *result);

/* The services by number, their addresses once the load has bound the import table. Each takes
 * up to three arguments and keeps r8..r14. */
extern uint32_t (*const module_services[12])(uint32_t, uint32_t, uint32_t);

/* 1: the slot at position in partition, or -1. */
static inline int32_t
module_slot_at(uint8_t partition, uint16_t position)
{
        return (int32_t)module_services[0](partition, position, 0);
}

/* 2: the slot's data by its mode, or NULL for a mode 2 form 2 sector, which has none. */
static inline uint8_t *
module_sector_data(uint8_t slot)
{
        return (uint8_t *)module_services[1](slot, 0, 0);
}

/* 3: a free slot, a mode 0 sector with its data at +24, or -1 with the buffer full. */
static inline int32_t
module_take(void)
{
        return (int32_t)module_services[2](0, 0, 0);
}

/* 4: the slot from module_take() filed through filter. 0 with the slot given back when the job is
 * no longer its own, stopped or cancelled: return then. */
static inline uint32_t
module_file(uint8_t slot, uint8_t filter)
{
        return module_services[3](slot, filter, 0);
}

/* 5: the slot from module_take() back in the pool. */
static inline void
module_give_back(uint8_t slot)
{
        (void)module_services[4](slot, 0, 0);
}

/* 6: count sectors from position deleted from partition, as 62 does. */
static inline void
module_delete(uint8_t partition, uint16_t position, uint16_t count)
{
        (void)module_services[5](partition, position, count);
}

/* 7: the CRC-32 of bytes at data, on from crc, 0 to start, as zlib's crc32() gives it. */
static inline uint32_t
module_crc(const void *data, uint32_t bytes, uint32_t crc)
{
        return module_services[6]((uint32_t)data, bytes, crc);
}

/* 8: the CD block's clock, 2.5 MHz, 32 bits. */
static inline uint32_t
module_tick(void)
{
        return module_services[7](0, 0, 0);
}

/* 9: bytes from source to destination by the DMA controller, in words: all three even, up to 128
 * KB, not overlapping. 0 when refused. */
static inline uint32_t
module_copy(void *destination, const void *source, uint32_t bytes)
{
        return module_services[8]((uint32_t)destination, (uint32_t)source, bytes);
}

/* 10: the drive plays count sectors from frame address fad, as 10 does, into the filter the host
 * connected the drive to with 30. The sectors come after the pass ends. 0 when the drive still had
 * a request of the host's waiting. */
static inline uint32_t
module_play(uint32_t fad, uint16_t count)
{
        return module_services[9](fad, count, 0);
}

/* 11: value in the job's result word, which the host's AC reads while the job runs, and MPED raised,
 * so the host hears of it before the job ends: how far it has come, or which output sectors are
 * ready. The value the job ends with replaces it. 0 when the job is no longer its own: stopped,
 * cancelled or cleared by an activation. */
static inline uint32_t
module_notify(uint32_t value)
{
        return module_services[10](value, 0, 0);
}

/* 12: once this pass returns MODULE_AGAIN, the next comes only when partition holds count sectors,
 * or a cancel or a stop comes. Task 9 sleeps meanwhile, the count checked every 2 ms, in place
 * of the module called again and again to look. The count is the partition's own, up to 200, read
 * without the sector lock. 0 for a partition past 23. */
static inline uint32_t
module_wait(uint8_t partition, uint8_t count)
{
        return module_services[11](partition, count, 0);
}

#if defined(__sh__)
/* muls.w and mulu.w: the 32-bit product of the registers' low 16 bits. */
static inline int32_t
muls16(int32_t a, int32_t b)
{
        int32_t r;

        __asm__ ("muls.w %1,%2\n\tsts macl,%0" : "=r" (r) : "r" (a), "r" (b) : "macl");
        return r;
}

static inline uint32_t
mulu16(uint32_t a, uint32_t b)
{
        uint32_t r;

        __asm__ ("mulu.w %1,%2\n\tsts macl,%0" : "=r" (r) : "r" (a), "r" (b) : "macl");
        return r;
}
#else
/* The same in C, for a host build of a module's arithmetic */
static inline int32_t
muls16(int32_t a, int32_t b)
{
        return (int32_t)(int16_t)a * (int16_t)b;
}

static inline uint32_t
mulu16(uint32_t a, uint32_t b)
{
        return (uint32_t)(uint16_t)a * (uint16_t)b;
}
#endif

#endif /* MODULE_H */
