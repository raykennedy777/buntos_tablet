/* SPDX-License-Identifier: GPL-2.0-only */
/* TB375FC (MT6897): APU driver, the border between fw.c (power, messages, IOMMU) and mdw.c (/dev/apusys) */
#ifndef TB375FC_APU_H
#define TB375FC_APU_H
#include <linux/device.h>
#include <linux/scatterlist.h>
#include <linux/types.h>

enum {
	MSG_INIT = 0, MSG_DEEP_IDLE = 2, MSG_MIDWARE = 4, MSG_PWR_TX = 6, MSG_PWR_RX = 7, MSG_MDLA_TX = 8, MSG_MDLA_RX = 9,
	MSG_TIMESYNC = 10, MSG_EDMA_TX = 11, MSG_MNOC_TX = 12, MSG_MVPU_TX = 13, MSG_MVPU_RX = 14, MSG_LOG_LEVEL = 15, MSG_APUMMU = 22,
};
#define MSG_MAX			256

#define IOVA_STAT		0x41010800	/* free part of the message page of apuboot: the firmware can keep it */
#define IOVA_MDLA		0x42000000	/* work memory of the MDLA firmware: it stays after an unload */
#define IOVA_LOW		0x48000000ULL	/* data below 4 GB: not in the block of 128 MB that holds the memory of the firmware */
#define IOVA_CMD		0xe0000000ULL	/* command buffers: no data address that the APU sees reaches this range */
#define IOVA_CMD_END		0xfff00000ULL
#define IOVA_HIGH		0x120000000ULL	/* data above 4 GB, after the block of the bootloader */
#define IOVA_END		0x400000000ULL

extern struct device *apu_dev;		/* for the CPU cache only: its DMA addresses are physical */

/* Powers the APU on when needed. The answer comes to the caller of apu_call() or to mdw_message() */
int apu_send(u32 id, const void *data, u32 len);
/* One question, one answer of the same length */
int apu_call(u32 id, const void *req, void *reply, u32 len);
/* A command did not come back: no more work, and nothing that the APU can still write to is freed */
void apu_fail(const char *why);
bool apu_failed(void);

int apu_map(struct sg_table *sgt, u64 iova, size_t size);	/* size: the range of addresses that the caller owns */
int apu_unmap(struct sg_table *sgt, u64 iova);	/* an error: keep the memory */
phys_addr_t apu_phys(u64 iova);

int mdw_init(void);
void mdw_exit(void);
void mdw_message(const void *data, u32 len);	/* from the thread of the interrupt */
void mdw_abort(void);
void mdw_recovered(void);	/* the APU has gone off after a failure: it can write to nothing any more */
#endif
