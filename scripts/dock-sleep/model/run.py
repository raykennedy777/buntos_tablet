#!/usr/bin/python3
"""run.py <mtk_dp.c> [out]: takes the real functions out of mtk_dp.c, with or without patch 0400, and runs them against the
simulated transmitter, sink and PD of model.c. Without 0400 the model shows the fault of 2026-12-25. An access with the power
domain off ends it, as it resets the tablet."""
import os,re,subprocess,sys,tempfile
out=sys.argv[2] if len(sys.argv)>2 else tempfile.mkdtemp()+'/model'
src=open(sys.argv[1]).read(); new='usbc_link_lock' in src
def fn(name):
    m=re.search(r'^static [^\n;]*(?:\n)?[^\n;]*\b'+name+r'\([^;{]*\)\n\{.*?^\}\n',src,re.M|re.S); 
    if not m: raise SystemExit('no '+name)
    return m.group(0)
names=['mtk_dp_swirq_get_clear','mtk_dp_hwirq_get_clear','mtk_dp_aux_panel_poweron','mtk_dp_power_disable']
if new: names+=['mtk_dp_link_up','mtk_dp_usbc_repair_slowly','mtk_dp_usbc_repair_later','mtk_dp_usbc_relink','mtk_dp_usbc_link_is_down','mtk_dp_usbc_repair_work']
names+=['mtk_dp_hpd_event_thread','mtk_dp_hpd_level','mtk_dp_hpd_event','mtk_dp_bdg_detect','mtk_dp_edid_read']
if new: names+=['mtk_dp_usbc_restore_link','mtk_dp_usbc_set_hpd','mtk_dp_usbc_raise_hpd']
names+=['mtk_dp_bridge_hpd_notify']
if new: names+=['mtk_dp_usbc_attached','mtk_dp_usbc_suspend','mtk_dp_usbc_resume']
names+=['mtk_dp_suspend','mtk_dp_resume']
body='\n'.join(fn(n) for n in names)
open(out+'.c','w').write('#define NEW %d\n'%new+open(os.path.dirname(os.path.abspath(__file__))+'/model.c').read().replace('//BODY',body))
subprocess.check_call(['cc','-w','-g','-fsanitize=address,undefined','-o',out,out+'.c'])
sys.exit(subprocess.call([out]))
