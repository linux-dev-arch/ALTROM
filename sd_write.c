/*
 * sd_write.c - single-block write for sd.c.  Include right after sd.c.
 *
 *   int sd_write_block(uint32_t lba, const void *src);   512 bytes, src 4-byte aligned; 0 = ok
 *   int sd_write_selftest(uint32_t lba);                 0 = ok.  Reads the sector, writes a
 *                                                        pattern, reads it back, restores it.
 *
 * Written from the MT6261M datasheet (MSDC: 8-dword FIFO, MSDC_STA.BF = full, SDC_CMD bit 13 =
 * write).  Not run on hardware yet: call sd_write_selftest() on a spare sector first, e.g.
 * fat_fat - 1 (the last reserved sector of a FAT32 volume), before letting FAT write anything.
 */

#define SD_BF        (1u << 0)      /* MSDC_STA: FIFO full                   */
#define SD_WRITE     (1u << 13)     /* SDC_CMD:  data direction = write      */
#define SD_FIFO_DW   8              /* FIFO depth in dwords                  */

enum { SD_E_WRITECMD = 11, SD_E_WRBUSY = 12, SD_E_VERIFY = 13 };

int sd_write_block(uint32_t lba, const void *src)
{
	const uint32_t *p = (const uint32_t *)src;
	uint32_t t, st;
	int i;

	SD_STA = SD_FIFOCLR;
	for (t = SD_CMD_TRIES; t && (SD_STA & SD_FIFOCLR); t--) { }

	/* start the FIFO off full so the data phase never underruns after the response */
	for (i = 0; i < SD_FIFO_DW; i++)
		SD_DAT = p[i];

	/* CMD24 = WRITE_BLOCK: R1, single block, write */
	if (sd_cmd(SD_CMDW(24, SD_RSP_R1) | SD_DT_SINGLE | SD_WRITE, sd_ccs ? lba : lba << 9))
		return SD_E_WRITECMD;
	if (SD_RESP0 & 0xFFF80000u)                 /* any R1 error bit (31..19) */
		return SD_E_WRITECMD;

	for (; i < 128; i++) {
		t = SD_DATA_TRIES;
		while (SD_STA & SD_BF)                  /* wait for room in the FIFO */
			if (--t == 0) return SD_E_DATTO;
		SD_DAT = p[i];
	}

	/* data block sent and CRC status token received */
	for (t = SD_DATA_TRIES; t; t--) {
		st = SD_DATSTA;
		if (st) {
			if (st & SD_DATTO)   return SD_E_DATTO;
			if (st & SD_DATCRC)  return SD_E_DATCRC;
			if (st & SD_BLKDONE) break;
		}
	}
	if (!t) return SD_E_DATTO;

	/* the card now programs the block with DAT0 held low */
	for (t = SD_DATA_TRIES; t && (SD_SDCSTA & 0x1F); t--) { }
	return t ? SD_OK : SD_E_WRBUSY;
}

int sd_write_selftest(uint32_t lba)
{
	uint32_t orig[128], pat[128], chk[128];
	int i, r, r2;

	if (sd_read_block(lba, orig)) return SD_E_READCMD;
	for (i = 0; i < 128; i++) pat[i] = 0xA5000000u ^ ((uint32_t)i * 0x01030507u);

	r = sd_write_block(lba, pat);
	if (!r) r = sd_read_block(lba, chk);
	if (!r)
		for (i = 0; i < 128; i++)
			if (chk[i] != pat[i]) { r = SD_E_VERIFY; break; }

	r2 = sd_write_block(lba, orig);              /* always put the sector back */
	return r ? r : r2;
}
