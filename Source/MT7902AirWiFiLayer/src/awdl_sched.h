/*
 * awdl_sched.h - PSF-following channel scheduler for the AWDL monitor (ABI 7).
 *
 * The radio can sit on one channel at a time. The old hop timer rotated the
 * social channels every fixed interval, which almost never lines up with the
 * peer's availability windows. This scheduler instead:
 *
 *   - locks to the channel a periodic synchronization frame (PSF) was last
 *     heard on, and learns the PSF interval from TSF deltas on that channel;
 *   - while locked, stays put and re-evaluates once per learned period;
 *   - when no PSF has been heard for LOST_PERIODS periods, scans the social
 *     channels round-robin, dwelling SCAN_PERIODS periods on each so that a
 *     PSF can be caught.
 *
 * Time is tracked by the scheduler itself (dwell accounting), so it needs no
 * clock. TSF values are only used for PSF-to-PSF deltas on the same channel.
 *
 * Header-only, no kernel or libc dependencies, so the same code is used by the
 * kext and by the host tests in awdl_test/. Pure logic: no locking here; the
 * caller serialises psf() and next().
 *
 * Timing constants are assumptions taken from the AWDL design (110 TU PSF
 * interval, 1 TU = 1024 us). Verify them against captures before relying on
 * the scan behaviour.
 */
#ifndef AWDL_SCHED_H
#define AWDL_SCHED_H

#include <stdint.h>

#define AWDL_TU_US              1024u
#define AWDL_PSF_NOMINAL_US     (110u * AWDL_TU_US)    /* 112640 us */
#define AWDL_PSF_TOL_US         (30u * 1000u)          /* accept +/- 30 ms */
#define AWDL_LOST_PERIODS       4u                     /* no PSF for 4 periods -> scan */
#define AWDL_SCAN_PERIODS       2u                     /* dwell per scanned channel */
#define AWDL_SOCIAL_CHANNELS    3u                     /* 6, 44, 149 */
#define AWDL_SINCE_CAP_US       0x3fffffffu            /* saturate, no wrap to "fresh" */

struct awdl_sched {
    uint8_t  lock_ch;        /* channel we are locked to, 0 = scanning */
    uint8_t  scan_idx;       /* next social channel to scan */
    uint8_t  have_tsf;       /* last_tsf is valid for lock_ch */
    uint32_t last_tsf;       /* radio TSF low 32 bits of the last PSF on lock_ch */
    uint32_t period_us;      /* learned PSF interval */
    uint32_t since_psf_us;   /* time since any PSF was heard (our dwell accounting) */
    uint32_t last_dwell_us;  /* dwell returned by the previous next() call */
};

static const uint8_t awdl_social_ch[AWDL_SOCIAL_CHANNELS] = { 6, 44, 149 };

static inline void awdl_sched_init(struct awdl_sched *s)
{
    s->lock_ch = 0;
    s->scan_idx = 0;
    s->have_tsf = 0;
    s->last_tsf = 0;
    s->period_us = AWDL_PSF_NOMINAL_US;
    s->since_psf_us = 0;
    s->last_dwell_us = 0;
}

/* A PSF was received on channel ch. has_tsf is 0 when the RX descriptor
 * carried no timestamp, in which case the period is not updated. */
static inline void awdl_sched_psf(struct awdl_sched *s, uint8_t ch, int has_tsf, uint32_t tsf)
{
    if (ch == 0)
        return;

    /* Learn the period only from two PSFs on the same channel with a valid
     * TSF each. uint32 subtraction is modulo 2^32, so wrap is handled. */
    if (has_tsf && s->have_tsf && ch == s->lock_ch) {
        uint32_t d = tsf - s->last_tsf;
        if (d >= AWDL_PSF_NOMINAL_US - AWDL_PSF_TOL_US &&
            d <= AWDL_PSF_NOMINAL_US + AWDL_PSF_TOL_US)
            s->period_us = (3u * s->period_us + d) / 4u;
    }

    s->lock_ch = ch;
    s->have_tsf = has_tsf ? 1 : 0;
    s->last_tsf = has_tsf ? tsf : 0;
    s->since_psf_us = 0;
}

/* Decide the next channel and how long to stay on it. Returns the channel;
 * *dwell_us receives the dwell. Call once per scheduler step, after the
 * previous step's dwell has elapsed. */
static inline uint8_t awdl_sched_next(struct awdl_sched *s, uint32_t *dwell_us)
{
    uint32_t period = s->period_us;

    /* Account for the dwell that just elapsed. */
    if (s->since_psf_us > AWDL_SINCE_CAP_US - s->last_dwell_us)
        s->since_psf_us = AWDL_SINCE_CAP_US;
    else
        s->since_psf_us += s->last_dwell_us;

    if (s->lock_ch != 0 && s->since_psf_us <= AWDL_LOST_PERIODS * period) {
        s->last_dwell_us = period;
        *dwell_us = period;
        return s->lock_ch;
    }

    /* Lost the master: scan. */
    s->lock_ch = 0;
    s->have_tsf = 0;
    uint8_t ch = awdl_social_ch[s->scan_idx];
    s->scan_idx = (uint8_t)((s->scan_idx + 1u) % AWDL_SOCIAL_CHANNELS);
    s->last_dwell_us = AWDL_SCAN_PERIODS * AWDL_PSF_NOMINAL_US;
    *dwell_us = s->last_dwell_us;
    return ch;
}

#endif /* AWDL_SCHED_H */
