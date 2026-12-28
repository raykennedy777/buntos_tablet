// SPDX-License-Identifier: GPL-2.0-only
/*
 * MediaTek MT6897 GNSS data-link driver (v051 / CONNSYS ATF path)
 *
 * Written from MediaTek's GPL-2.0 gps_drv_dl_v051 driver for MT6897 and
 * connected to mtk_connsys in place of MediaTek's conninfra.
 *
 * On MT6897 (CONNAC2 + MT6637 A-die), the low-level GPS power-on, sleep
 * protection, USRT APB setup, MCUB mailbox, DMA, and MVCD DSP image fragment
 * calls are served by EL3 TF-A behind MTK_SIP_KERNEL_GPS_CONTROL (0x537),
 * while A-die RFSPI access is served behind MTK_SIP_KERNEL_CONNSYS_CONTROL
 * (0x534).
 */

#include <asm/arch_timer.h>
#include <linux/arm-smccc.h>
#include <linux/atomic.h>
#include <linux/bits.h>
#include <linux/completion.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kfifo.h>
#include <linux/ktime.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/poll.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/soc/mediatek/mtk-connsys.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>
#include <linux/spinlock.h>
#include <linux/spmi.h>
#include <linux/suspend.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

#define MTK_SIP_KERNEL_CONNSYS_CONTROL		MTK_SIP_SMC_CMD(0x534)
#define MTK_SIP_KERNEL_GPS_CONTROL		MTK_SIP_SMC_CMD(0x537)

/* Connsys ATF SPI opids (conninfra/platform/include/connsys_smc.h) */
#define SMC_CONNSYS_SPI_READ_OPID		20
#define SMC_CONNSYS_SPI_WRITE_OPID		21
#define SMC_CONNSYS_SPI_UPDATE_BITS_OPID	22

/* Connsys SPI subsystems (conninfra/include/conninfra.h) */
#define CONNSYS_SYS_SPI_GPS			0x04
#define CONNSYS_SYS_SPI_TOP			0x05

/* MT6897 A-die chip ID and expected hardware IDs */
#define MT6897_ADIE_CHIPID			0x6637
#define MT6897_CONN_INFRA_VER			0x02050400
#define MT6897_BGF_IP_VER			0x02080000

/* MT6685 DCXO clock frequency strap (bit 0: 1 = 52 MHz, 0 = 26 MHz) */
#define MT6685_DCXO_DIGCLK_ELR			0x7f4

/* GPS ATF SMC opids (gps/data_link/hw/inc/gps_dl_hw_atf.h) */
enum mtk_gps_smc_opid {
	SMC_GPS_COMMON_ON_SET_FLAG = 0x00,
	SMC_GPS_WAKEUP_CONNINFRA_TOP_OFF = 0x01,
	SMC_GPS_COMMON_ON_PART1 = 0x02,
	SMC_GPS_COMMON_ON_PART2 = 0x03,
	SMC_GPS_COMMON_ON_PART3 = 0x04,
	SMC_GPS_COMMON_ON_PART4 = 0x05,
	SMC_GPS_COMMON_ON_FAIL_HANDLER = 0x08,
	SMC_GPS_COMMON_ON_INNER_FAIL_HANDLER = 0x09,
	SMC_GPS_COMMON_ON_PART5 = 0x0a,
	SMC_GPS_DL_HW_GPS_PWR_STAT_CTRL = 0x0b,
	SMC_GPS_DL_SET_DSP_ON_AND_POLL_ACK = 0x0c,
	SMC_GPS_DL_HW_USRT_CTRL = 0x0d,
	SMC_GPS_DL_SET_CFG_DSP_MEM_AND_DSP_OFF = 0x0e,
	SMC_GPS_COMMON_OFF_PART1 = 0x0f,
	SMC_GPS_COMMON_OFF_PART2 = 0x10,
	SMC_GPS_SW_REQUEST_EMI_USAGE = 0x11,
	SMC_GPS_COMMON_OFF_PART3 = 0x12,
	SMC_GPS_DL_HW_GET_MCUB_INFO = 0x13,
	SMC_GPS_DL_HW_CLEAR_MCUB_D2A_FLAG = 0x14,
	SMC_GPS_DL_HW_POLL_USRT_DSP_RX_EMPTY = 0x15,
	SMC_GPS_DL_HW_SET_DMA_START = 0x16,
	SMC_GPS_DL_HW_GET_MCUB_A2D_FLAG = 0x17,
	SMC_GPS_DL_HW_MCUB_DSP_READ_REQUEST = 0x18,
	SMC_GPS_DL_HW_USRT_HAS_SET_NODATA_FLAG = 0x19,
	SMC_GPS_DL_HW_USRT_CLEAR_NODATA_IRQ = 0x1a,
	SMC_GPS_DL_HW_GET_DMA_LEFT_LEN = 0x1b,
	SMC_GPS_DL_HW_SET_DMA_STOP = 0x1c,
	SMC_GPS_DL_HW_USRT_IRQ_ENABLE = 0x1d,
	SMC_GPS_DL_HW_GET_DMA_INT_STATUS = 0x1e,
	SMC_GPS_MVCD_GET_DSP_BOOT_UP_INFO = 0x1f,
	SMC_GPS_MVCD_SEND_DSP_FRAGEMENT = 0x20,
	SMC_GPS_SET_ADIE_CHIPID_TO_ATF = 0x4a,
};

/* enum dsp_ctrl_enum (gps/data_link/hal/inc/gps_dsp_fsm.h) */
enum mtk_gps_dsp_ctrl {
	GPS_L1_DSP_ON = 0,
	GPS_L1_DSP_OFF = 1,
	GPS_L5_DSP_ON = 2,
	GPS_L5_DSP_OFF = 3,
	GPS_L1_DSP_CLEAR_PWR_STAT = 12,
	GPS_L5_DSP_CLEAR_PWR_STAT = 13,
};

/* enum gps_dl_hw_mvcd_dsp_type (gps_dl_hw_atf.h) */
enum mtk_gps_mvcd_dsp_type {
	GPS_MVCD_DSP_L1 = 0,
	GPS_MVCD_DSP_L5 = 1,
	GPS_MVCD_DSP_L1_CW = 2,
	GPS_MVCD_DSP_L5_CW = 3,
};

enum mtk_gps_link_id {
	GPS_LINK_L1 = 0,
	GPS_LINK_L5 = 1,
	GPS_LINK_NUM = 2,
};

enum mtk_gps_dma_ch {
	GPS_DMA_L1_A2D = 0,
	GPS_DMA_L1_D2A = 1,
	GPS_DMA_L5_A2D = 2,
	GPS_DMA_L5_D2A = 3,
	GPS_DMA_CH_NUM = 4,
};

enum mtk_gps_irq_idx {
	GPS_IRQ_L1_DATA = 0,
	GPS_IRQ_L1_NODATA = 1,
	GPS_IRQ_L1_MCUB = 2,
	GPS_IRQ_L5_DATA = 3,
	GPS_IRQ_L5_NODATA = 4,
	GPS_IRQ_L5_MCUB = 5,
	GPS_IRQ_DMA = 6,
	GPS_IRQ_NUM = 7,
};

/* Offsets within conn_infra_base (0x18000000) */
#define CONN_HOST_CSR_REMAP_MCU_EMI		0x60354
#define CONN_HOST_CSR_REMAP_GPS_EMI		0x60360

/* Offsets within conn_gps_base (0x18c00000, mapped from bus 0x80000000) */
#define GPS_RGU_ON_L1_CR			0x00014
#define GPS_RGU_ON_L5_CR			0x00214
#define GPS_CFG_ON_L1_SLP_PWR_CTL		0x01020
#define GPS_CFG_ON_L5_SLP_PWR_CTL		0x01024
#define GPS_CFG_ON_TOP_OFF_PWR_CTL		0x0102c
#define GPS_CFG_BGF_IP_VERSION			0x21010
#define GPS_CFG_BGF_IP_CONFIG			0x21014
#define GPS_CFG_CLKGEN1_CTL			0x21104

/* USRT APB + GPS AON TOP offsets (L1 at +0x73000, L5 USRT at +0x83000) */
#define GPS_USRT_L1_BASE			0x73000
#define GPS_USRT_L5_BASE			0x83000
#define GPS_USRT_APB_DATA			0x000
#define GPS_USRT_APB_CTRL			0x004
#define GPS_USRT_APB_INTEN			0x008
#define GPS_USRT_APB_STA			0x00c
#define GPS_USRT_APB_MONF			0x010
#define GPS_USRT_MCUB_A2DF			0x020
#define GPS_USRT_MCUB_D2AF			0x024
#define GPS_USRT_MCU_A2D0			0x030
#define GPS_USRT_MCU_A2D1			0x034
#define GPS_USRT_MCU_D2A0			0x050
#define GPS_USRT_MCU_D2A1			0x054

#define GPS_AON_TOP_DSLEEP_CTL			0x73108
#define GPS_AON_TOP_WAKEUP_CTL			0x73110
#define GPS_AON_TOP_TCXO_MS_H			0x73114
#define GPS_AON_TOP_TCXO_MS_L			0x73118

/* MCUB D2A flags (gps_dsp_fsm.h) */
#define GPS_MCUB_D2AF_RAMCODE_READY		BIT(0)
#define GPS_MCUB_D2AF_REG_READ_READY		BIT(1)
#define GPS_MCUB_D2AF_REQUEST_MCU_ACTION	BIT(2)
#define GPS_MCUB_D2AF_RESET_DONE		BIT(3)

/* TIA2 RC select mask cleared while GPS is active */
#define GPS_TIA2_RC_SEL_MASK			0x00033333U

/*
 * GPS EMI layout expected by EL3 TF-A SMC_GPS_DL_HW_SET_DMA_START
 * (matches struct gps_dl_reserved_mem_layout in stock gps_drv_dl_v051.ko):
 *   0x00000..0x4ffff : icap_buf (320 KB)
 *   0x50000..0x50fff : padding (4 KB)
 *   0x51000..0x52fff : L1 TX DMA buf (8 KB, stride 0x3000)
 *   0x54000..0x55fff : L5 TX DMA buf (8 KB, stride 0x3000)
 *   0x57000..0x58fff : L1 RX DMA buf (8 KB, stride 0x3000)
 *   0x5a000..0x5bfff : L5 RX DMA buf (8 KB, stride 0x3000)
 */
#define GPS_EMI_SIZE				SZ_1M
#define GPS_EMI_TX_BASE_OFF			0x51000U
#define GPS_EMI_RX_BASE_OFF			0x57000U
#define GPS_EMI_LINK_STRIDE			0x03000U
#define GPS_COMMON_ON_TRIES	5
#define GPS_DMA_BUF_SIZE			SZ_8K
#define GPS_RX_FIFO_SIZE			SZ_32K

