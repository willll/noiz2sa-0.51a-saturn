/*
 * The smoke module: noiz2sa's smoke layer on the CD block's SH-1, a module for the card firmware
 * of Sega-Saturn-CDblock-SH1-Demo, built with its module kit (see Makefile).
 *
 * The layer is SMOKE_W x SMOKE_H, half the playfield's resolution, kept in the module's BSS from
 * job to job. Each job, one per game frame:
 * - reads the master's draw list, one sector in the input partition (layout below), and fills its
 *   boxes into the layer: the frame's fragments;
 * - makes the next layer, out[y][x] = fade(layer[y + dy[y]][x + dx[x]]): the original game's
 *   smokeScreen(), a drift and a colorDfs step, into free sectors of the CD buffer, ROWS_A_SECTOR
 *   whole rows each;
 * - keeps that as the layer, files the sectors through the output filter, deletes the input.
 *
 * The argument: bits 15..8 the input partition, bits 7..0 the output filter. A missing input
 * fails with reason 1, a full buffer with reason 2, an output sector not 4-byte aligned with
 * reason 3, in the result's high byte. A done job's result is its time (module_main()).
 *
 * Speed. The SH-1 has no cache and runs this from the CD block's DRAM, so every instruction and
 * every access costs a DRAM cycle: a table lookup a pixel took 60 cycles a pixel. So the fade is
 * done 4 pixels a longword in registers: this port's colorDfs, a step down its 4-colour ramp and 0
 * from the ramp's first colour, v & 3 ? v - 1 : 0, which the master checks at boot. dx is the
 * same for each 4 columns, a loop for each run of one dx carries the neighbour word over, zero
 * words skip the fade, and rows whose source row is empty are only cleared.
 */

#include <module.h>

#define SMOKE_W 80
#define SMOKE_H 120
#define SECTOR 2048
#define ROW_WORDS (SMOKE_W / 4)
#define ROWS_A_SECTOR (SECTOR / SMOKE_W)  /* 25, 2000 bytes of the 2048 */
#define OUT_SECTORS ((SMOKE_H + ROWS_A_SECTOR - 1) / ROWS_A_SECTOR)

/* The draw list sector, as the master writes it (src/sh1_smoke.cpp) */
#define IN_DX 0                           /* SMOKE_W int8, the column drift, -1 to 1 */
#define IN_DY (IN_DX + SMOKE_W)           /* SMOKE_H int8, the row drift */
#define IN_COUNT (IN_DY + SMOKE_H)        /* uint16, the boxes */
#define IN_BOXES (IN_COUNT + 4)           /* x, y, w, h, colour: 5 bytes each, clipped */
#define BOX_BYTES 5
#define BOX_MAX ((SECTOR - IN_BOXES) / BOX_BYTES)

/* Passes after the first: the rows each one makes, so the CD block's tasks run between them */
#define ROWS_A_PASS 25

static uint32_t layer[SMOKE_H * ROW_WORDS];
static uint8_t live[SMOKE_H];             /* the layer's rows holding any smoke */
static uint8_t next_live[SMOKE_H];
static uint8_t runs;                      /* the row's runs of one dx, from the input */
static uint8_t run_end[ROW_WORDS];
static int8_t run_dx[ROW_WORDS];
static uint32_t *out[OUT_SECTORS];
static uint8_t out_slot[OUT_SECTORS];
static const uint8_t *in;
static uint32_t row;
static uint32_t job_start;
static uint32_t busy;                     /* ticks spent inside passes */

static uint32_t
failed(uint32_t *result, uint32_t reason, uint32_t taken)
{
        for (uint32_t i = 0; i < taken; i++) {
                module_give_back(out_slot[i]);
        }
        *result = reason << 24;
        return MODULE_FAILED;
}

/* y * ROW_WORDS without __mulsi3 */
static inline uint32_t
row_words(uint32_t y)
{
        return (y << 4) + (y << 2);
}

/* Pass 0: the input found, its boxes filled into the layer, the runs found, the output taken */
static uint32_t
start(uint8_t input, uint32_t *result)
{
        const int32_t slot = module_slot_at(input, 0);

        in = (slot < 0) ? 0 : module_sector_data((uint8_t)slot);
        if (in == 0) {
                return failed(result, 1, 0);
        }

        uint32_t count = ((uint32_t)in[IN_COUNT] << 8) | in[IN_COUNT + 1];

        if (count > BOX_MAX) {
                count = BOX_MAX;
        }
        for (const uint8_t *b = in + IN_BOXES; count > 0; count--, b += BOX_BYTES) {
                uint8_t *p = (uint8_t *)(layer + row_words(b[1])) + b[0];
                const uint8_t colour = b[4];

                for (uint32_t h = 0; h < b[3]; h++, p += SMOKE_W) {
                        live[b[1] + h] = 1;
                        for (uint32_t w = 0; w < b[2]; w++) {
                                p[w] = colour;
                        }
                }
        }

        runs = 0;
        for (uint32_t i = 0; i < ROW_WORDS; i++) {
                const int8_t dx = (int8_t)in[IN_DX + 4 * i];

                if ((runs == 0) || (dx != run_dx[runs - 1])) {
                        run_dx[runs++] = dx;
                }
                run_end[runs - 1] = (uint8_t)(i + 1);
        }

        for (uint32_t i = 0; i < OUT_SECTORS; i++) {
                const int32_t taken = module_take();

                if (taken < 0) {
                        return failed(result, 2, i);
                }
                out_slot[i] = (uint8_t)taken;
                out[i] = (uint32_t *)module_sector_data((uint8_t)taken);
                if (((uint32_t)out[i] & 3) != 0) {
                        return failed(result, 3, i + 1);
                }
        }
        row = 0;
        return MODULE_AGAIN;
}

