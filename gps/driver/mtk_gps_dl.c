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

#include <linux/arm-smccc.h>
#include <linux/atomic.h>
#include <linux/bits.h>
#include <linux/completion.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/soc/mediatek/mtk-connsys.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>
#include <linux/uaccess.h>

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
	SMC_GPS_DL_HW_GET_MCUB_A2D_FLAG = 0x17,
	SMC_GPS_DL_HW_MCUB_DSP_READ_REQUEST = 0x18,
	SMC_GPS_DL_HW_USRT_HAS_SET_NODATA_FLAG = 0x19,
	SMC_GPS_DL_HW_USRT_CLEAR_NODATA_IRQ = 0x1a,
	SMC_GPS_DL_HW_USRT_IRQ_ENABLE = 0x1d,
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

/* MCUB D2A flags */
#define GPS_MCUB_D2AF_RAMCODE_READY		BIT(0)
#define GPS_MCUB_D2AF_REG_READ_READY		BIT(1)
#define GPS_MCUB_D2AF_REQUEST_MCU_ACTION	BIT(2)
#define GPS_MCUB_D2AF_RESET_DONE		BIT(3)

/* USRT APB_STA bits */
#define GPS_USRT_STA_TX_IND			BIT(3)

/* TIA2 RC select mask cleared while GPS is active */
#define GPS_TIA2_RC_SEL_MASK			0x00033333U

/* Compatible userspace ioctl numbers from gps_each_device.c */
#define GPSDL_IOC_CO_CLOCK_FLAG			11
#define GPSDL_IOC_GPS_GET_DSP_BOOTUP_INFO	23
#define GPSDL_IOC_GPS_GET_CWDSP_BOOTUP_INFO	24
#define GPSDL_IOC_GPS_DSP_MVCD_FRAGEMENT_NO	25
#define GPSDL_IOC_GPS_CWDSP_MVCD_FRAGEMENT_NO	26

#define GPSDL_CLOCK_FLAG_COTMS			0x21
#define GPS_MVCD_MAX_FRAGS			256
#define GPS_EMI_DMA_SIZE			SZ_64K

struct mtk_gps_mvcd_bootup_info {
	u32 code_size;
	u32 start_addr;
	u32 exec_addr;
	u32 cipher_key;
	u32 frag_num;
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
	bool reset_done;
	atomic_t mcub_irq_on;
	atomic_t mcub_irq_count;
	struct completion reset_comp;
	struct completion reg_read_comp;
	struct mtk_gps_mcub_info last_reset_mcub;
	struct mtk_gps_mcub_info last_reg_mcub;
};

struct mtk_gps_dl {
	struct device *dev;
	struct mtk_connsys *connsys;
	struct mutex lock;

	void __iomem *conn_infra_base;
	void __iomem *conn_gps_base;
	void __iomem *status_dummy_cr;
	void __iomem *tia2_gps_on;
	void __iomem *tia2_gps_rc_sel;
	void __iomem *tia2_gps_debug;

	void *dma_cpu;
	dma_addr_t dma_phys;