/* Compatible userspace ioctl numbers from gps_each_device.c */
#define GPSDL_IOC_CO_CLOCK_FLAG			11
#define GPSDL_IOC_TRIGGER_ASSERT		12
#define GPSDL_IOC_QUERY_STATUS			13
#define GPSDL_IOC_GPS_HW_SUSPEND		18
#define GPSDL_IOC_GPS_HW_RESUME			19
#define GPSDL_IOC_GPS_LISTEN_RST_EVT		20
#define GPSDL_IOC_GPS_GET_DSP_BOOTUP_INFO	23
#define GPSDL_IOC_GPS_GET_CWDSP_BOOTUP_INFO	24
#define GPSDL_IOC_GPS_DSP_MVCD_FRAGEMENT_NO	25
#define GPSDL_IOC_GPS_CWDSP_MVCD_FRAGEMENT_NO	26
#define GPSDL_IOC_GPS_GET_BOOT_TIME		28
#define GPSDL_IOC_GET_PLATFORM_CLOCK_FREQ	30

#define GPSDL_CLOCK_FLAG_COTMS			0x21
#define GPSDL_CLOCK_FLAG_52M_COTMS		0x51
#define GPS_MVCD_MAX_FRAGS			256

struct mtk_gps_mvcd_bootup_info {
	u32 code_size;
	u32 start_addr;
	u32 exec_addr;
	u32 cipher_key;
	u32 frag_num;
};

struct mtk_gps_boot_time {
	s64 now_time;
	s64 arch_counter;
};

struct mtk_gps_mcub_info {
	u32 flag;
	u32 dat0;
	u32 dat1;
};

struct mtk_gps_dl;

struct mtk_gps_link {
	struct mtk_gps_dl *gps;
	enum mtk_gps_link_id id;
	struct miscdevice misc;

	bool open;
	bool dsp_on;
	bool closing;
	bool reset_done;
	bool ramcode_ready;

	/* IRQ enable state (1 = unmasked, 0 = masked) and counters */
	atomic_t data_irq_on;
	atomic_t nodata_irq_on;
	atomic_t mcub_irq_on;
	atomic_t data_irq_count;
	atomic_t nodata_irq_count;
	atomic_t mcub_irq_count;

	/* Ordered workqueue items */
	struct work_struct data_work;
	struct work_struct nodata_work;
	struct work_struct mcub_work;

	/* TX path: serialized under tx_lock */
	struct mutex tx_lock;
	struct completion tx_comp;
	bool tx_dma_active;
	u64 tx_bytes;

	/* RX path: filled from ordered wq, drained by read() */
	struct mutex rx_read_lock;
	spinlock_t rx_lock;
	DECLARE_KFIFO_PTR(rx_fifo, u8);
	u8 *rx_bounce;
	wait_queue_head_t rx_wait;
	bool rx_dma_active;
	bool rx_pending;
	u64 rx_bytes;

	/* MCUB completions and last snapshots */
	struct completion reset_comp;
	struct completion ram_comp;
	struct completion reg_read_comp;
	struct mtk_gps_mcub_info last_reset_mcub;
	struct mtk_gps_mcub_info last_ram_mcub;
	struct mtk_gps_mcub_info last_reg_mcub;
};

struct mtk_gps_dl {
	struct device *dev;
	struct mtk_connsys *connsys;
	struct mutex lock;
	struct workqueue_struct *wq;

	void __iomem *conn_infra_base;
	void __iomem *conn_gps_base;
	void __iomem *status_dummy_cr;
	void __iomem *tia2_gps_on;
	void __iomem *tia2_gps_rc_sel;
	void __iomem *tia2_gps_debug;

	/* LK-carved GPS EMI region mapped for BGF_GPS_DMA */
	phys_addr_t emi_phys;
	u32 emi_size;
	void __iomem *emi_base;
	u32 hw_mcu_remap;
	u32 hw_gps_remap_before;
	u32 hw_gps_remap_after;

	/* EMI usage refcount across active DMA channels */
	spinlock_t emi_lock;
	unsigned int emi_usage_mask;

	/* DMA shared IRQ */
	int irqs[GPS_IRQ_NUM];
	atomic_t dma_irq_on;
	atomic_t dma_irq_count;
	struct work_struct dma_work;

	u32 conn_infra_ver;
	u32 saved_tia2_rc_sel;
	bool tia2_rc_sel_saved;
	bool is_52m_clock;
	bool common_on;
	bool connsys_on;
	unsigned int active_links;

	/* Set from before the freeze until after a system sleep, under lock */
	bool sleeping;
	struct notifier_block pm_nb;

	struct mtk_gps_link links[GPS_LINK_NUM];
	struct dentry *dbgfs_dir;
};

static const char *const mtk_gps_irq_names[GPS_IRQ_NUM] = {
	"l1-data", "l1-nodata", "l1-mcub",
	"l5-data", "l5-nodata", "l5-mcub",
	"dma",
};

static inline void mtk_gps_smc(unsigned long op, unsigned long a2,
			       unsigned long a3, unsigned long a4,
			       unsigned long a5, unsigned long a6,
			       unsigned long a7, struct arm_smccc_res *res)
{
	arm_smccc_smc(MTK_SIP_KERNEL_GPS_CONTROL, op, a2, a3, a4, a5, a6, a7,
		      res);
}

#ifndef MTK_CONNSYS_HAS_SPI_API
static int mtk_gps_connsys_spi_read(struct mtk_gps_dl *gps, u32 subsys,
				    u32 addr, u32 *val)
{
	struct arm_smccc_res res;

	arm_smccc_smc(MTK_SIP_KERNEL_CONNSYS_CONTROL, SMC_CONNSYS_SPI_READ_OPID,
		      subsys, addr, 0, 0, 0, 0, &res);
	*val = (u32)res.a1;
	return (int)res.a0;
}

static int mtk_gps_connsys_spi_write(struct mtk_gps_dl *gps, u32 subsys,
				     u32 addr, u32 val)
{
	struct arm_smccc_res res;

	arm_smccc_smc(MTK_SIP_KERNEL_CONNSYS_CONTROL, SMC_CONNSYS_SPI_WRITE_OPID,
		      subsys, addr, val, 0, 0, 0, &res);
	return (int)res.a0;
}

static int mtk_gps_connsys_spi_update_bits(struct mtk_gps_dl *gps, u32 subsys,
					   u32 addr, u32 val, u32 mask)
{
	struct arm_smccc_res res;

	arm_smccc_smc(MTK_SIP_KERNEL_CONNSYS_CONTROL,
		      SMC_CONNSYS_SPI_UPDATE_BITS_OPID,
		      subsys, addr, val, mask, 0, 0, &res);
	return (int)res.a0;
}
#else
#define mtk_gps_connsys_spi_read(g, s, a, v) \
	mtk_connsys_spi_read((g)->connsys, s, a, v)
#define mtk_gps_connsys_spi_write(g, s, a, v) \
	mtk_connsys_spi_write((g)->connsys, s, a, v)
#define mtk_gps_connsys_spi_update_bits(g, s, a, v, m) \
	mtk_connsys_spi_update_bits((g)->connsys, s, a, v, m)
#endif

static inline u32 mtk_gps_reg_read(struct mtk_gps_dl *gps, u32 off)
{
	return readl(gps->conn_gps_base + off);
}

static inline u32 mtk_gps_usrt_base(enum mtk_gps_link_id id)
{
	return id == GPS_LINK_L1 ? GPS_USRT_L1_BASE : GPS_USRT_L5_BASE;
}

static inline enum mtk_gps_dma_ch mtk_gps_tx_ch(enum mtk_gps_link_id id)
{
	return id == GPS_LINK_L1 ? GPS_DMA_L1_A2D : GPS_DMA_L5_A2D;
}

static inline enum mtk_gps_dma_ch mtk_gps_rx_ch(enum mtk_gps_link_id id)
{
	return id == GPS_LINK_L1 ? GPS_DMA_L1_D2A : GPS_DMA_L5_D2A;
}

static inline void __iomem *mtk_gps_tx_emi(struct mtk_gps_link *link)
{
	return link->gps->emi_base + GPS_EMI_TX_BASE_OFF +
	       link->id * GPS_EMI_LINK_STRIDE;
}

static inline void __iomem *mtk_gps_rx_emi(struct mtk_gps_link *link)
{
	return link->gps->emi_base + GPS_EMI_RX_BASE_OFF +
	       link->id * GPS_EMI_LINK_STRIDE;
}

static inline int mtk_gps_link_irq(struct mtk_gps_link *link,
				   enum mtk_gps_irq_idx l1_idx,
				   enum mtk_gps_irq_idx l5_idx)
{
	return link->gps->irqs[link->id == GPS_LINK_L1 ? l1_idx : l5_idx];
}

static void mtk_gps_set_irq(int irq, atomic_t *flag, bool enable)
{
	if (irq <= 0)
		return;

	if (enable) {
		if (!atomic_xchg(flag, 1))
			enable_irq(irq);
	} else {
		if (atomic_xchg(flag, 0))
			disable_irq(irq);
	}
}

/* EMI usage refcounting for active BGF_GPS_DMA channels */
static void mtk_gps_emi_claim(struct mtk_gps_dl *gps, enum mtk_gps_dma_ch ch,
			      bool enable)
{
	struct arm_smccc_res res;
	unsigned long flags;
	unsigned int old_mask, new_mask;
	bool need_smc = false;

	spin_lock_irqsave(&gps->emi_lock, flags);
	old_mask = gps->emi_usage_mask;
	if (enable)
		new_mask = old_mask | BIT(ch);
	else
		new_mask = old_mask & ~BIT(ch);
	gps->emi_usage_mask = new_mask;

	if ((old_mask == 0 && new_mask != 0) ||
	    (old_mask != 0 && new_mask == 0))
		need_smc = true;
	spin_unlock_irqrestore(&gps->emi_lock, flags);

	if (need_smc)
		mtk_gps_smc(SMC_GPS_SW_REQUEST_EMI_USAGE,
			    new_mask ? 1 : 0, 0, 0, 0, 0, 0, &res);
}

static void mtk_gps_emi_release_all(struct mtk_gps_dl *gps)
{
	struct arm_smccc_res res;
	unsigned long flags;

	spin_lock_irqsave(&gps->emi_lock, flags);
	gps->emi_usage_mask = 0;
	spin_unlock_irqrestore(&gps->emi_lock, flags);

	mtk_gps_smc(SMC_GPS_SW_REQUEST_EMI_USAGE, 0, 0, 0, 0, 0, 0, &res);
}

static void mtk_gps_dma_start(enum mtk_gps_dma_ch ch, u32 sub_buf_off,
			      u32 words_to_wrap, u32 words_max)
{
	struct arm_smccc_res res;

	/* bus_id == ch (0:L1_A2D, 1:L1_D2A, 2:L5_A2D, 3:L5_D2A), 4-byte mode */
	mtk_gps_smc(SMC_GPS_DL_HW_SET_DMA_START, ch, sub_buf_off, ch,
		    words_to_wrap, words_max, 0, &res);
}

static void mtk_gps_dma_stop(enum mtk_gps_dma_ch ch)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_SET_DMA_STOP, ch, 0, 0, 0, 0, 0, &res);
}

static bool mtk_gps_dma_int_status(enum mtk_gps_dma_ch ch)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_GET_DMA_INT_STATUS, ch, 0, 0, 0, 0, 0, &res);
	return res.a0 != 0;
}

