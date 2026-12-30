/*
 *    cd.hh: whole sectors from the disc
 *
 *    license:BSD-3-Clause
 *    One read at a time: another one waits for it. A file is a number of disc_files.h; where each lies is in the disc's FILES.TBL.
 */
#pragma once
#include <stdint.h>

#include "disc_files.h"

namespace ps1 {

bool cdOpen();                                       /* reads FILES.TBL: false when the disc has none */
uint32_t cdFileSize(uint32_t file);                  /* bytes, 0: not on the disc */

/* starts 'count' sectors of a file from 'first' on into 'to' (words). cdDone, called until it says so, tries again what failed */
void cdStart(uint32_t file, uint32_t first, uint32_t count, void *to);
/* the same, but every 'part' sectors go to the next of up to 8 places */
void cdStartParts(uint32_t file, uint32_t first, uint32_t count, uint8_t *const *to, uint32_t part);
bool cdDone();
void cdFinish();                                     /* waits for the read there is, if any */
uint32_t cdSector();                                 /* of the disc, the one the read is at */

void cdRead(uint32_t file, uint32_t first, uint32_t count, void *to);    /* waits */
void cdWaitHook(void (*each)());                     /* called while a read waits */

struct CdCount {
    uint32_t reads, sectors, lines, skipped, retried;    /* lines: spent in cdRead; skipped: a later sector came than the one due */
    uint32_t errors, error, bad;                         /* the drive's, the last one's status << 8 | number; sectors whose sum was wrong */
};
extern volatile CdCount g_cd;

}  // namespace ps1
