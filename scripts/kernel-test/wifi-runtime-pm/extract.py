# SPDX-License-Identifier: GPL-3.0-or-later
# Take functions out of the driver, as they are: extract.py <mt76 folder> [mutation]
import re,sys
b=sys.argv[1]+'/'; mut=sys.argv[2] if len(sys.argv)>2 else ''
def rd(f): return open(b+f).read()
def fn(s,name):
    m=re.search(r'^(?:static )?(?:inline )?[a-z_0-9 ]+[ \*\n]'+re.escape(name)+r'\([^;{]*?\)\s*(?:__\w+\([^)]*\)\s*)*\{',s,re.M)
    assert m,name
    e=s.index('\n}\n',m.start())+3
    return s[m.start():e]+'\n'
def between(s,a,z):
    i=s.index(a); return s[i:s.index(z,i)]
soc=rd('mt7921/soc.c'); h=rd('mt76_connac.h'); out=[]
if mut=='nogate': soc=soc.replace("	if (soc->asleep) {\n		atomic_inc","	if (0) {\n		atomic_inc")
if mut=='noline':
    soc=soc.replace("	mt7921_soc_irq_line_off(soc);\n	tasklet_kill(&mdev->irq_tasklet);\n\n	if (!mt7921_soc_rt_idle","	if (!mt7921_soc_rt_idle")