static u32 mtk_gps_dma_left_words(enum mtk_gps_dma_ch ch)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_GET_DMA_LEFT_LEN, ch, 0, 0, 0, 0, 0, &res);
	return (u32)res.a0;
}

static bool mtk_gps_usrt_has_nodata(enum mtk_gps_link_id id)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_USRT_HAS_SET_NODATA_FLAG, id,
		    0, 0, 0, 0, 0, &res);
	return res.a0 != 0;
}

static void mtk_gps_usrt_clear_nodata(enum mtk_gps_link_id id)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_USRT_CLEAR_NODATA_IRQ, id,
		    0, 0, 0, 0, 0, &res);
}

static int mtk_gps_get_mcub_info(enum mtk_gps_link_id id,
				 struct mtk_gps_mcub_info *info)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_GET_MCUB_INFO, id, 0, 0, 0, 0, 0, &res);
	if ((int)res.a0 != 0)
		return -EIO;

	info->flag = (u32)res.a1;
	info->dat0 = (u32)res.a2;
	info->dat1 = (u32)res.a3;
	return 0;
}

static void mtk_gps_clear_mcub_d2a(enum mtk_gps_link_id id, u32 flag)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_CLEAR_MCUB_D2A_FLAG, id, flag,
		    0, 0, 0, 0, &res);
}

static u32 mtk_gps_get_mcub_a2d(enum mtk_gps_link_id id)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_GET_MCUB_A2D_FLAG, id, 0, 0, 0, 0, 0, &res);
	return (u32)res.a0;
}

static int mtk_gps_mcub_dsp_read_req(enum mtk_gps_link_id id, u16 dsp_addr)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_DL_HW_MCUB_DSP_READ_REQUEST, id, dsp_addr,
		    0, 0, 0, 0, &res);
	return (int)res.a0;
}

static bool mtk_gps_mvcd_get_bootup_info(enum mtk_gps_link_id id, bool is_cw,
					 struct mtk_gps_mvcd_bootup_info *info)
{
	struct arm_smccc_res res = {};
	u32 dsp_type;

	if (id == GPS_LINK_L1)
		dsp_type = is_cw ? GPS_MVCD_DSP_L1_CW : GPS_MVCD_DSP_L1;
	else
		dsp_type = is_cw ? GPS_MVCD_DSP_L5_CW : GPS_MVCD_DSP_L5;

	mtk_gps_smc(SMC_GPS_MVCD_GET_DSP_BOOT_UP_INFO, dsp_type,
		    0, 0, 0, 0, 0, &res);
	if (res.a1 == 0)
		return false;

	info->frag_num = (u32)(res.a1 & 0xffffULL);
	info->code_size = (u32)((res.a1 >> 16) & 0xffffULL);
	info->start_addr = (u32)((res.a1 >> 32) & 0xffffULL);
	info->exec_addr = (u32)((res.a1 >> 48) & 0xffffULL);
	info->cipher_key = (u32)(res.a2 & 0xffffULL);
	return true;
}

static bool mtk_gps_mvcd_send_fragment(enum mtk_gps_link_id id, bool is_cw,
				       u32 frag_num)
{
	struct arm_smccc_res res = {};
	u32 dsp_type;

	if (frag_num > GPS_MVCD_MAX_FRAGS)
		return false;

	if (id == GPS_LINK_L1)
		dsp_type = is_cw ? GPS_MVCD_DSP_L1_CW : GPS_MVCD_DSP_L1;
	else
		dsp_type = is_cw ? GPS_MVCD_DSP_L5_CW : GPS_MVCD_DSP_L5;

	mtk_gps_smc(SMC_GPS_MVCD_SEND_DSP_FRAGEMENT, dsp_type, frag_num,
		    0, 0, 0, 0, &res);
	return res.a1 == 0;
}

static void mtk_gps_detect_clock_freq(struct mtk_gps_dl *gps)
{
	struct device_node *np;
	struct spmi_device *dcxo;
	u8 val = 0;

	/* MT6897 TB375FC runs 52 MHz co-clock by default */
	gps->is_52m_clock = true;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6685");
	if (!np)
		return;

	dcxo = spmi_find_device_by_of_node(np);
	of_node_put(np);
	if (!dcxo)
		return;

	if (spmi_ext_register_readl(dcxo, MT6685_DCXO_DIGCLK_ELR, &val, 1) == 0)
		gps->is_52m_clock = !!(val & BIT(0));

	put_device(&dcxo->dev);
}

static void mtk_gps_tia2_ctrl(struct mtk_gps_dl *gps, bool on)
{
	u32 on_val = 0, rc_old = 0, rc_new = 0;

	if (!gps->tia2_gps_on || !gps->tia2_gps_rc_sel)
		return;

	on_val = readl(gps->tia2_gps_on);
	rc_old = readl(gps->tia2_gps_rc_sel);
	if (on) {
		gps->saved_tia2_rc_sel = rc_old;
		gps->tia2_rc_sel_saved = true;
		rc_new = rc_old & ~GPS_TIA2_RC_SEL_MASK;
		writel(rc_new, gps->tia2_gps_rc_sel);
		rc_new = readl(gps->tia2_gps_rc_sel);
	} else if (gps->tia2_rc_sel_saved) {
		writel(gps->saved_tia2_rc_sel, gps->tia2_gps_rc_sel);
		rc_new = readl(gps->tia2_gps_rc_sel);
		gps->tia2_rc_sel_saved = false;
	} else {
		rc_new = rc_old;
	}

	dev_info(gps->dev, "tia2 on=%d gps_on=%#x rc_sel=%#x->%#x\n",
		 on, on_val, rc_old, rc_new);
}

static void mtk_gps_set_md_blanking_status(struct mtk_gps_dl *gps, bool on)
{
	if (!gps->status_dummy_cr)
		return;

	writel(on ? 1 : 0, gps->status_dummy_cr);
	(void)readl(gps->status_dummy_cr);
}

static bool mtk_gps_wakeup_conninfra(struct mtk_gps_dl *gps, bool enable)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_WAKEUP_CONNINFRA_TOP_OFF, enable ? 1 : 0,
		    0, 0, 0, 0, 0, &res);
	return res.a0 != 0;
}

static void mtk_gps_set_atf_power_flag(bool on)
{
	struct arm_smccc_res res;

	mtk_gps_smc(SMC_GPS_COMMON_ON_SET_FLAG, 0xdb9db9, on ? 1 : 0,
		    0, 0, 0, 0, &res);
}

/* Fallback A-die GPS force-off sequence from gps_dl_hw_atf_power_ctrl.c */
static void mtk_gps_adie_force_off(struct mtk_gps_dl *gps)
{
	u32 val = 0;

	dev_warn(gps->dev, "running A-die GPS force-off fallback\n");

	if (mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_TOP, 0xFC, &val) == 0)
		mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xFC, val | 3U);

	mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xA0C, 0xFFFFFFFFU);
	mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xAFC, 0xFFFFFFFFU);

	if (mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_TOP, 0xF8, &val) == 0)
		mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xF8, val & ~1U);

	if (mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_GPS, 0x500, &val) == 0)
		mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_GPS, 0x500, val | BIT(15));

	if (mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_TOP, 0xF8, &val) == 0)
		mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xF8, val | 1U);

	if (mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_GPS, 0x500, &val) == 0)
		mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_GPS, 0x500, val | BIT(15));

	if (mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_TOP, 0xF8, &val) == 0)
		mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xF8, val & ~1U);

	mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xA0C, 0);
	mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xAFC, 0);

	if (mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_TOP, 0xFC, &val) == 0)
		mtk_gps_connsys_spi_write(gps, CONNSYS_SYS_SPI_TOP, 0xFC, val & ~3U);
}

static int mtk_gps_ensure_emi_mapped(struct mtk_gps_dl *gps, phys_addr_t phys)
{
	void __iomem *base;

	if (gps->emi_base && gps->emi_phys == phys)
		return 0;

	base = ioremap(phys, gps->emi_size);
	if (!base) {
		dev_err(gps->dev, "ioremap GPS EMI %pa (%#x) failed\n",
			&phys, gps->emi_size);
		return -ENOMEM;
	}

	if (gps->emi_base)
		iounmap(gps->emi_base);
	gps->emi_phys = phys;
	gps->emi_base = base;
	dev_info(gps->dev, "mapped GPS EMI at %pa (%#x bytes)\n",
		 &gps->emi_phys, gps->emi_size);
	return 0;
}

static int mtk_gps_common_on(struct mtk_gps_dl *gps)
{
	struct arm_smccc_res res;
	phys_addr_t emi_phys;
	u32 emi_msb;
	int ret, tries;

	/* Wait 3T 32k clock (~200 us) after waking conninfra top_off */
	udelay(200);

	/*
	 * With Wi-Fi and Bluetooth off, mtk-connsys has just started the common
	 * part, and the firmware refuses this at once until it has settled.
	 */
	for (tries = 1; ; tries++) {
		mtk_gps_smc(SMC_GPS_COMMON_ON_PART1, 0, 0, 0, 0, 0, 0, &res);
		if ((int)res.a0 != -1 || tries == GPS_COMMON_ON_TRIES)
			break;
		usleep_range(10000, 12000);
	}
	if ((int)res.a0 == -1) {
		dev_err(gps->dev, "GPS common_on part1 failed (%ld)\n",
			(long)res.a0);
		return -EIO;
	}
	gps->conn_infra_ver = (u32)res.a1;

	/*
	 * Read the hardware EMI remap registers programmed by connsys/TF-A.
	 * If BL31 already programmed a non-zero GPS EMI remap, honor it;
	 * otherwise use the LK-carved 1 MB slice immediately after consys EMI.
	 */
	gps->hw_mcu_remap = readl(gps->conn_infra_base + CONN_HOST_CSR_REMAP_MCU_EMI);
	gps->hw_gps_remap_before = readl(gps->conn_infra_base + CONN_HOST_CSR_REMAP_GPS_EMI);
	if (gps->hw_gps_remap_before & 0xfffffU)
		emi_phys = ((phys_addr_t)(gps->hw_gps_remap_before & 0xfffffU)) << 16;
	else
		emi_phys = gps->emi_phys;

	ret = mtk_gps_ensure_emi_mapped(gps, emi_phys);
	if (ret)
		return ret;

	dev_info(gps->dev,
		 "common_on part1 ok on try %d, ver=%#010x mcu_remap=%#x gps_remap=%#x emi=%pa\n",
		 tries, gps->conn_infra_ver, gps->hw_mcu_remap,
		 gps->hw_gps_remap_before, &gps->emi_phys);

	emi_msb = (u32)((gps->emi_phys & ~0xffffULL) >> 16);
	mtk_gps_smc(SMC_GPS_COMMON_ON_PART2, emi_msb, 0, 0, 0, 0, 0, &res);
	gps->hw_gps_remap_after = readl(gps->conn_infra_base + CONN_HOST_CSR_REMAP_GPS_EMI);

	mtk_gps_smc(SMC_GPS_COMMON_ON_PART3, 1, 0, 0, 0, 0, 0, &res);
	mtk_gps_smc(SMC_GPS_SET_ADIE_CHIPID_TO_ATF, MT6897_ADIE_CHIPID,
		    0, 0, 0, 0, 0, &res);

	mtk_gps_smc(SMC_GPS_COMMON_ON_PART4, 0, 0, 0, 0, 0, 0, &res);
	if ((int)res.a0 == -1) {
		dev_err(gps->dev, "GPS common_on part4 failed (%ld)\n",
			(long)res.a0);
		mtk_gps_smc(SMC_GPS_COMMON_ON_INNER_FAIL_HANDLER,
			    0, 0, 0, 0, 0, 0, &res);
		return -EIO;
	}

	mtk_gps_smc(SMC_GPS_COMMON_ON_PART5, 0, 0, 0, 0, 0, 0, &res);
	if ((int)res.a0 == -1) {
		dev_err(gps->dev, "GPS common_on part5 failed (%ld)\n",
			(long)res.a0);
		mtk_gps_smc(SMC_GPS_COMMON_ON_FAIL_HANDLER,
			    0, 0, 0, 0, 0, 0, &res);
		return -EIO;
	}

	mtk_gps_set_md_blanking_status(gps, true);
	gps->common_on = true;
	return 0;
}

