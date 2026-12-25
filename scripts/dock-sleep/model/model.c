#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <assert.h>
typedef uint32_t u32; typedef uint8_t u8; typedef int irqreturn_t; typedef int spinlock_t;
struct mutex{int held;}; struct completion{int done;}; struct work_struct{int x;}; struct delayed_work{struct work_struct work; int queued;};
struct timer_list{int x;}; struct device{int x;}; struct drm_device{int x;};
enum drm_connector_status{connector_status_connected=1,connector_status_disconnected=2};
struct drm_atomic_state{int x;}; struct cs{void*state;};
struct drm_connector{struct cs*state; int status; bool uhd; int uevents; int probes;};
struct drm_bridge{int type; struct drm_device*dev;}; struct aux{int ddc;}; struct edid{int x;}; struct drm_edid{int x;}; struct cea_sad{int x;};
struct mtk_dp_data{int bridge_type; bool audio_supported;}; struct videomode{int x;};
struct mtk_dp_audio_cfg{bool detect_monitor;int sad_count;};
struct mtk_dp_train_info{bool sink_ssc,cable_plugged_in;int link_rate,lane_count;};
struct phy{int inited;};
struct mtk_dp{bool enabled,need_debounce,aux_swap,usbc_hpd,usbc_hpd_changed,usbc_suspended,usbc_link_lost,usbc_edid_failed,usbc_output_on,usbc_repair_slow;int usbc_repair_tries;
 struct delayed_work usbc_repair_work; spinlock_t usbc_lock; struct mutex usbc_link_lock; int irq; u32 irq_thread_handle; spinlock_t irq_thread_lock;
 struct device*dev; struct drm_bridge bridge; struct drm_device*drm_dev; struct aux aux; const struct mtk_dp_data*data;
 struct {struct mtk_dp_audio_cfg audio_cur_cfg;} info; struct mtk_dp_train_info train_info; struct phy*phy; struct timer_list debounce_timer; void*typec_sw; struct completion usbc_trained;};