if mut=='handler': soc=soc.replace("	if (READ_ONCE(soc->asleep)) {\n		if (!test_and","	if (0) {\n		if (!test_and")
if mut=='latework': soc=soc.replace("	if (mt7921_soc_rt_rx_waits(dev)) {\n		soc->rt.late","	if (0) {\n		soc->rt.late")
if mut=='norings': soc=soc.replace("	mt7921_soc_ring_regs(dev, false);\n	mt7921_soc_set_asleep(soc, true);","	mt7921_soc_set_asleep(soc, true);")
if mut=='nocmdlock': soc=soc.replace("if (!mutex_trylock(&mdev->mcu.mutex)) {","if (0) {").replace("mutex_unlock(&mdev->mcu.mutex);","")
if mut=='noblock': soc=soc.replace("	WRITE_ONCE(soc->rt_blocked, true);\n	soc->rt.failed++;","	soc->rt.failed++;").replace("from */\n	if (READ_ONCE(soc->asleep)) {","from */\n	if (0) {")
if mut=='nosync': soc=soc.replace("	if (q->head != dma_idx) {","	if (0) {")
if mut=='noshut': soc=soc.replace("	mt7921_soc_ring_regs(dev, false);\n	mt7921_soc_set_asleep(soc, true);\n\n	err = mt792xe","	err = mt792xe")
if mut=='nocancel': soc=soc.replace("wake-up above */\n	cancel_delayed_work_sync(&pm->ps_work);\n	cancel_work_sync(&pm->wake_work);","*/")
if mut=='nodmastop': soc=soc.replace("		err = mt792x_dma_disable(dev, false);\n		if (!err)\n","")
if mut=='noreshut': soc=soc.replace("		mt7921_soc_ring_regs(dev, false);\n		mt7921_soc_set_asleep(soc, true);\n		mt7921_soc_rt_fail","		mt7921_soc_rt_fail")
if mut=='nopmwait': soc=soc.replace("	if (!test_bit_acquire(MT76_STATE_PM, &dev->mphy.state) &&\n	    !READ","	if (!READ")
if mut=='nowatch': soc=soc.replace("		soc->rt.missed_frames++;\n		queue_work(dev->mt76.wq, &dev->pm.wake_work);","")
assert not mut or soc!=rd('mt7921/soc.c'), 'mutation without effect'
regs=rd('mt792x_regs.h')
out.append('#include "mt792x_regs.h"\n')
hh=rd('mt7921/soc.h')
out.append(between(hh,'struct mt7921_soc_rt_stats {','struct mt7921_soc {'))
out.append("""struct mt7921_soc { struct mt792x_dev dev; bool wf_on, asleep; rwlock_t gate; bool rt_blocked, rt_test, rt_by_irq; unsigned int rt_empty, rt_watch_round, slept_with; bool fw_owned_sleep; struct { __le32 type; } suspend_info; unsigned long rt_settle; struct delayed_work rt_watch; struct mt7921_soc_rt_stats rt; struct timer_list rx_retry; struct mt76_queue_regs ring_scratch; int irq; bool irq_requested, removing; unsigned long irq_off; };
#define mt7921_soc_of(d) container_of(d, struct mt7921_soc, dev)
int mt7921_soc_drv_own(struct mt792x_dev *dev); int mt7921_soc_fw_own(struct mt792x_dev *dev); int mt792x_mcu_drv_pmctrl(struct mt792x_dev *dev); void mt792x_reset(struct mt76_dev *mdev);
""")
for n in ['pm_ref','pm_unref','skip_fw_pmctrl']: pass
c=rd('mt76_connac_mac.c')
out.append(fn(c,'mt76_connac_power_save_sched')); out.append(fn(c,'mt76_connac_pm_wake'))
for n in ['pm_ref','pm_unref','skip_fw_pmctrl','mutex_acquire','mutex_release']: out.append(fn(h,'mt76_connac_'+n))
out.append(between(soc,'#define MT_SOC_BUS_BASE','static const struct mt76_connac_reg_map').replace('(5 * HZ)','(30)').replace('MT_SOC_RT_WATCH_TIME\t\tHZ','MT_SOC_RT_WATCH_TIME 50'))
out.append(between(soc,'static const struct mt76_connac_reg_map','/* U32_MAX: no such register'))
for n in ['mt7921_soc_reg_addr','mt7921_soc_reg_addr_now','mt7921_soc_rr','mt7921_soc_wr','mt7921_soc_rmw','mt7921_soc_set_asleep','mt7921_soc_irq_line_off','mt7921_soc_irq_line_on','mt7921_soc_poll','mt7921_soc_ring_regs','mt7921_soc_force_host_csr_irq','mt7921_soc_dmashdl_init','mt7921_soc_irq_enable_all']: out.append(fn(soc,n))
core=rd('mt792x_core.c')
for n in ['__mt792xe_mcu_drv_pmctrl','mt792xe_mcu_drv_pmctrl','mt792xe_mcu_fw_pmctrl']: out.append(fn(core,n))
out.append(fn(rd('mt792x.h'),'mt792x_dma_need_reinit'))
d=rd('mt792x_dma.c')
for n in ['mt792x_dma_disable','mt792x_wpdma_reinit_cond']: out.append(fn(d,n))
out.append(between(soc,'static bool runtime_pm;','#define PREFETCH(base, depth)'))
for n in ['mt792x_mcu_drv_pmctrl','mt792x_mcu_fw_pmctrl']: out.append(fn(core,n))
mac=rd('mt792x_mac.c')
for n in ['mt792x_reset','mt792x_pm_wake_work','mt792x_pm_power_save_work']: out.append(fn(mac,n))
out.append(fn(rd('mmio.c'),'mt76_set_irq_mask').replace('mtk_wed_device_active(&dev->mmio.wed)','0').replace('mtk_wed_device_irq_set_mask(&dev->mmio.wed,\n						    dev->mmio.irqmask)','(void)0'))
for n in ['mt792x_irq_handler','mt792x_irq_tasklet']: out.append(fn(d,n))
for n in ['mt7921_soc_irq_handler','mt7921_soc_irq_tasklet','mt7921_soc_rt_watch']: out.append(fn(soc,n))
out.append('static unsigned int sleep_prep = 1;\n'+''.join(l+'\n' for l in soc.split('\n') if l.startswith('#define MT_SOC_PREP')))
for n in ['mt7921_soc_sleep','mt7921_soc_wake']: out.append(fn(soc,n))
t=''.join(out)
t=re.sub(r'^static (?=.*mt7921_soc_(rr|wr|rmw|drv_own|fw_own)\()','',t,flags=re.M).replace('mt792x_mcu_drv_pmctrl(dev)','mt792x_mcu_drv_pmctrl(dev)')
t=t.replace('static inline ','static ')
open('driver.inc','w').write(t); open('mt792x_regs.h','w').write(regs)