static int mtk_gps_common_off(struct mtk_gps_dl *gps, bool force_adie_off)
{
	struct arm_smccc_res res;
	int spi_ret, ret = 0;

	if (!gps->common_on)
		return 0;

	if (force_adie_off)
		mtk_gps_adie_force_off(gps);

	mtk_gps_set_md_blanking_status(gps, false);

	/* Part 1: disable BPLL driver */
	mtk_gps_smc(SMC_GPS_COMMON_OFF_PART1, 0, 0, 0, 0, 0, 0, &res);

	/* Close MT6637 A-die top clock buffer: ADIE TOP 0xB18[1] = 0 */
	spi_ret = mtk_gps_connsys_spi_update_bits(gps, CONNSYS_SYS_SPI_TOP,
						  0xB18, 0x0, 0x2);
	if (spi_ret)
		dev_warn(gps->dev, "close MT6637 0xB18[1] failed: %d\n",
			 spi_ret);

	/* Part 2: enable conn2gps/gps2conn sleep protection */
	mtk_gps_smc(SMC_GPS_COMMON_OFF_PART2, 0, 0, 0, 0, 0, 0, &res);
	if ((int)res.a0 != 0) {
		dev_err(gps->dev, "GPS common_off part2 (sleep prot) failed: %ld\n",
			(long)res.a0);
		ret = -EIO;
	}

	/* Force-release EMI usage so GPS never blocks sleep */
	mtk_gps_emi_release_all(gps);

	/* Part 3: release L1 infra request and disable GPS function / BGF */
	mtk_gps_smc(SMC_GPS_COMMON_OFF_PART3, 0, 0, 0, 0, 0, 0, &res);

	gps->common_on = false;
	return ret;
}

static void mtk_gps_rx_push(struct mtk_gps_link *link, u32 nbytes)
{
	unsigned long flags;
	unsigned int pushed;

	if (!nbytes || nbytes > GPS_DMA_BUF_SIZE)
		return;

	rmb();
	memcpy_fromio(link->rx_bounce, mtk_gps_rx_emi(link), nbytes);

	spin_lock_irqsave(&link->rx_lock, flags);
	pushed = kfifo_in(&link->rx_fifo, link->rx_bounce, nbytes);
	link->rx_bytes += pushed;
	spin_unlock_irqrestore(&link->rx_lock, flags);

	if (pushed < nbytes)
		dev_warn_ratelimited(link->gps->dev,
				     "L%d rx_fifo overflow: dropped %u bytes\n",
				     link->id == GPS_LINK_L1 ? 1 : 5,
				     nbytes - pushed);

	wake_up_interruptible(&link->rx_wait);
}

static bool mtk_gps_handle_mcub(struct mtk_gps_link *link)
{
	struct mtk_gps_dl *gps = link->gps;
	struct mtk_gps_mcub_info info;
	struct arm_smccc_res res;
	enum mtk_gps_dsp_ctrl clr_ctrl;
	int loop;

	for (loop = 0; loop < 16; loop++) {
		if (mtk_gps_get_mcub_info(link->id, &info))
			return false;
		if (info.flag == 0)
			return true;

		if ((info.flag & 0xffff0000U) == 0xdead0000U) {
			dev_err(gps->dev, "L%d MCUB dead flag=%#x d0=%#x d1=%#x\n",
				link->id == GPS_LINK_L1 ? 1 : 5,
				info.flag, info.dat0, info.dat1);
			return false;
		}

		mtk_gps_clear_mcub_d2a(link->id, info.flag);

		if (info.flag != GPS_MCUB_D2AF_REG_READ_READY)
			dev_info(gps->dev, "L%d MCUB d2a flag=%#06x d0=%#06x d1=%#06x\n",
				 link->id == GPS_LINK_L1 ? 1 : 5,
				 info.flag, info.dat0, info.dat1);

		if (info.flag & GPS_MCUB_D2AF_RESET_DONE) {
			link->last_reset_mcub = info;
			WRITE_ONCE(link->reset_done, true);
			complete_all(&link->reset_comp);
		}
		if (info.flag & GPS_MCUB_D2AF_RAMCODE_READY) {
			if (info.dat1 == 0xDEAD || info.dat1 == 0xBEEF) {
				dev_err(gps->dev, "L%d DSP RAMCODE fault d0=%#x d1=%#x\n",
					link->id == GPS_LINK_L1 ? 1 : 5,
					info.dat0, info.dat1);
			} else {
				link->last_ram_mcub = info;
				WRITE_ONCE(link->ramcode_ready, true);
				clr_ctrl = link->id == GPS_LINK_L1 ?
					GPS_L1_DSP_CLEAR_PWR_STAT :
					GPS_L5_DSP_CLEAR_PWR_STAT;
				mtk_gps_smc(SMC_GPS_DL_HW_GPS_PWR_STAT_CTRL,
					    clr_ctrl, 0, 0, 0, 0, 0, &res);
				complete_all(&link->ram_comp);
			}
		}
		if (info.flag & GPS_MCUB_D2AF_REG_READ_READY) {
			link->last_reg_mcub = info;
			complete_all(&link->reg_read_comp);
		}
	}
	return true;
}

/* Ordered workqueue handlers (serialized, never acquire gps->lock) */
static void mtk_gps_data_work(struct work_struct *work)
{
	struct mtk_gps_link *link = container_of(work, struct mtk_gps_link, data_work);
	struct mtk_gps_dl *gps = link->gps;
	enum mtk_gps_dma_ch rx_ch = mtk_gps_rx_ch(link->id);
	unsigned long flags;
	unsigned int avail;

	if (!READ_ONCE(link->dsp_on))
		return;

	if (link->rx_dma_active)
		return;

	spin_lock_irqsave(&link->rx_lock, flags);
	avail = kfifo_avail(&link->rx_fifo);
	if (avail < GPS_DMA_BUF_SIZE) {
		link->rx_pending = true;
		spin_unlock_irqrestore(&link->rx_lock, flags);
		return;
	}
	link->rx_pending = false;
	spin_unlock_irqrestore(&link->rx_lock, flags);

	link->rx_dma_active = true;
	mtk_gps_emi_claim(gps, rx_ch, true);
	mtk_gps_dma_start(rx_ch, 0, GPS_DMA_BUF_SIZE / 4, GPS_DMA_BUF_SIZE / 4);
	/* data IRQ stays masked until nodata or rx_dma_done completes */
}

static void mtk_gps_nodata_work(struct work_struct *work)
{
	struct mtk_gps_link *link = container_of(work, struct mtk_gps_link, nodata_work);
	struct mtk_gps_dl *gps = link->gps;
	enum mtk_gps_dma_ch rx_ch = mtk_gps_rx_ch(link->id);
	int data_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_DATA, GPS_IRQ_L5_DATA);
	int nodata_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_NODATA, GPS_IRQ_L5_NODATA);

	if (!READ_ONCE(link->dsp_on))
		return;

	if (link->rx_dma_active) {
		u32 left_words = mtk_gps_dma_left_words(rx_ch);
		u32 left_bytes = left_words * 4;
		u32 rx_bytes = left_bytes < GPS_DMA_BUF_SIZE ?
			       GPS_DMA_BUF_SIZE - left_bytes : 0;

		mtk_gps_dma_stop(rx_ch);
		mtk_gps_rx_push(link, rx_bytes);
		link->rx_dma_active = false;
		mtk_gps_emi_claim(gps, rx_ch, false);
		mtk_gps_usrt_clear_nodata(link->id);
		mtk_gps_set_irq(nodata_irq, &link->nodata_irq_on, true);
		mtk_gps_set_irq(data_irq, &link->data_irq_on, true);
	} else {
		/* Spurious or duplicate nodata IRQ after DMA already stopped */
		mtk_gps_usrt_clear_nodata(link->id);
		mtk_gps_set_irq(nodata_irq, &link->nodata_irq_on, true);
	}
}

static void mtk_gps_mcub_work(struct work_struct *work)
{
	struct mtk_gps_link *link = container_of(work, struct mtk_gps_link, mcub_work);
	int mcub_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_MCUB, GPS_IRQ_L5_MCUB);

	if (!READ_ONCE(link->dsp_on))
		return;

	if (mtk_gps_handle_mcub(link))
		mtk_gps_set_irq(mcub_irq, &link->mcub_irq_on, true);
}

static void mtk_gps_dma_work(struct work_struct *work)
{
	struct mtk_gps_dl *gps = container_of(work, struct mtk_gps_dl, dma_work);
	int ch;

	if (!READ_ONCE(gps->active_links))
		return;

	for (ch = 0; ch < GPS_DMA_CH_NUM; ch++) {
		struct mtk_gps_link *link;
		int data_irq;

		if (!mtk_gps_dma_int_status(ch))
			continue;

		mtk_gps_dma_stop(ch);

		link = &gps->links[ch < GPS_DMA_L5_A2D ? GPS_LINK_L1 : GPS_LINK_L5];
		if (ch == GPS_DMA_L1_A2D || ch == GPS_DMA_L5_A2D) {
			if (link->tx_dma_active) {
				link->tx_dma_active = false;
				mtk_gps_emi_claim(gps, ch, false);
				complete_all(&link->tx_comp);
			}
		} else {
			if (link->rx_dma_active) {
				if (mtk_gps_usrt_has_nodata(link->id))
					mtk_gps_usrt_clear_nodata(link->id);
				mtk_gps_rx_push(link, GPS_DMA_BUF_SIZE);
				link->rx_dma_active = false;
				mtk_gps_emi_claim(gps, ch, false);
				data_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_DATA,
							    GPS_IRQ_L5_DATA);
				if (READ_ONCE(link->dsp_on))
					mtk_gps_set_irq(data_irq, &link->data_irq_on, true);
			}
		}
	}

	if (READ_ONCE(gps->active_links))
		mtk_gps_set_irq(gps->irqs[GPS_IRQ_DMA], &gps->dma_irq_on, true);
}