#define DRM_MODE_CONNECTOR_eDP 14
#define MTK_DP_THREAD_CABLE_STATE_CHG 1
#define MTK_DP_THREAD_HPD_EVENT 2
#define MTK_DP_HPD_DISCONNECT 2
#define MTK_DP_HPD_CONNECT 4
#define MTK_DP_HPD_INTERRUPT 8
#define IRQ_HANDLED 1
#define IRQ_WAKE_THREAD 2
#define MTK_DP_HPD_OVR_EN 1
#define MTK_DP_HPD_SET 2
#define HPD_DB_DP_TRANS_P0_MASK 4
#define MTK_DP_USBC_LINK_TRIES 3
#define MTK_DP_USBC_LINK_RETRY_MS 100
#define MTK_DP_USBC_REPAIR_TRIES 10
#define MTK_DP_USBC_REPAIR_MS 1000
#define MTK_DP_USBC_REPAIR_SLOW_MS 30000
#define MTK_DP_USBC_CHECK_MS 200
#define DP_LINK_STATUS_SIZE 6
#define MTK_DP_USBC_TRAIN_WAIT_MS 2000
#define R(n) MTK_DP_##n
enum{MTK_DP_TRANS_P0_35C0=1,MTK_DP_TRANS_P0_35C8,MTK_DP_TRANS_P0_35D0,MTK_DP_TRANS_P0_3418,MTK_DP_TRANS_P0_3414,MTK_DP_TOP_PWR_STATE,MTK_DP_0034,MTK_DP_1040,MTK_DP_TOP_MEM_PD,NREG};
#define SW_IRQ_FINAL_STATUS_DP_TRANS_P0_MASK 0xffff
#define SW_IRQ_CLR_DP_TRANS_P0_MASK 0xffff
#define IRQ_STATUS_DP_TRANS_P0_MASK 0xf000
#define IRQ_CLR_DP_TRANS_P0_MASK 0xf
#define DP_PWR_STATE_MASK 3
#define DP_PWR_STATE_BANDGAP_TPLL 1
#define DP_PWR_STATE_BANDGAP_TPLL_LANE 3
#define DA_CKM_CKTX0_EN_FORCE_EN 1
#define FUSE_SEL 0
#define MEM_ISO_EN 0
#define DP_SET_POWER 0x600
#define DP_SET_POWER_D0 1
#define DP_SET_POWER_D3 2
#define DP_DPCD_REV 0
#define container_of(p,t,m) ((t*)((char*)(p)-__builtin_offsetof(t,m)))
#define to_delayed_work(w) container_of(w,struct delayed_work,work)
#define timer_container_of(a,b,c) 0
static int held; static bool domain=true;
#define spin_lock_irqsave(l,f) do{(void)(f);f=0;assert(!held++);}while(0)
#define spin_unlock_irqrestore(l,f) do{assert(!--held);}while(0)
#define spin_lock_irq(l) assert(!held++)
#define spin_unlock_irq(l) assert(!--held)
#define mutex_lock(m) do{assert(!held);assert(!(m)->held++);}while(0)
#define mutex_unlock(m) assert(!--(m)->held)
#define msleep(x) (clock_ms+=(x),assert(!held))
#define usleep_range(a,b) assert(!held)
#define msecs_to_jiffies(x) (x)
#define jiffies 0
#define mod_timer(a,b) (void)0
#define dev_err(d,...) (void)0
#define dev_dbg(d,...) (void)0
#define dev_warn(d,...) (warns++)
#define drm_err(d,...) (errs++)
#define reinit_completion(c) ((c)->done=0)
#define complete_all(c) ((c)->done=1)
static int clock_ms,warns,errs,trainings,sink_power,fail_aux; static bool irq_off; static struct mtk_dp D; static struct drm_connector C; static struct phy P; static struct drm_device DD; static struct device DV; static bool monitor_there;
#define wait_for_completion_timeout(c,t) (pump(),(c)->done)
static void pump(void);
static int lanes[2]={2,2}; static bool link_ok; static u32 reg[NREG]; static bool runtime_active=true;
static void acc(void){ if(!domain){printf("RESET: register access with the domain off\n");abort();} }
static u32 mtk_dp_read(struct mtk_dp*m,u32 r){acc();return reg[r];}
static int mtk_dp_write(struct mtk_dp*m,u32 r,u32 v){acc(); if(r==MTK_DP_TRANS_P0_35C0) reg[MTK_DP_TRANS_P0_35D0]|=v; else reg[r]=v; return 0;}
static int mtk_dp_update_bits(struct mtk_dp*m,u32 r,u32 v,u32 mask){acc();
 if(r==MTK_DP_TRANS_P0_35C8){reg[MTK_DP_TRANS_P0_35D0]&=~v;return 0;} if(r==MTK_DP_TRANS_P0_3418){reg[r]&=~((v&mask)<<12);return 0;}
 u32 o=reg[r]; reg[r]=(o&~mask)|(v&mask);
 /* seen on the tablet: the forced level also raises the connect of the line */
 if(r==MTK_DP_TRANS_P0_3414&&((o^reg[r])&2)) reg[MTK_DP_TRANS_P0_3418]|=((reg[r]&2)?MTK_DP_HPD_CONNECT:MTK_DP_HPD_DISCONNECT)<<12; return 0;}