/* One colorDfs step on each byte: 1 where v & 3, a mask of 0xff there, then v - 1 or 0 */
static inline uint32_t
fade(uint32_t w)
{
        const uint32_t nz = (w | (w >> 1)) & 0x01010101UL;
        uint32_t mask = nz | (nz << 1);

        mask |= mask << 2;
        mask |= mask << 4;
        return (w - nz) & mask;
}

/* A row from src, drifted and faded, into dst. Past the row's ends the drift reads 0, as the
 * original's smokeBuf did. True when any of it is smoke. */
static uint32_t
make_row(uint32_t *dst, const uint32_t *src)
{
        uint32_t any = 0;
        uint32_t i = 0;

        for (uint32_t r = 0; r < runs; r++) {
                const uint32_t end = run_end[r];

                if (run_dx[r] == 0) {
                        for (; i < end; i++) {
                                const uint32_t w = src[i];

                                dst[i] = (w == 0) ? 0 : fade(w);
                                any |= w;
                        }
                } else if (run_dx[r] > 0) {
                        uint32_t cur = src[i];

                        for (; i < end; i++) {
                                const uint32_t next = (i + 1 < ROW_WORDS) ? src[i + 1] : 0;
                                const uint32_t w = (cur << 8) | (next >> 24);

                                dst[i] = (w == 0) ? 0 : fade(w);
                                any |= w;
                                cur = next;
                        }
                } else {
                        uint32_t prev = (i > 0) ? src[i - 1] : 0;

                        for (; i < end; i++) {
                                const uint32_t cur = src[i];
                                const uint32_t w = (cur >> 8) | (prev << 24);

                                dst[i] = (w == 0) ? 0 : fade(w);
                                any |= w;
                                prev = cur;
                        }
                }
        }
        return any;
}

static void
make_rows(uint32_t last)
{
        /* The output row's sector and place, without a divide */
        uint32_t s = 0;
        uint32_t in_sector = row;

        while (in_sector >= ROWS_A_SECTOR) {
                in_sector -= ROWS_A_SECTOR;
                s++;
        }
        for (; row < last; row++) {
                int32_t sy = (int32_t)row + (int8_t)in[IN_DY + row];

                sy = (sy < 0) ? 0 : (sy >= SMOKE_H) ? SMOKE_H - 1 : sy;

                uint32_t *const dst = out[s] + row_words(in_sector);

                if (live[sy]) {
                        next_live[row] = (make_row(dst, layer + row_words((uint32_t)sy)) != 0);
                } else {
                        for (uint32_t i = 0; i < ROW_WORDS; i++) {
                                dst[i] = 0;
                        }
                        next_live[row] = 0;
                }
                if (++in_sector == ROWS_A_SECTOR) {
                        in_sector = 0;
                        s++;
                }
        }
}

/* The last pass: the output kept as the layer, filed, the input deleted */
static uint32_t
finish(uint8_t input, uint8_t output)
{
        for (uint32_t i = 0, y = 0; i < OUT_SECTORS; i++, y += ROWS_A_SECTOR) {
                const uint32_t rows = (SMOKE_H - y < ROWS_A_SECTOR) ? SMOKE_H - y : ROWS_A_SECTOR;

                (void)module_copy(layer + row_words(y), out[i], row_words(rows) * 4);
        }
        for (uint32_t y = 0; y < SMOKE_H; y++) {
                live[y] = next_live[y];
        }
        for (uint32_t i = 0; i < OUT_SECTORS; i++) {
                if (module_file(out_slot[i], output) == 0) {
                        /* No longer this job's: the slot came back, the rest are given back */
                        for (uint32_t j = i + 1; j < OUT_SECTORS; j++) {
                                module_give_back(out_slot[j]);
                        }
                        return MODULE_FAILED;
                }
        }
        module_delete(input, 0, 1);
        return MODULE_DONE;
}

static uint32_t
step(uint32_t pass, uint32_t argument, uint32_t *result)
{
        const uint8_t input = (uint8_t)(argument >> 8);
        const uint8_t output = (uint8_t)argument;

        if (pass == 0) {
                return start(input, result);
        }
        if (row < SMOKE_H) {
                make_rows((row + ROWS_A_PASS < SMOKE_H) ? row + ROWS_A_PASS : SMOKE_H);
                return MODULE_AGAIN;
        }
        return finish(input, output);
}

/* The result of a done job: its ticks inside passes in the high half, from its start to its end
 * in the low half, each in 16s of the CD block's 2.5 MHz ticks (6.4 us), for the host's log. */
uint32_t
module_main(uint32_t pass, uint32_t argument, uint32_t *result)
{
        const uint32_t t0 = module_tick();

        if (pass == 0) {
                job_start = t0;
                busy = 0;
        }
        const uint32_t r = step(pass, argument, result);
        const uint32_t t1 = module_tick();

        busy += t1 - t0;
        if (r == MODULE_DONE) {
                *result = ((busy >> 4) << 16) | (((t1 - job_start) >> 4) & 0xFFFF);
        }
        return r;
}