/* Hard-IRQ handlers: mask level IRQ immediately and defer to ordered wq */
static irqreturn_t mtk_gps_data_isr(int irq, void *data)
{
	struct mtk_gps_link *link = data;

	if (atomic_xchg(&link->data_irq_on, 0))
		disable_irq_nosync(irq);
	atomic_inc(&link->data_irq_count);
	if (READ_ONCE(link->dsp_on))
		queue_work(link->gps->wq, &link->data_work);
	return IRQ_HANDLED;
}

static irqreturn_t mtk_gps_nodata_isr(int irq, void *data)
{
	struct mtk_gps_link *link = data;

	if (atomic_xchg(&link->nodata_irq_on, 0))
		disable_irq_nosync(irq);
	atomic_inc(&link->nodata_irq_count);
	if (READ_ONCE(link->dsp_on))
		queue_work(link->gps->wq, &link->nodata_work);
	return IRQ_HANDLED;
}

static irqreturn_t mtk_gps_mcub_isr(int irq, void *data)
{
	struct mtk_gps_link *link = data;

	if (atomic_xchg(&link->mcub_irq_on, 0))
		disable_irq_nosync(irq);
	atomic_inc(&link->mcub_irq_count);
	if (READ_ONCE(link->dsp_on))
		queue_work(link->gps->wq, &link->mcub_work);
	return IRQ_HANDLED;
}

static irqreturn_t mtk_gps_dma_isr(int irq, void *data)
{
	struct mtk_gps_dl *gps = data;

	if (atomic_xchg(&gps->dma_irq_on, 0))
		disable_irq_nosync(irq);
	atomic_inc(&gps->dma_irq_count);
	if (READ_ONCE(gps->active_links))
		queue_work(gps->wq, &gps->dma_work);
	return IRQ_HANDLED;
}

static void mtk_gps_link_set_irqs(struct mtk_gps_link *link, bool enable)
{
	int data_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_DATA, GPS_IRQ_L5_DATA);
	int nodata_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_NODATA, GPS_IRQ_L5_NODATA);
	int mcub_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_MCUB, GPS_IRQ_L5_MCUB);

	if (enable) {
		mtk_gps_set_irq(nodata_irq, &link->nodata_irq_on, true);
		mtk_gps_set_irq(data_irq, &link->data_irq_on, true);
		mtk_gps_set_irq(mcub_irq, &link->mcub_irq_on, true);
	} else {
		mtk_gps_set_irq(mcub_irq, &link->mcub_irq_on, false);
		mtk_gps_set_irq(data_irq, &link->data_irq_on, false);
		mtk_gps_set_irq(nodata_irq, &link->nodata_irq_on, false);
	}
}

static int mtk_gps_link_power_on_locked(struct mtk_gps_link *link)
{
	struct mtk_gps_dl *gps = link->gps;
	struct arm_smccc_res res;
	enum mtk_gps_dsp_ctrl ctrl;
	unsigned long flags;
	bool woken = false;
	int ret;

	if (link->dsp_on)
		return 0;

	WRITE_ONCE(link->closing, false);
	WRITE_ONCE(link->reset_done, false);
	WRITE_ONCE(link->ramcode_ready, false);
	reinit_completion(&link->reset_comp);
	reinit_completion(&link->ram_comp);
	reinit_completion(&link->reg_read_comp);
	reinit_completion(&link->tx_comp);
	memset(&link->last_reset_mcub, 0, sizeof(link->last_reset_mcub));
	memset(&link->last_ram_mcub, 0, sizeof(link->last_ram_mcub));
	memset(&link->last_reg_mcub, 0, sizeof(link->last_reg_mcub));
	atomic_set(&link->data_irq_count, 0);
	atomic_set(&link->nodata_irq_count, 0);
	atomic_set(&link->mcub_irq_count, 0);
	link->tx_dma_active = false;
	link->rx_dma_active = false;
	link->tx_bytes = 0;

	spin_lock_irqsave(&link->rx_lock, flags);
	kfifo_reset(&link->rx_fifo);
	link->rx_pending = false;
	link->rx_bytes = 0;
	spin_unlock_irqrestore(&link->rx_lock, flags);

	if (gps->active_links == 0) {
		atomic_set(&gps->dma_irq_count, 0);
		mtk_gps_set_atf_power_flag(true);

		ret = mtk_connsys_power_on(gps->connsys, MTK_CONNSYS_RADIO_GPS);
		if (ret) {
			dev_err(gps->dev, "mtk_connsys_power_on(GPS) failed: %d\n",
				ret);
			mtk_gps_set_atf_power_flag(false);
			return ret;
		}
		gps->connsys_on = true;
		mtk_gps_tia2_ctrl(gps, true);
	}

	woken = mtk_gps_wakeup_conninfra(gps, true);
	if (!woken) {
		dev_err(gps->dev, "wakeup conninfra top_off failed\n");
		ret = -EIO;
		goto err_release_conn;
	}

	if (!gps->common_on) {
		ret = mtk_gps_common_on(gps);
		if (ret)
			goto err_sleep_conn;
	}

	ctrl = link->id == GPS_LINK_L1 ? GPS_L1_DSP_ON : GPS_L5_DSP_ON;
	mtk_gps_smc(SMC_GPS_DL_HW_GPS_PWR_STAT_CTRL, ctrl, 0, 0, 0, 0, 0, &res);

	mtk_gps_smc(SMC_GPS_DL_SET_DSP_ON_AND_POLL_ACK, link->id,
		    0, 0, 0, 0, 0, &res);
	if (!res.a0) {
		dev_err(gps->dev, "L%d DSP power-on ACK failed\n",
			link->id == GPS_LINK_L1 ? 1 : 5);
		ret = -EIO;
		goto err_common_off;
	}

	udelay(100);
	/* Configure USRT APB: on=1, dma_mode=1, 1byte_mode=0 (4-byte mode) */
	mtk_gps_smc(SMC_GPS_DL_HW_USRT_CTRL, link->id, 1, 1, 0, 0, 0, &res);

	WRITE_ONCE(link->dsp_on, true);
	WRITE_ONCE(gps->active_links, gps->active_links | BIT(link->id));

	mtk_gps_wakeup_conninfra(gps, false);

	/* Enable shared DMA IRQ on first active link, then link IRQs */
	if (gps->active_links == BIT(link->id))
		mtk_gps_set_irq(gps->irqs[GPS_IRQ_DMA], &gps->dma_irq_on, true);
	mtk_gps_link_set_irqs(link, true);

	return 0;

err_common_off:
	if (gps->active_links == 0)
		mtk_gps_common_off(gps, false);
err_sleep_conn:
	mtk_gps_wakeup_conninfra(gps, false);
err_release_conn:
	if (gps->active_links == 0 && gps->connsys_on) {
		mtk_gps_tia2_ctrl(gps, false);
		mtk_connsys_power_off(gps->connsys, MTK_CONNSYS_RADIO_GPS);
		gps->connsys_on = false;
		mtk_gps_set_atf_power_flag(false);
	}
	return ret;
}

static void mtk_gps_link_power_off_locked(struct mtk_gps_link *link)
{
	struct mtk_gps_dl *gps = link->gps;
	struct arm_smccc_res res;
	enum mtk_gps_dsp_ctrl ctrl;
	enum mtk_gps_dma_ch tx_ch = mtk_gps_tx_ch(link->id);
	enum mtk_gps_dma_ch rx_ch = mtk_gps_rx_ch(link->id);
	unsigned int next_links;
	bool force_adie_off = false;

	if (!link->dsp_on)
		return;

	/* Stop accepting new I/O and wake any blocked readers/writers */
	WRITE_ONCE(link->closing, true);
	WRITE_ONCE(link->dsp_on, false);
	complete_all(&link->reset_comp);
	complete_all(&link->tx_comp);
	wake_up_interruptible_all(&link->rx_wait);

	mtk_gps_link_set_irqs(link, false);
	next_links = gps->active_links & ~BIT(link->id);
	WRITE_ONCE(gps->active_links, next_links);
	if (next_links == 0)
		mtk_gps_set_irq(gps->irqs[GPS_IRQ_DMA], &gps->dma_irq_on, false);

	/* Drain any queued IRQ work before powering hardware off */
	flush_workqueue(gps->wq);

	if (!READ_ONCE(link->reset_done))
		force_adie_off = true;

	mtk_gps_wakeup_conninfra(gps, true);

	if (link->tx_dma_active) {
		mtk_gps_dma_stop(tx_ch);
		link->tx_dma_active = false;
		mtk_gps_emi_claim(gps, tx_ch, false);
	}
	if (link->rx_dma_active) {
		mtk_gps_dma_stop(rx_ch);
		link->rx_dma_active = false;
		mtk_gps_emi_claim(gps, rx_ch, false);
	}

	mtk_gps_smc(SMC_GPS_DL_HW_USRT_CTRL, link->id, 0, 1, 0, 0, 0, &res);
	ctrl = link->id == GPS_LINK_L1 ? GPS_L1_DSP_OFF : GPS_L5_DSP_OFF;
	mtk_gps_smc(SMC_GPS_DL_HW_GPS_PWR_STAT_CTRL, ctrl, 0, 0, 0, 0, 0, &res);
	mtk_gps_smc(SMC_GPS_DL_SET_CFG_DSP_MEM_AND_DSP_OFF, ctrl, link->id,
		    0, 0, 0, 0, &res);

	if (next_links == 0)
		mtk_gps_common_off(gps, force_adie_off);

	mtk_gps_wakeup_conninfra(gps, false);

	if (next_links == 0 && gps->connsys_on) {
		mtk_gps_tia2_ctrl(gps, false);
		mtk_connsys_power_off(gps->connsys, MTK_CONNSYS_RADIO_GPS);
		gps->connsys_on = false;
		mtk_gps_set_atf_power_flag(false);
	}
}

/* Synchronous single-chunk DMA TX (caller holds link->tx_lock) */
static int mtk_gps_link_tx_chunk_locked(struct mtk_gps_link *link,
					const u8 *buf, size_t len)
{
	struct mtk_gps_dl *gps = link->gps;
	enum mtk_gps_dma_ch tx_ch = mtk_gps_tx_ch(link->id);
	void __iomem *dst = mtk_gps_tx_emi(link);
	size_t aligned;
	unsigned long rem;

	if (!len || len > GPS_DMA_BUF_SIZE)
		return -EINVAL;
	if (!READ_ONCE(link->dsp_on) || READ_ONCE(link->closing))
		return -EPIPE;

	/* Wait for DSP ROM RESET_DONE before sending first TX burst */
	if (!READ_ONCE(link->reset_done)) {
		rem = wait_for_completion_interruptible_timeout(
			&link->reset_comp, msecs_to_jiffies(1000));
		if (rem == 0)
			return -ETIMEDOUT;
		if ((long)rem < 0)
			return -ERESTARTSYS;
		if (!READ_ONCE(link->dsp_on) || READ_ONCE(link->closing))
			return -EPIPE;
	}

	aligned = ALIGN(len, 4);
	memcpy_toio(dst, buf, len);
	if (aligned > len)
		memset_io(dst + len, 0, aligned - len);
	mb();

	reinit_completion(&link->tx_comp);
	link->tx_dma_active = true;
	mtk_gps_emi_claim(gps, tx_ch, true);
	mtk_gps_dma_start(tx_ch, 0, GPS_DMA_BUF_SIZE / 4, aligned / 4);

	rem = wait_for_completion_interruptible_timeout(&link->tx_comp,
							msecs_to_jiffies(2000));
	if (rem == 0) {
		dev_warn(gps->dev, "L%d TX DMA timeout (len=%zu)\n",
			 link->id == GPS_LINK_L1 ? 1 : 5, len);
		mtk_gps_dma_stop(tx_ch);
		link->tx_dma_active = false;
		mtk_gps_emi_claim(gps, tx_ch, false);
		return -ETIMEDOUT;
	}
	if ((long)rem < 0) {
		mtk_gps_dma_stop(tx_ch);
		link->tx_dma_active = false;
		mtk_gps_emi_claim(gps, tx_ch, false);
		return -ERESTARTSYS;
	}
	if (!READ_ONCE(link->dsp_on) || READ_ONCE(link->closing))
		return -EPIPE;

	link->tx_bytes += len;
	return 0;
}