static bool aux_ok(void){acc(); if(!D.train_info.cable_plugged_in) return false; if(fail_aux){fail_aux--;return false;} return monitor_there&&(reg[MTK_DP_TRANS_P0_3414]&3)==3&&(reg[MTK_DP_TOP_PWR_STATE]&3)==3;}
#define drm_dp_dpcd_writeb(a,r,v) (aux_ok()?(sink_power=(v),1):-110)
#define drm_dp_dpcd_readb(a,r,v) (aux_ok()?(*(v)=0x12,1):-110)
static int drm_dp_read_sink_count(struct aux*a){return 1;}
static int mtk_dp_parse_capabilities(struct mtk_dp*m){return aux_ok()?0:-110;}
static int mtk_dp_training(struct mtk_dp*m){if(!aux_ok()||sink_power!=1||!P.inited)return -5;trainings++;m->train_info.link_rate=0x1e;m->train_info.lane_count=lanes[0];lanes[0]=lanes[1];lanes[1]=2;link_ok=true;return 0;}
#define drm_dp_dpcd_read_link_status(a,s) (aux_ok()?0:-110)
#define drm_dp_channel_eq_ok(s,n) link_ok
static struct mtk_dp*mtk_dp_from_bridge(struct drm_bridge*b){return container_of(b,struct mtk_dp,bridge);}
static void mtk_dp_disable_sdp_aui(struct mtk_dp*m){acc();}
static void mtk_dp_set_aux_swap(struct mtk_dp*m){acc();}
static void mtk_dp_hwirq_enable(struct mtk_dp*m,bool e){acc();}
static void mtk_dp_init_port(struct mtk_dp*m){acc();m->train_info.link_rate=0x14;m->train_info.lane_count=4;m->train_info.cable_plugged_in=false;}
static void mtk_dp_power_enable(struct mtk_dp*m){acc();reg[MTK_DP_TOP_PWR_STATE]=1;}
static bool pm_runtime_active(struct device*d){return runtime_active;}
static struct mtk_dp*dev_get_drvdata(struct device*d){return &D;}
static void power(bool on){ if(!on){memset(reg,0,sizeof reg);P.inited|=0;D.phy->inited&=~2;} domain=on; }
#define pm_runtime_get_sync(d) power(true)
#define pm_runtime_put_sync(d) power(false)
static int cnt=1; static int phy_init(struct phy*p){if(!cnt++)p->inited=1;return 0;} static void phy_exit(struct phy*p){assert(cnt>0);if(!--cnt)p->inited=0;}
#define disable_irq(i) (pump(),irq_off=true)
#define enable_irq(i) (irq_off=false)
static bool sched(struct delayed_work*w,int t){if(w->queued)return false;w->queued=t;return true;}
#define schedule_delayed_work(w,t) sched(w,t)
static int tu; /* the lanes that the encoder is set for */
#define mtk_dp_set_tx_out(m) (tu=(m)->train_info.lane_count)
#define mod_delayed_work(q,w,t) ((w)->queued=(t))
#define cancel_delayed_work_sync(w) ((w)->queued=0)
static struct drm_edid E; static bool no_edid; 
static const struct drm_edid*drm_edid_read_ddc(struct drm_connector*c,int*d){return aux_ok()&&sink_power==1&&!no_edid?&E:NULL;}
#define drm_edid_valid(e) (!!(e))
#define drm_edid_raw(e) ((struct edid*)0)
static int drm_edid_to_sad(const struct edid*e,struct cea_sad**s){return 0;}
#define drm_detect_monitor_audio(e) true
#define drm_edid_free(e) (void)0
#define kfree(x) (void)0
#define drm_atomic_bridge_chain_pre_enable(a,b) (void)0
#define drm_atomic_bridge_chain_post_disable(a,b) (void)0
static void probe(void);
static void mtk_dp_bridge_hpd_notify(struct drm_bridge*,struct drm_connector*,enum drm_connector_status);
static enum drm_connector_status mtk_dp_bdg_detect(struct drm_bridge*,struct drm_connector*);
static int detect(void){int s=mtk_dp_bdg_detect(&D.bridge,&C);mtk_dp_bridge_hpd_notify(&D.bridge,&C,s);return s;}
/* a change of the status only, as the helper */
static bool frozen;
static void drm_helper_hpd_irq_event(struct drm_device*d){int o=C.status;C.status=detect();if(o!=C.status)C.uevents++;}
static void drm_sysfs_hotplug_event(struct drm_device*d){C.uevents++;}
//BODY
static void pump(void){ /* the interrupt and its thread */
 for(int i=0;i<20&&domain&&!irq_off&&(reg[MTK_DP_TRANS_P0_35D0]||reg[MTK_DP_TRANS_P0_3418]&0xf000);i++) if(mtk_dp_hpd_event(0,&D)==IRQ_WAKE_THREAD)mtk_dp_hpd_event_thread(0,&D);}