	int irqs[GPS_IRQ_NUM];
	u32 conn_infra_ver;
	u32 saved_tia2_rc_sel;
	bool tia2_rc_sel_saved;
	bool common_on;
	bool connsys_on;
	unsigned int active_links;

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

static int mtk_gps_common_on(struct mtk_gps_dl *gps)
{
	struct arm_smccc_res res;
	u32 emi_msb;

	/* Wait 3T 32k clock (~200 us) after waking conninfra top_off */
	udelay(200);

	mtk_gps_smc(SMC_GPS_COMMON_ON_PART1, 0, 0, 0, 0, 0, 0, &res);
	if ((int)res.a0 == -1) {
		dev_err(gps->dev, "GPS common_on part1 failed (%ld)\n",
			(long)res.a0);
		return -EIO;
	}
	gps->conn_infra_ver = (u32)res.a1;
	dev_info(gps->dev, "common_on part1 ok, conn_infra_ver=%#010x\n",
		 gps->conn_infra_ver);

	emi_msb = (u32)((gps->dma_phys & ~0xffffULL) >> 16);
	mtk_gps_smc(SMC_GPS_COMMON_ON_PART2, emi_msb, 0, 0, 0, 0, 0, &res);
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

	/* Release EMI usage */
	mtk_gps_smc(SMC_GPS_SW_REQUEST_EMI_USAGE, 0, 0, 0, 0, 0, 0, &res);

	/* Part 3: release L1 infra request and disable GPS function / BGF */
	mtk_gps_smc(SMC_GPS_COMMON_OFF_PART3, 0, 0, 0, 0, 0, 0, &res);

	gps->common_on = false;
	return ret;
}

static bool mtk_gps_handle_mcub(struct mtk_gps_link *link)
{
	struct mtk_gps_dl *gps = link->gps;
	struct mtk_gps_mcub_info info;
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

		dev_info(gps->dev, "L%d MCUB d2a flag=%#06x d0=%#06x d1=%#06x\n",
			 link->id == GPS_LINK_L1 ? 1 : 5,
			 info.flag, info.dat0, info.dat1);

		if (info.flag & GPS_MCUB_D2AF_RESET_DONE) {
			link->last_reset_mcub = info;
			link->reset_done = true;
			complete_all(&link->reset_comp);
		}
		if (info.flag & GPS_MCUB_D2AF_REG_READ_READY) {
			link->last_reg_mcub = info;
			complete_all(&link->reg_read_comp);
		}
	}
	return true;
}

static irqreturn_t mtk_gps_mcub_irq_thread(int irq, void *data)
{
	struct mtk_gps_link *link = data;

	atomic_inc(&link->mcub_irq_count);
	if (!READ_ONCE(link->dsp_on) || !mtk_gps_handle_mcub(link)) {
		if (atomic_xchg(&link->mcub_irq_on, 0))
			disable_irq_nosync(irq);
	}
	return IRQ_HANDLED;
}

static int mtk_gps_link_mcub_irq(struct mtk_gps_link *link)
{
	return link->gps->irqs[link->id == GPS_LINK_L1 ?
			       GPS_IRQ_L1_MCUB : GPS_IRQ_L5_MCUB];
}

static void mtk_gps_link_set_mcub_irq(struct mtk_gps_link *link, bool enable)
{
	int irq = mtk_gps_link_mcub_irq(link);

	if (irq <= 0)
		return;

	if (enable) {
		if (!atomic_xchg(&link->mcub_irq_on, 1))
			enable_irq(irq);
	} else {
		if (atomic_xchg(&link->mcub_irq_on, 0))
			disable_irq(irq);
	}
}

static int mtk_gps_link_power_on_locked(struct mtk_gps_link *link)
{
	struct mtk_gps_dl *gps = link->gps;
	struct arm_smccc_res res;
	enum mtk_gps_dsp_ctrl ctrl;
	bool woken = false;
	int ret;

	if (link->dsp_on)
		return 0;

	reinit_completion(&link->reset_comp);
	reinit_completion(&link->reg_read_comp);
	link->reset_done = false;
	memset(&link->last_reset_mcub, 0, sizeof(link->last_reset_mcub));
	memset(&link->last_reg_mcub, 0, sizeof(link->last_reg_mcub));
	atomic_set(&link->mcub_irq_count, 0);

	if (gps->active_links == 0) {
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
	/* Configure USRT APB (4-byte mode, DMA disabled for PIO / safe proof) */
	mtk_gps_smc(SMC_GPS_DL_HW_USRT_CTRL, link->id, 1, 0, 0, 0, 0, &res);

	WRITE_ONCE(link->dsp_on, true);
	gps->active_links |= BIT(link->id);

	mtk_gps_wakeup_conninfra(gps, false);

	/* Unmask MCUB IRQ to receive DSP RESET_DONE */
	mtk_gps_link_set_mcub_irq(link, true);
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
	bool force_adie_off = false;

	if (!link->dsp_on)
		return;

	mtk_gps_link_set_mcub_irq(link, false);
	WRITE_ONCE(link->dsp_on, false);
	gps->active_links &= ~BIT(link->id);

	if (!link->reset_done)
		force_adie_off = true;

	mtk_gps_wakeup_conninfra(gps, true);

	mtk_gps_smc(SMC_GPS_DL_HW_USRT_CTRL, link->id, 0, 0, 0, 0, 0, &res);
	ctrl = link->id == GPS_LINK_L1 ? GPS_L1_DSP_OFF : GPS_L5_DSP_OFF;
	mtk_gps_smc(SMC_GPS_DL_HW_GPS_PWR_STAT_CTRL, ctrl, 0, 0, 0, 0, 0, &res);
	mtk_gps_smc(SMC_GPS_DL_SET_CFG_DSP_MEM_AND_DSP_OFF, ctrl, link->id,
		    0, 0, 0, 0, &res);

	if (gps->active_links == 0)
		mtk_gps_common_off(gps, force_adie_off);

	mtk_gps_wakeup_conninfra(gps, false);

	if (gps->active_links == 0 && gps->connsys_on) {
		mtk_gps_tia2_ctrl(gps, false);
		mtk_connsys_power_off(gps->connsys, MTK_CONNSYS_RADIO_GPS);
		gps->connsys_on = false;
		mtk_gps_set_atf_power_flag(false);
	}
}

/* Character device operations for /dev/gpsdl0 and /dev/gpsdl1 */
static int mtk_gps_cdev_open(struct inode *inode, struct file *filp)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	struct mtk_gps_dl *gps = link->gps;
	int ret;

	guard(mutex)(&gps->lock);
	if (link->open)
		return -EBUSY;

	ret = mtk_gps_link_power_on_locked(link);
	if (ret)
		return ret;

	link->open = true;
	return 0;
}