/* Character device operations for /dev/gpsdl0 and /dev/gpsdl1 */
static int mtk_gps_cdev_open(struct inode *inode, struct file *filp)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	struct mtk_gps_dl *gps = link->gps;
	int ret;

	guard(mutex)(&gps->lock);
	if (link->open || gps->sleeping)
		return -EBUSY;

	ret = mtk_gps_link_power_on_locked(link);
	if (ret)
		return ret;

	link->open = true;
	return 0;
}

/* Power a link off. With @release its device can be opened again */
static void mtk_gps_link_stop(struct mtk_gps_link *link, bool release)
{
	struct mtk_gps_dl *gps = link->gps;

	/* Signal any concurrent writer to exit before taking tx_lock */
	WRITE_ONCE(link->closing, true);
	complete_all(&link->reset_comp);
	complete_all(&link->tx_comp);
	wake_up_interruptible_all(&link->rx_wait);

	mutex_lock(&link->tx_lock);
	mutex_lock(&gps->lock);
	if (link->open) {
		mtk_gps_link_power_off_locked(link);
		if (release)
			link->open = false;
	}
	mutex_unlock(&gps->lock);
	mutex_unlock(&link->tx_lock);
}

static int mtk_gps_cdev_release(struct inode *inode, struct file *filp)
{
	struct miscdevice *misc = filp->private_data;

	mtk_gps_link_stop(container_of(misc, struct mtk_gps_link, misc), true);
	return 0;
}

/*
 * A deep sleep switches the INFRA, 26 MHz and VCORE supplies off, so GPS must
 * not have power then. This runs before user space freezes: the runtime PM of
 * mtk-connsys still works, and a blocked reader or writer can leave.
 *
 * GPS stays off after the sleep. A client that had it open sees the end of the
 * file, EPOLLHUP and -EPIPE, and has to close and open the device again.
 */
static int mtk_gps_pm_notify(struct notifier_block *nb, unsigned long event,
			     void *unused)
{
	struct mtk_gps_dl *gps = container_of(nb, struct mtk_gps_dl, pm_nb);
	int i;

	switch (event) {
	case PM_SUSPEND_PREPARE:
	case PM_HIBERNATION_PREPARE:
		mutex_lock(&gps->lock);
		gps->sleeping = true;
		mutex_unlock(&gps->lock);
		for (i = 0; i < GPS_LINK_NUM; i++) {
			if (!READ_ONCE(gps->links[i].open))
				continue;
			dev_info(gps->dev, "L%d is open, off for the sleep\n",
				 i == GPS_LINK_L1 ? 1 : 5);
			mtk_gps_link_stop(&gps->links[i], false);
		}
		break;
	case PM_POST_SUSPEND:
	case PM_POST_HIBERNATION:
		mutex_lock(&gps->lock);
		gps->sleeping = false;
		mutex_unlock(&gps->lock);
		break;
	}
	return NOTIFY_DONE;
}

static ssize_t mtk_gps_cdev_read(struct file *filp, char __user *ubuf,
				 size_t count, loff_t *ppos)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	unsigned int copied = 0;
	unsigned long flags;
	bool kick_rx = false;
	int ret;

	if (!count)
		return 0;

	if (mutex_lock_interruptible(&link->rx_read_lock))
		return -ERESTARTSYS;

	for (;;) {
		spin_lock_irqsave(&link->rx_lock, flags);
		if (!kfifo_is_empty(&link->rx_fifo)) {
			spin_unlock_irqrestore(&link->rx_lock, flags);
			break;
		}
		spin_unlock_irqrestore(&link->rx_lock, flags);

		if (!READ_ONCE(link->dsp_on) || READ_ONCE(link->closing)) {
			mutex_unlock(&link->rx_read_lock);
			return 0;
		}
		if (filp->f_flags & O_NONBLOCK) {
			mutex_unlock(&link->rx_read_lock);
			return -EAGAIN;
		}

		ret = wait_event_interruptible(
			link->rx_wait,
			!kfifo_is_empty(&link->rx_fifo) ||
			!READ_ONCE(link->dsp_on) ||
			READ_ONCE(link->closing));
		if (ret) {
			mutex_unlock(&link->rx_read_lock);
			return ret;
		}
	}

	ret = kfifo_to_user(&link->rx_fifo, ubuf, count, &copied);
	mutex_unlock(&link->rx_read_lock);
	if (ret)
		return ret;

	spin_lock_irqsave(&link->rx_lock, flags);
	if (link->rx_pending && kfifo_avail(&link->rx_fifo) >= GPS_DMA_BUF_SIZE) {
		link->rx_pending = false;
		kick_rx = true;
	}
	spin_unlock_irqrestore(&link->rx_lock, flags);

	if (kick_rx && READ_ONCE(link->dsp_on))
		queue_work(link->gps->wq, &link->data_work);

	return copied;
}

static ssize_t mtk_gps_cdev_write(struct file *filp, const char __user *ubuf,
				  size_t count, loff_t *ppos)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	u8 *kbuf;
	size_t sent = 0;
	int ret = 0;

	if (!count)
		return 0;

	kbuf = kmalloc(min_t(size_t, count, GPS_DMA_BUF_SIZE), GFP_KERNEL);
	if (!kbuf)
		return -ENOMEM;

	mutex_lock(&link->tx_lock);
	while (sent < count) {
		size_t chunk = min_t(size_t, count - sent, GPS_DMA_BUF_SIZE);

		if (copy_from_user(kbuf, ubuf + sent, chunk)) {
			ret = -EFAULT;
			break;
		}
		ret = mtk_gps_link_tx_chunk_locked(link, kbuf, chunk);
		if (ret)
			break;
		sent += chunk;
	}
	mutex_unlock(&link->tx_lock);

	kfree(kbuf);
	return sent ? (ssize_t)sent : ret;
}

static __poll_t mtk_gps_cdev_poll(struct file *filp, poll_table *wait)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	__poll_t mask = 0;
	unsigned long flags;

	poll_wait(filp, &link->rx_wait, wait);

	spin_lock_irqsave(&link->rx_lock, flags);
	if (!kfifo_is_empty(&link->rx_fifo))
		mask |= EPOLLIN | EPOLLRDNORM;
	spin_unlock_irqrestore(&link->rx_lock, flags);

	if (READ_ONCE(link->dsp_on) && !READ_ONCE(link->closing))
		mask |= EPOLLOUT | EPOLLWRNORM;
	else
		mask |= EPOLLHUP;

	return mask;
}

static long mtk_gps_cdev_ioctl(struct file *filp, unsigned int cmd,
			       unsigned long arg)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	struct mtk_gps_dl *gps = link->gps;
	struct mtk_gps_mvcd_bootup_info info;
	struct mtk_gps_boot_time bt;
	unsigned long flags;
	bool ok;

	if (!READ_ONCE(link->dsp_on) || READ_ONCE(link->closing))
		return -EFAULT;

	switch (cmd) {
	case GPSDL_IOC_CO_CLOCK_FLAG:
		return gps->is_52m_clock ?
			GPSDL_CLOCK_FLAG_52M_COTMS : GPSDL_CLOCK_FLAG_COTMS;
	case GPSDL_IOC_GET_PLATFORM_CLOCK_FREQ:
		return gps->is_52m_clock ? 1 : 0;
	case GPSDL_IOC_QUERY_STATUS:
		return 0;
	case GPSDL_IOC_TRIGGER_ASSERT:
		dev_warn(gps->dev, "L%d TRIGGER_ASSERT reason=%lu\n",
			 link->id == GPS_LINK_L1 ? 1 : 5, arg);
		return 0;
	case GPSDL_IOC_GPS_HW_SUSPEND:
	case GPSDL_IOC_GPS_HW_RESUME:
	case GPSDL_IOC_GPS_LISTEN_RST_EVT:
		return -EINVAL;
	case GPSDL_IOC_GPS_GET_BOOT_TIME:
		if (!arg)
			return -EINVAL;
		local_irq_save(flags);
		bt.now_time = ktime_get_boottime_ns();
		bt.arch_counter = __arch_counter_get_cntvct();
		local_irq_restore(flags);
		if (copy_to_user((void __user *)arg, &bt, sizeof(bt)))
			return -EFAULT;
		return 0;
	case GPSDL_IOC_GPS_GET_DSP_BOOTUP_INFO:
	case GPSDL_IOC_GPS_GET_CWDSP_BOOTUP_INFO:
		if (!mtk_gps_mvcd_get_bootup_info(link->id,
				cmd == GPSDL_IOC_GPS_GET_CWDSP_BOOTUP_INFO,
				&info))
			return -EFAULT;
		if (copy_to_user((void __user *)arg, &info, sizeof(info)))
			return -EFAULT;
		return 0;
	case GPSDL_IOC_GPS_DSP_MVCD_FRAGEMENT_NO:
	case GPSDL_IOC_GPS_CWDSP_MVCD_FRAGEMENT_NO:
		mutex_lock(&link->tx_lock);
		ok = READ_ONCE(link->dsp_on) &&
		     mtk_gps_mvcd_send_fragment(link->id,
				cmd == GPSDL_IOC_GPS_CWDSP_MVCD_FRAGEMENT_NO,
				(u32)arg);
		mutex_unlock(&link->tx_lock);
		return ok ? 0 : -EFAULT;
	default:
		return -EFAULT;
	}
}

static const struct file_operations mtk_gps_cdev_fops = {
	.owner = THIS_MODULE,
	.open = mtk_gps_cdev_open,
	.release = mtk_gps_cdev_release,
	.read = mtk_gps_cdev_read,
	.write = mtk_gps_cdev_write,
	.poll = mtk_gps_cdev_poll,
	.unlocked_ioctl = mtk_gps_cdev_ioctl,
	.compat_ioctl = mtk_gps_cdev_ioctl,
};

/*
 * Debugfs proof interface: /sys/kernel/debug/mtk_gps_dl/probe_test
 *
 * Powers on GPS L1 in DMA mode, checks hardware IDs and EMI remapping,
 * verifies DSP ROM RESET_DONE over MCUB + SPI 606, queries TF-A MVCD
 * bootup info, reads TCXO_MS counter delta and MT6637 A-die SPI CRs,
 * tests a 4-byte TX DMA transfer over SPI 610, and ALWAYS powers GPS
 * completely off before returning.
 */