static void probe(void){C.probes++;C.status=detect();if(C.status!=1){C.uhd=false;return;}C.uhd=mtk_dp_edid_read(&D.bridge,&C)!=NULL;}
#if !NEW
#define mtk_dp_usbc_repair_work(w) (void)0
#endif
static int works; static void user(void){ /* the compositor looks after an event; background work runs */
 for(int i=0;i<30;i++){pump(); if(C.uevents){C.uevents=0;probe();} else if(D.usbc_repair_work.queued){clock_ms+=D.usbc_repair_work.queued;D.usbc_repair_work.queued=0;works++;
#if NEW
 mtk_dp_usbc_repair_work(&D.usbc_repair_work.work);
#endif
 } else return;} }
static void pd(bool on){C.status=on?1:2;mtk_dp_bridge_hpd_notify(&D.bridge,&C,on?1:2);C.uevents++;}
static bool lit; static void enable(void){
#if NEW
 mtk_dp_usbc_restore_link(&D); mtk_dp_set_tx_out(&D); lit=D.train_info.cable_plugged_in&&!D.usbc_link_lost&&sink_power==1;
#else
 lit=D.train_info.cable_plugged_in&&sink_power==1&&(reg[MTK_DP_TRANS_P0_3414]&2)&&trainings;
#endif
}
static void disable(void){lit=false;
#if NEW
 D.usbc_output_on=false;
#endif
}
static void plug(void){monitor_there=true;pd(true);user();enable();}
static void sleep_(void){disable();mtk_dp_suspend(&DV);} static void wake(void){mtk_dp_resume(&DV);}
static void fresh(void){static struct cs st;memset(&D,0,sizeof D);memset(&C,0,sizeof C);memset(reg,0,sizeof reg);C.state=&st;C.status=2;D.dev=&DV;D.typec_sw=&DV;D.phy=&P;P.inited=1;cnt=1;D.drm_dev=D.bridge.dev=&DD;D.usbc_trained.done=1;static struct mtk_dp_data dt={10,true};D.data=&dt;domain=true;irq_off=false;fail_aux=0;sink_power=0;monitor_there=false;lit=false;trainings=0;lanes[0]=lanes[1]=2;works=0;link_ok=false;mtk_dp_init_port(&D);mtk_dp_power_enable(&D);}
static int bad; static void ok(const char*n,bool c){printf("%s  %s\n",c?"pass":"FAIL",n);bad+=!c;}
#define GOOD (lit&&C.uhd&&trainings>0)
int main(void){int t;
 fresh();plug();ok("plug: picture with its own modes",GOOD); ok("one plug trains once",trainings==1);
 t=trainings;sleep_();ok("the sink is told before the link goes",sink_power==2);wake();user();ok("resume: level set, no training, sink asleep",(reg[MTK_DP_TRANS_P0_3414]&3)==3&&trainings==t&&sink_power==2);
 enable();user();ok("wake: picture with its own modes",GOOD&&trainings==t+1);
 fresh();plug();t=trainings;for(int i=0;i<50;i++){sleep_();wake();user();}ok("50 looks at the charger: no training, sink stays asleep",trainings==t&&sink_power==2);enable();user();ok("then the picture is back",GOOD);
 fresh();plug();sleep_();wake();probe();user();ok("a probe before the picture reads the EDID, sink asleep after it",C.uhd&&sink_power==2);enable();user();ok("then the picture",GOOD);
 fresh();plug();sleep_();pd(false);monitor_there=false;wake();ok("dock out in the sleep: level 0",!(reg[MTK_DP_TRANS_P0_3414]&2));user();ok("  and DRM knows",C.status==2&&!D.train_info.cable_plugged_in);plug();user();ok("  dock in again: picture",GOOD);
 fresh();plug();sleep_();pd(false);pd(true);t=trainings;wake();user();enable();user();ok("dock out and in during the sleep: new training, picture",GOOD&&trainings>t);
 fresh();sleep_();monitor_there=true;pd(true);wake();user();enable();user();ok("dock in during the sleep: picture",GOOD);
 fresh();plug();sleep_();wake();pd(false);monitor_there=false;user();ok("dock out reported just after the resume",C.status==2);plug();ok("  dock in: picture",GOOD);
 fresh();plug();sleep_();wake();fail_aux=4;probe();user();enable();user();ok("EDID fails for a moment after the wake: modes come back",GOOD);
 fresh();plug();sleep_();wake();fail_aux=30;enable();probe();ok("  (the fallback modes are there now)",!C.uhd);user();enable();ok("AUX fails for some seconds: modes come back without a plug",GOOD);
 fresh();plug();sleep_();probe();wake();user();enable();user();ok("a probe during the suspend touches nothing, modes come back",GOOD);
 fresh();plug();sleep_();wake();monitor_there=false;enable();user();probe();for(int i=0;i<5;i++)user();t=clock_ms;user();ok("a sink that never answers: a try each 30 s, only while the output is on",works<250&&clock_ms-t>=25*30000);disable();works=0;user();user();ok("  none after that",!D.usbc_repair_work.queued&&works<3);monitor_there=true;pd(false);user();plug();ok("  a new plug works",GOOD);
 fresh();sleep_();wake();user();ok("no dock: sleep and wake change nothing",trainings==0&&!(reg[MTK_DP_TRANS_P0_3414]&2));
 fresh();plug();pd(false);monitor_there=false;user();plug();ok("monitor off and on while awake",GOOD);
 fresh();plug();sleep_();wake();user();lanes[0]=1;enable();ok("one lane at the first try after the wake: trained again",GOOD&&D.train_info.lane_count==2&&!C.uevents);
 fresh();plug();sleep_();wake();user();lanes[0]=lanes[1]=1;enable();ok("one lane again: the modes are checked again",lit&&C.uevents==1);user();
 fresh();plug();t=trainings;link_ok=false;sink_power=0;pd(true);user();ok("monitor off and on with HPD up: link trained again",link_ok&&trainings==t+1&&sink_power==1);
 t=trainings;for(int i=0;i<20;i++){pd(true);user();}ok("  attentions with a good link train nothing",trainings==t);
 fresh();plug();link_ok=false;sink_power=0;lanes[0]=lanes[1]=1;pd(true);user();ok("  with fewer lanes: the encoder is set for them",link_ok&&D.train_info.lane_count==1&&tu==1);
 fresh();plug();sleep_();wake();monitor_there=false;enable();user();probe();for(int i=0;i<3;i++)user();mtk_dp_usbc_repair_work(&D.usbc_repair_work.work);t=clock_ms;monitor_there=true;ok("monitor off for minutes after a wake: slow tries",D.usbc_repair_work.queued==30000);C.uevents=0;pd(true);mtk_dp_bridge_hpd_notify(&D.bridge,&C,1);ok("  its attention brings the slow try forward",D.usbc_repair_work.queued==200);user();ok("  the picture is back at once",link_ok&&clock_ms-t<1000);
 fresh();plug();no_edid=true;works=0;for(int i=0;i<50;i++){probe();user();}ok("a monitor without an EDID: the tries end",works<80&&!D.usbc_repair_work.queued&&lit);no_edid=false;
 fresh();D.drm_dev=NULL;sleep_();mtk_dp_bridge_hpd_notify(&D.bridge,&C,1);wake();ok("no bridge: PD touches nothing in the sleep",true);
 printf("%s: %d failed\n",NEW?"with 0400":"without 0400",bad);return bad!=0;}