static int mtk_gps_cdev_release(struct inode *inode, struct file *filp)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	struct mtk_gps_dl *gps = link->gps;

	guard(mutex)(&gps->lock);
	if (link->open) {
		mtk_gps_link_power_off_locked(link);
		link->open = false;
	}
	return 0;
}

static long mtk_gps_cdev_ioctl(struct file *filp, unsigned int cmd,
			       unsigned long arg)
{
	struct miscdevice *misc = filp->private_data;
	struct mtk_gps_link *link = container_of(misc, struct mtk_gps_link, misc);
	struct mtk_gps_dl *gps = link->gps;
	struct mtk_gps_mvcd_bootup_info info;

	guard(mutex)(&gps->lock);
	if (!link->open)
		return -EFAULT;

	switch (cmd) {
	case GPSDL_IOC_CO_CLOCK_FLAG:
		return GPSDL_CLOCK_FLAG_COTMS;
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
		if (!mtk_gps_mvcd_send_fragment(link->id,
				cmd == GPSDL_IOC_GPS_CWDSP_MVCD_FRAGEMENT_NO,
				(u32)arg))
			return -EFAULT;
		return 0;
	default:
		return -ENOTTY;
	}
}

static const struct file_operations mtk_gps_cdev_fops = {
	.owner = THIS_MODULE,
	.open = mtk_gps_cdev_open,
	.release = mtk_gps_cdev_release,
	.unlocked_ioctl = mtk_gps_cdev_ioctl,
	.compat_ioctl = mtk_gps_cdev_ioctl,
};

/*
 * Debugfs proof interface: /sys/kernel/debug/mtk_gps_dl/probe_test
 *
 * Powers on GPS L1, verifies hardware identity registers, checks DSP ROM
 * boot response over MCUB + SPI 606 IRQ, queries ATF MVCD bootup info,
 * tests a DSP register read request over MCUB, reads TCXO_MS counter delta
 * and MT6637 A-die GPS RF CRs, and ALWAYS powers GPS completely off before
 * returning.
 */