static int mtk_gps_probe_test_show(struct seq_file *s, void *unused)
{
	struct mtk_gps_dl *gps = s->private;
	struct mtk_gps_link *l1 = &gps->links[GPS_LINK_L1];
	struct mtk_gps_mvcd_bootup_info mvcd_l1 = {}, mvcd_l5 = {};
	static const u8 zero4[4] = { 0, 0, 0, 0 };
	u32 bgf_ver, bgf_cfg, top_pwr, clkgen1, l1_pwr_on, l1_pwr_off;
	u32 tcxo_h1, tcxo_l1, tcxo_h2, tcxo_l2, ms1, ms2;
	u32 usrt_ctrl, usrt_sta, a2d_flag, spi_a10 = 0, spi_500 = 0, spi_518 = 0;
	int spi_r1, spi_r2, spi_r3, req_ret, tx_ret, ret;
	bool has_mvcd_l1, has_mvcd_l5;
	unsigned long j;

	guard(mutex)(&gps->lock);

	if (gps->active_links || gps->sleeping) {
		seq_puts(s, "error: GPS link already open, or a sleep starts\n");
		return 0;
	}

	seq_puts(s, "=== MT6897 GPS hardware proof ===\n");
	ret = mtk_gps_link_power_on_locked(l1);
	seq_printf(s, "power_on_ret: %d\n", ret);
	if (ret)
		return 0;

	/* Hold conninfra awake while reading GPS MMIO and A-die SPI */
	if (!mtk_gps_wakeup_conninfra(gps, true)) {
		seq_puts(s, "error: wakeup conninfra before MMIO read failed\n");
		mtk_gps_link_power_off_locked(l1);
		return 0;
	}

	bgf_ver = mtk_gps_reg_read(gps, GPS_CFG_BGF_IP_VERSION);
	bgf_cfg = mtk_gps_reg_read(gps, GPS_CFG_BGF_IP_CONFIG);
	top_pwr = mtk_gps_reg_read(gps, GPS_CFG_ON_TOP_OFF_PWR_CTL);
	clkgen1 = mtk_gps_reg_read(gps, GPS_CFG_CLKGEN1_CTL);
	l1_pwr_on = mtk_gps_reg_read(gps, GPS_CFG_ON_L1_SLP_PWR_CTL);
	usrt_ctrl = mtk_gps_reg_read(gps, mtk_gps_usrt_base(GPS_LINK_L1) + GPS_USRT_APB_CTRL);
	usrt_sta = mtk_gps_reg_read(gps, mtk_gps_usrt_base(GPS_LINK_L1) + GPS_USRT_APB_STA);

	seq_printf(s, "clock_freq:     %s MHz (co_clock_flag=%#x)\n",
		   gps->is_52m_clock ? "52" : "26",
		   gps->is_52m_clock ? GPSDL_CLOCK_FLAG_52M_COTMS : GPSDL_CLOCK_FLAG_COTMS);
	seq_printf(s, "emi_remap:      mcu=%#x gps_before=%#x gps_after=%#x emi_phys=%pa\n",
		   gps->hw_mcu_remap, gps->hw_gps_remap_before,
		   gps->hw_gps_remap_after, &gps->emi_phys);
	seq_printf(s, "conn_infra_ver: %#010x (expected %#010x)\n",
		   gps->conn_infra_ver, MT6897_CONN_INFRA_VER);
	seq_printf(s, "bgf_ip_version: %#010x (expected %#010x)\n",
		   bgf_ver, MT6897_BGF_IP_VER);
	seq_printf(s, "bgf_ip_config:  %#010x\n", bgf_cfg);
	seq_printf(s, "gps_top_off_cs: %#010x (low nibble 0x2 = ACTIVE)\n", top_pwr);
	seq_printf(s, "gps_clkgen1:    %#010x\n", clkgen1);
	seq_printf(s, "gps_l1_slp_ctl: %#010x (low nibble 0x4 = ON)\n", l1_pwr_on);
	seq_printf(s, "l1_usrt_ctrl:   %#010x\n", usrt_ctrl);
	seq_printf(s, "l1_usrt_sta:    %#010x\n", usrt_sta);

	/* Read GPS_AON_TOP TCXO millisecond counter twice, 25 ms apart */
	tcxo_h1 = mtk_gps_reg_read(gps, GPS_AON_TOP_TCXO_MS_H);
	tcxo_l1 = mtk_gps_reg_read(gps, GPS_AON_TOP_TCXO_MS_L);
	ms1 = (tcxo_l1 & 0xffffU) | ((tcxo_h1 & 0xffffU) << 16);

	/* Wait up to 300 ms for DSP ROM RESET_DONE via MCUB IRQ */
	j = wait_for_completion_timeout(&l1->reset_comp, msecs_to_jiffies(300));
	if (!READ_ONCE(l1->reset_done))
		mtk_gps_handle_mcub(l1);

	msleep(25);
	tcxo_h2 = mtk_gps_reg_read(gps, GPS_AON_TOP_TCXO_MS_H);
	tcxo_l2 = mtk_gps_reg_read(gps, GPS_AON_TOP_TCXO_MS_L);
	ms2 = (tcxo_l2 & 0xffffU) | ((tcxo_h2 & 0xffffU) << 16);

	seq_printf(s, "tcxo_ms:        %u -> %u (delta %u, raw1=%#x/%#x raw2=%#x/%#x)\n",
		   ms1, ms2, ms2 - ms1, tcxo_h1, tcxo_l1, tcxo_h2, tcxo_l2);
	seq_printf(s, "l1_mcub_irqs:   %d\n", atomic_read(&l1->mcub_irq_count));
	seq_printf(s, "l1_reset_done:  %d (wait_rem=%lu, flag=%#06x d0=%#06x d1=%#06x)\n",
		   READ_ONCE(l1->reset_done), j,
		   l1->last_reset_mcub.flag, l1->last_reset_mcub.dat0,
		   l1->last_reset_mcub.dat1);

	/* Check whether ATF holds the DSP RAM image metadata (MVCD) */
	has_mvcd_l1 = mtk_gps_mvcd_get_bootup_info(GPS_LINK_L1, false, &mvcd_l1);
	has_mvcd_l5 = mtk_gps_mvcd_get_bootup_info(GPS_LINK_L5, false, &mvcd_l5);
	seq_printf(s, "mvcd_l1_atf:    %d (frags=%u size=%u start=%#x exec=%#x key=%#x)\n",
		   has_mvcd_l1, mvcd_l1.frag_num, mvcd_l1.code_size,
		   mvcd_l1.start_addr, mvcd_l1.exec_addr, mvcd_l1.cipher_key);
	seq_printf(s, "mvcd_l5_atf:    %d (frags=%u size=%u start=%#x exec=%#x key=%#x)\n",
		   has_mvcd_l5, mvcd_l5.frag_num, mvcd_l5.code_size,
		   mvcd_l5.start_addr, mvcd_l5.exec_addr, mvcd_l5.cipher_key);

	/* Test MCUB DSP register read request */
	a2d_flag = mtk_gps_get_mcub_a2d(GPS_LINK_L1);
	reinit_completion(&l1->reg_read_comp);
	req_ret = mtk_gps_mcub_dsp_read_req(GPS_LINK_L1, 0x9ff0);
	j = wait_for_completion_timeout(&l1->reg_read_comp, msecs_to_jiffies(100));
	if (j == 0)
		mtk_gps_handle_mcub(l1);
	seq_printf(s, "mcub_reg_rd_pc: a2d_before=%#x req_ret=%d wait_rem=%lu flag=%#06x d0=%#06x d1=%#06x\n",
		   a2d_flag, req_ret, j,
		   l1->last_reg_mcub.flag, l1->last_reg_mcub.dat0,
		   l1->last_reg_mcub.dat1);

	/* Read MT6637 A-die GPS/TOP diagnostic CRs via CONNSYS ATF SPI */
	spi_r1 = mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_TOP, 0xA10, &spi_a10);
	spi_r2 = mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_GPS, 0x500, &spi_500);
	spi_r3 = mtk_gps_connsys_spi_read(gps, CONNSYS_SYS_SPI_GPS, 0x518, &spi_518);
	seq_printf(s, "adie_spi:       TOP[0xA10]=%#x(ret=%d) GPS[0x500]=%#x(ret=%d) GPS[0x518]=%#x(ret=%d)\n",
		   spi_a10, spi_r1, spi_500, spi_r2, spi_518, spi_r3);

	mtk_gps_wakeup_conninfra(gps, false);

	/* Verify L1 TX DMA over GPS EMI + SPI 610 DMA IRQ right before power-off */
	mutex_lock(&l1->tx_lock);
	tx_ret = mtk_gps_link_tx_chunk_locked(l1, zero4, sizeof(zero4));
	mutex_unlock(&l1->tx_lock);
	msleep(10);
	seq_printf(s, "tx_dma_test:    ret=%d dma_irqs=%d data_irqs=%d nodata_irqs=%d tx_bytes=%llu rx_bytes=%llu\n",
		   tx_ret, atomic_read(&gps->dma_irq_count),
		   atomic_read(&l1->data_irq_count),
		   atomic_read(&l1->nodata_irq_count),
		   l1->tx_bytes, l1->rx_bytes);

	/* Power off L1 DSP and GPS common cleanly */
	mtk_gps_link_power_off_locked(l1);

	l1_pwr_off = gps->active_links;
	seq_printf(s, "power_off:      done (active_links=%#x common_on=%d connsys_on=%d emi_mask=%#x)\n",
		   l1_pwr_off, gps->common_on, gps->connsys_on, gps->emi_usage_mask);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(mtk_gps_probe_test);

static int mtk_gps_status_show(struct seq_file *s, void *unused)
{
	struct mtk_gps_dl *gps = s->private;
	struct mtk_gps_link *l1 = &gps->links[GPS_LINK_L1];
	struct mtk_gps_link *l5 = &gps->links[GPS_LINK_L5];

	guard(mutex)(&gps->lock);
	seq_printf(s, "active_links: %#x\n", gps->active_links);
	seq_printf(s, "common_on:    %d\n", gps->common_on);
	seq_printf(s, "connsys_on:   %d\n", gps->connsys_on);
	seq_printf(s, "clock_freq:   %s MHz\n", gps->is_52m_clock ? "52" : "26");
	seq_printf(s, "conn_ver:     %#010x\n", gps->conn_infra_ver);
	seq_printf(s, "emi_phys:     %pa (size=%#x, mask=%#x)\n",
		   &gps->emi_phys, gps->emi_size, gps->emi_usage_mask);
	seq_printf(s, "dma_irq:      %d (count=%d)\n",
		   gps->irqs[GPS_IRQ_DMA], atomic_read(&gps->dma_irq_count));
	seq_printf(s, "l1:           reset=%d ram=%d mcub=%d data=%d nodata=%d tx=%llu rx=%llu\n",
		   READ_ONCE(l1->reset_done), READ_ONCE(l1->ramcode_ready),
		   atomic_read(&l1->mcub_irq_count),
		   atomic_read(&l1->data_irq_count),
		   atomic_read(&l1->nodata_irq_count),
		   l1->tx_bytes, l1->rx_bytes);
	seq_printf(s, "l5:           reset=%d ram=%d mcub=%d data=%d nodata=%d tx=%llu rx=%llu\n",
		   READ_ONCE(l5->reset_done), READ_ONCE(l5->ramcode_ready),
		   atomic_read(&l5->mcub_irq_count),
		   atomic_read(&l5->data_irq_count),
		   atomic_read(&l5->nodata_irq_count),
		   l5->tx_bytes, l5->rx_bytes);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(mtk_gps_status);

static void __iomem *mtk_gps_ioremap_byname(struct platform_device *pdev,
					    const char *name, bool required)
{
	struct resource *res;
	void __iomem *base;

	/*
	 * Use devm_ioremap() without claiming the region because
	 * conn_infra_base (0x18000000) overlaps consys/wifi/bluetooth.
	 */
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, name);
	if (!res) {
		if (required)
			dev_err(&pdev->dev, "missing reg %s\n", name);
		return NULL;
	}

	base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (!base)
		dev_err(&pdev->dev, "ioremap %s (%pR) failed\n", name, res);
	return base;
}

static int mtk_gps_dl_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_gps_dl *gps;
	phys_addr_t connsys_emi = 0;
	u32 connsys_emi_size = 0;
	int i, ret;

	gps = devm_kzalloc(dev, sizeof(*gps), GFP_KERNEL);
	if (!gps)
		return -ENOMEM;

	gps->dev = dev;
	spin_lock_init(&gps->emi_lock);
	INIT_WORK(&gps->dma_work, mtk_gps_dma_work);
	atomic_set(&gps->dma_irq_on, 0);
	atomic_set(&gps->dma_irq_count, 0);

	ret = devm_mutex_init(dev, &gps->lock);
	if (ret)
		return ret;

	gps->wq = alloc_ordered_workqueue("mtk_gps_dl", 0);
	if (!gps->wq)
		return -ENOMEM;

	gps->connsys = devm_mtk_connsys_get(dev);
	if (IS_ERR(gps->connsys)) {
		ret = dev_err_probe(dev, PTR_ERR(gps->connsys),
				    "failed to get mtk_connsys\n");
		goto err_wq;
	}

	mtk_connsys_get_emi(gps->connsys, &connsys_emi, &connsys_emi_size);
	gps->emi_phys = connsys_emi + connsys_emi_size;
	gps->emi_size = GPS_EMI_SIZE;

	mtk_gps_detect_clock_freq(gps);

	gps->conn_infra_base = mtk_gps_ioremap_byname(pdev, "conn_infra_base", true);
	gps->conn_gps_base = mtk_gps_ioremap_byname(pdev, "conn_gps_base", true);
	if (!gps->conn_infra_base || !gps->conn_gps_base) {
		ret = -EINVAL;
		goto err_wq;
	}

	gps->status_dummy_cr = mtk_gps_ioremap_byname(pdev, "status_dummy_cr", false);
	gps->tia2_gps_on = mtk_gps_ioremap_byname(pdev, "tia2_gps_on", false);
	gps->tia2_gps_rc_sel = mtk_gps_ioremap_byname(pdev, "tia2_gps_rc_sel", false);
	gps->tia2_gps_debug = mtk_gps_ioremap_byname(pdev, "tia2_gps_debug", false);

	for (i = 0; i < GPS_IRQ_NUM; i++) {
		gps->irqs[i] = platform_get_irq_optional(pdev, i);
		if (gps->irqs[i] < 0)
			gps->irqs[i] = 0;
	}

	for (i = 0; i < GPS_LINK_NUM; i++) {
		struct mtk_gps_link *link = &gps->links[i];

		link->gps = gps;
		link->id = i;
		ret = devm_mutex_init(dev, &link->tx_lock);
		if (ret)
			goto err_fifos;
		ret = devm_mutex_init(dev, &link->rx_read_lock);
		if (ret)
			goto err_fifos;
		spin_lock_init(&link->rx_lock);
		init_waitqueue_head(&link->rx_wait);
		init_completion(&link->tx_comp);
		init_completion(&link->reset_comp);
		init_completion(&link->ram_comp);
		init_completion(&link->reg_read_comp);
		INIT_WORK(&link->data_work, mtk_gps_data_work);
		INIT_WORK(&link->nodata_work, mtk_gps_nodata_work);
		INIT_WORK(&link->mcub_work, mtk_gps_mcub_work);
		atomic_set(&link->data_irq_on, 0);
		atomic_set(&link->nodata_irq_on, 0);
		atomic_set(&link->mcub_irq_on, 0);
		atomic_set(&link->data_irq_count, 0);
		atomic_set(&link->nodata_irq_count, 0);
		atomic_set(&link->mcub_irq_count, 0);

		link->rx_bounce = devm_kmalloc(dev, GPS_DMA_BUF_SIZE, GFP_KERNEL);
		if (!link->rx_bounce) {
			ret = -ENOMEM;
			goto err_fifos;
		}
		ret = kfifo_alloc(&link->rx_fifo, GPS_RX_FIFO_SIZE, GFP_KERNEL);
		if (ret)
			goto err_fifos;
	}

	/* Request all 7 IRQs disabled initially (unmasked on link power-on) */
	for (i = 0; i < GPS_LINK_NUM; i++) {
		struct mtk_gps_link *link = &gps->links[i];
		int data_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_DATA, GPS_IRQ_L5_DATA);
		int nodata_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_NODATA, GPS_IRQ_L5_NODATA);
		int mcub_irq = mtk_gps_link_irq(link, GPS_IRQ_L1_MCUB, GPS_IRQ_L5_MCUB);

		if (data_irq > 0) {
			ret = devm_request_irq(dev, data_irq, mtk_gps_data_isr,
					       IRQF_TRIGGER_HIGH | IRQF_NO_AUTOEN,
					       mtk_gps_irq_names[i == GPS_LINK_L1 ?
								 GPS_IRQ_L1_DATA : GPS_IRQ_L5_DATA],
					       link);
			if (ret)
				goto err_fifos;
		}
		if (nodata_irq > 0) {
			ret = devm_request_irq(dev, nodata_irq, mtk_gps_nodata_isr,
					       IRQF_TRIGGER_HIGH | IRQF_NO_AUTOEN,
					       mtk_gps_irq_names[i == GPS_LINK_L1 ?
								 GPS_IRQ_L1_NODATA : GPS_IRQ_L5_NODATA],
					       link);
			if (ret)
				goto err_fifos;
		}
		if (mcub_irq > 0) {
			ret = devm_request_irq(dev, mcub_irq, mtk_gps_mcub_isr,
					       IRQF_TRIGGER_HIGH | IRQF_NO_AUTOEN,
					       mtk_gps_irq_names[i == GPS_LINK_L1 ?
								 GPS_IRQ_L1_MCUB : GPS_IRQ_L5_MCUB],
					       link);
			if (ret)
				goto err_fifos;
		}
	}

	if (gps->irqs[GPS_IRQ_DMA] > 0) {
		ret = devm_request_irq(dev, gps->irqs[GPS_IRQ_DMA],
				       mtk_gps_dma_isr,
				       IRQF_TRIGGER_HIGH | IRQF_NO_AUTOEN,
				       mtk_gps_irq_names[GPS_IRQ_DMA], gps);
		if (ret)
			goto err_fifos;
	}

	gps->links[GPS_LINK_L1].misc.minor = MISC_DYNAMIC_MINOR;
	gps->links[GPS_LINK_L1].misc.name = "gpsdl0";
	gps->links[GPS_LINK_L1].misc.fops = &mtk_gps_cdev_fops;
	gps->links[GPS_LINK_L1].misc.parent = dev;

	gps->links[GPS_LINK_L5].misc.minor = MISC_DYNAMIC_MINOR;
	gps->links[GPS_LINK_L5].misc.name = "gpsdl1";
	gps->links[GPS_LINK_L5].misc.fops = &mtk_gps_cdev_fops;
	gps->links[GPS_LINK_L5].misc.parent = dev;

	gps->pm_nb.notifier_call = mtk_gps_pm_notify;
	ret = register_pm_notifier(&gps->pm_nb);
	if (ret)
		goto err_fifos;

	ret = misc_register(&gps->links[GPS_LINK_L1].misc);
	if (ret)
		goto err_pm;

	ret = misc_register(&gps->links[GPS_LINK_L5].misc);
	if (ret) {
		misc_deregister(&gps->links[GPS_LINK_L1].misc);
		goto err_pm;
	}

	gps->dbgfs_dir = debugfs_create_dir("mtk_gps_dl", NULL);
	debugfs_create_file("probe_test", 0400, gps->dbgfs_dir, gps,
			    &mtk_gps_probe_test_fops);
	debugfs_create_file("status", 0444, gps->dbgfs_dir, gps,
			    &mtk_gps_status_fops);

	platform_set_drvdata(pdev, gps);
	dev_info(dev,
		 "probed (emi=%pa, clk=%sM, l1_irqs=%d/%d/%d, dma_irq=%d)\n",
		 &gps->emi_phys, gps->is_52m_clock ? "52" : "26",
		 gps->irqs[GPS_IRQ_L1_DATA], gps->irqs[GPS_IRQ_L1_NODATA],
		 gps->irqs[GPS_IRQ_L1_MCUB], gps->irqs[GPS_IRQ_DMA]);
	return 0;

err_pm:
	unregister_pm_notifier(&gps->pm_nb);
err_fifos:
	for (i = 0; i < GPS_LINK_NUM; i++)
		kfifo_free(&gps->links[i].rx_fifo);
err_wq:
	destroy_workqueue(gps->wq);
	return ret;
}

static void mtk_gps_dl_remove(struct platform_device *pdev)
{
	struct mtk_gps_dl *gps = platform_get_drvdata(pdev);
	int i;

	unregister_pm_notifier(&gps->pm_nb);
	debugfs_remove_recursive(gps->dbgfs_dir);

	for (i = 0; i < GPS_LINK_NUM; i++)
		misc_deregister(&gps->links[i].misc);

	mutex_lock(&gps->lock);
	for (i = 0; i < GPS_LINK_NUM; i++) {
		if (gps->links[i].dsp_on)
			mtk_gps_link_power_off_locked(&gps->links[i]);
		gps->links[i].open = false;
	}
	mutex_unlock(&gps->lock);

	destroy_workqueue(gps->wq);
	for (i = 0; i < GPS_LINK_NUM; i++)
		kfifo_free(&gps->links[i].rx_fifo);
	if (gps->emi_base)
		iounmap(gps->emi_base);
}

static const struct of_device_id mtk_gps_dl_of_match[] = {
	{ .compatible = "mediatek,mt6897-gps" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, mtk_gps_dl_of_match);

static struct platform_driver mtk_gps_dl_driver = {
	.probe = mtk_gps_dl_probe,
	.remove = mtk_gps_dl_remove,
	.driver = {
		.name = "mtk-gps-dl",
		.of_match_table = mtk_gps_dl_of_match,
	},
};
module_platform_driver(mtk_gps_dl_driver);

MODULE_DESCRIPTION("MediaTek MT6897 GNSS data-link driver");
MODULE_LICENSE("GPL");