static int mtk_gps_probe_test_show(struct seq_file *s, void *unused)
{
	struct mtk_gps_dl *gps = s->private;
	struct mtk_gps_link *l1 = &gps->links[GPS_LINK_L1];
	struct mtk_gps_mvcd_bootup_info mvcd_l1 = {}, mvcd_l5 = {};
	u32 bgf_ver, bgf_cfg, top_pwr, clkgen1, l1_pwr_on, l1_pwr_off;
	u32 tcxo_h1, tcxo_l1, tcxo_h2, tcxo_l2, ms1, ms2;
	u32 usrt_ctrl, usrt_sta, a2d_flag, spi_a10 = 0, spi_500 = 0, spi_518 = 0;
	int spi_r1, spi_r2, spi_r3, req_ret, ret;
	bool has_mvcd_l1, has_mvcd_l5;
	unsigned long j;

	guard(mutex)(&gps->lock);

	if (gps->active_links) {
		seq_puts(s, "error: GPS link already open\n");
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
	if (!l1->reset_done) {
		/* Also poll MCUB once in case IRQ fired before unmask or was missed */
		mtk_gps_handle_mcub(l1);
	}

	msleep(25);
	tcxo_h2 = mtk_gps_reg_read(gps, GPS_AON_TOP_TCXO_MS_H);
	tcxo_l2 = mtk_gps_reg_read(gps, GPS_AON_TOP_TCXO_MS_L);
	ms2 = (tcxo_l2 & 0xffffU) | ((tcxo_h2 & 0xffffU) << 16);

	seq_printf(s, "tcxo_ms:        %u -> %u (delta %u, raw1=%#x/%#x raw2=%#x/%#x)\n",
		   ms1, ms2, ms2 - ms1, tcxo_h1, tcxo_l1, tcxo_h2, tcxo_l2);
	seq_printf(s, "l1_mcub_irqs:   %d\n", atomic_read(&l1->mcub_irq_count));
	seq_printf(s, "l1_reset_done:  %d (wait_rem=%lu, flag=%#06x d0=%#06x d1=%#06x)\n",
		   l1->reset_done, j,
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

	/* Test MCUB DSP register read request (0x9FF0 = DSP PC, 0x5028 = HW TICK H) */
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

	/* Power off L1 DSP and GPS common cleanly */
	mtk_gps_link_power_off_locked(l1);

	/* Check post-off state without touching unclocked GPS registers */
	l1_pwr_off = gps->active_links;
	seq_printf(s, "power_off:      done (active_links=%#x common_on=%d connsys_on=%d)\n",
		   l1_pwr_off, gps->common_on, gps->connsys_on);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(mtk_gps_probe_test);

static int mtk_gps_status_show(struct seq_file *s, void *unused)
{
	struct mtk_gps_dl *gps = s->private;

	guard(mutex)(&gps->lock);
	seq_printf(s, "active_links: %#x\n", gps->active_links);
	seq_printf(s, "common_on:    %d\n", gps->common_on);
	seq_printf(s, "connsys_on:   %d\n", gps->connsys_on);
	seq_printf(s, "conn_ver:     %#010x\n", gps->conn_infra_ver);
	seq_printf(s, "dma_phys:     %pad\n", &gps->dma_phys);
	seq_printf(s, "l1_mcub_irq:  %d (count=%d)\n",
		   gps->irqs[GPS_IRQ_L1_MCUB],
		   atomic_read(&gps->links[GPS_LINK_L1].mcub_irq_count));
	seq_printf(s, "l5_mcub_irq:  %d (count=%d)\n",
		   gps->irqs[GPS_IRQ_L5_MCUB],
		   atomic_read(&gps->links[GPS_LINK_L5].mcub_irq_count));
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
	int i, ret;

	gps = devm_kzalloc(dev, sizeof(*gps), GFP_KERNEL);
	if (!gps)
		return -ENOMEM;

	gps->dev = dev;
	ret = devm_mutex_init(dev, &gps->lock);
	if (ret)
		return ret;

	gps->connsys = devm_mtk_connsys_get(dev);
	if (IS_ERR(gps->connsys))
		return dev_err_probe(dev, PTR_ERR(gps->connsys),
				     "failed to get mtk_connsys\n");

	gps->conn_infra_base = mtk_gps_ioremap_byname(pdev, "conn_infra_base", true);
	gps->conn_gps_base = mtk_gps_ioremap_byname(pdev, "conn_gps_base", true);
	if (!gps->conn_infra_base || !gps->conn_gps_base)
		return -EINVAL;

	gps->status_dummy_cr = mtk_gps_ioremap_byname(pdev, "status_dummy_cr", false);
	gps->tia2_gps_on = mtk_gps_ioremap_byname(pdev, "tia2_gps_on", false);
	gps->tia2_gps_rc_sel = mtk_gps_ioremap_byname(pdev, "tia2_gps_rc_sel", false);
	gps->tia2_gps_debug = mtk_gps_ioremap_byname(pdev, "tia2_gps_debug", false);

	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret)
		return dev_err_probe(dev, ret, "failed to set 32-bit DMA mask\n");

	gps->dma_cpu = dmam_alloc_coherent(dev, GPS_EMI_DMA_SIZE,
					   &gps->dma_phys, GFP_KERNEL);
	if (!gps->dma_cpu)
		return -ENOMEM;

	for (i = 0; i < GPS_IRQ_NUM; i++) {
		gps->irqs[i] = platform_get_irq_optional(pdev, i);
		if (gps->irqs[i] < 0)
			gps->irqs[i] = 0;
	}

	for (i = 0; i < GPS_LINK_NUM; i++) {
		struct mtk_gps_link *link = &gps->links[i];

		link->gps = gps;
		link->id = i;
		init_completion(&link->reset_comp);
		init_completion(&link->reg_read_comp);
		atomic_set(&link->mcub_irq_on, 0);
		atomic_set(&link->mcub_irq_count, 0);
	}

	for (i = 0; i < GPS_LINK_NUM; i++) {
		struct mtk_gps_link *link = &gps->links[i];
		int irq = mtk_gps_link_mcub_irq(link);

		if (irq > 0) {
			ret = devm_request_threaded_irq(
				dev, irq, NULL, mtk_gps_mcub_irq_thread,
				IRQF_TRIGGER_HIGH | IRQF_ONESHOT | IRQF_NO_AUTOEN,
				mtk_gps_irq_names[i == GPS_LINK_L1 ?
						  GPS_IRQ_L1_MCUB : GPS_IRQ_L5_MCUB],
				link);
			if (ret)
				return dev_err_probe(dev, ret,
						     "failed to request L%d MCUB IRQ %d\n",
						     i == GPS_LINK_L1 ? 1 : 5, irq);
		}
	}

	gps->links[GPS_LINK_L1].misc.minor = MISC_DYNAMIC_MINOR;
	gps->links[GPS_LINK_L1].misc.name = "gpsdl0";
	gps->links[GPS_LINK_L1].misc.fops = &mtk_gps_cdev_fops;
	gps->links[GPS_LINK_L1].misc.parent = dev;

	gps->links[GPS_LINK_L5].misc.minor = MISC_DYNAMIC_MINOR;
	gps->links[GPS_LINK_L5].misc.name = "gpsdl1";
	gps->links[GPS_LINK_L5].misc.fops = &mtk_gps_cdev_fops;
	gps->links[GPS_LINK_L5].misc.parent = dev;

	ret = misc_register(&gps->links[GPS_LINK_L1].misc);
	if (ret)
		return ret;

	ret = misc_register(&gps->links[GPS_LINK_L5].misc);
	if (ret) {
		misc_deregister(&gps->links[GPS_LINK_L1].misc);
		return ret;
	}

	gps->dbgfs_dir = debugfs_create_dir("mtk_gps_dl", NULL);
	debugfs_create_file("probe_test", 0400, gps->dbgfs_dir, gps,
			    &mtk_gps_probe_test_fops);
	debugfs_create_file("status", 0444, gps->dbgfs_dir, gps,
			    &mtk_gps_status_fops);

	platform_set_drvdata(pdev, gps);
	dev_info(dev, "probed (dma=%pad, l1_mcub_irq=%d, l5_mcub_irq=%d)\n",
		 &gps->dma_phys,
		 gps->irqs[GPS_IRQ_L1_MCUB],
		 gps->irqs[GPS_IRQ_L5_MCUB]);
	return 0;
}

static void mtk_gps_dl_remove(struct platform_device *pdev)
{
	struct mtk_gps_dl *gps = platform_get_drvdata(pdev);
	int i;

	debugfs_remove_recursive(gps->dbgfs_dir);

	for (i = 0; i < GPS_LINK_NUM; i++)
		misc_deregister(&gps->links[i].misc);

	guard(mutex)(&gps->lock);
	for (i = 0; i < GPS_LINK_NUM; i++) {
		if (gps->links[i].dsp_on)
			mtk_gps_link_power_off_locked(&gps->links[i]);
		gps->links[i].open = false;
	}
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
