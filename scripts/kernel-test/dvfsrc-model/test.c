#include "shim.h"
int warns,mtx,spin,errs,quiet=1,cpukhz,no_deep;
#include "scale.inc"
static u32 R[0x800/4]; static int writes; static int low_seen; 
// faults
static int peak_ignored,start_fail,start_noop,w200_ignored,init_broken,votes_ignored,slow_us,init_calls;
static u32 X[0x1000/4],pll; static int pll_sticks,busy_at; // SPM, memory PLL and bank: the other one at each change of the memory level
static int pend; static struct dvfsrc_opp tgt;
static struct dvfsrc_opp want(void){u32 v=0,d=0;
 u32 q=R[0x10/4],s=R[0x18/4];
 #define UP(a,b) (a=max(a,(u32)(b)))
 UP(d,q>>12&15);if((q>>12&15)>=7)UP(v,4);
 if(!votes_ignored){UP(v,s>>4&7);UP(d,s>>12&15);} else v=min(v,0);
 if(R[0x200/4]==0x3ff){UP(v,5);UP(d,8);}
 if(!peak_ignored){u32 p=R[0x1f4/4];if(p>=600){UP(v,5);UP(d,8);}else if(p>=300)UP(d,6);else if(p>=150)UP(d,4);}
 u32 h=R[0x20c/4];if(h>=330)UP(d,4);else if(h>=250)UP(d,2);
 UP(d,busy_at);return (struct dvfsrc_opp){v,d};}
static void upd(void){struct dvfsrc_opp n=want();if(n.vcore_opp!=tgt.vcore_opp||n.dram_opp!=tgt.dram_opp){tgt=n;pend=slow_us?slow_us:30;}}
u32 rd(int r){return R[r/4];}
void wr(int r,u32 v){writes++;if(r==0x200&&w200_ignored)return;R[r/4]=v;upd();}
void us(int n){if((pend-=n)<=0){if(cur.dram_opp!=tgt.dram_opp&&!pll_sticks)pll^=1;cur=tgt;pend=0;}assert(cur.vcore_opp>=4||votes_ignored||peak_ignored||cur.vcore_opp>=tgt.vcore_opp);}
#define REGS 0x1c00f000u
u32 xrd(uint64_t a){if(a-REGS<0x800)return R[(a-REGS)/4];if(a-0x1c001000u<0x1000)return X[(a-0x1c001000u)/4];
 assert(((a-0x10238e98)&~0x30000ull)==0);return pll<<21|pll<<14|0x5;}
const struct dvfsrc_opp*level(void){return &cur;}
void smc(int c,struct arm_smccc_res*r){r->a0=0;r->a1=700000;
 if(c==0){init_calls++;if(!init_broken)R[0x200/4]=0x3ff;upd();}
 if(c==1){if(start_fail){r->a0=1;return;}if(!start_noop)R[0x200/4]=0;upd();}}
static const struct ops O={sp,sv,sh}; static struct mtk_dvfsrc V={&D,(void*)REGS,&O};
static u32 S[0x800/4];
static void boot(int mode){memset(R,0,sizeof R);R[0x10/4]=0x7000;R[0x200/4]=0x3ff;R[0x18/4]=0x3;R[0x20c/4]=0;tgt=cur=want();pend=0;pll=0;pll_sticks=busy_at=no_deep=0;scale_deep=0;memset(X,0x11,sizeof X);
 peak_ignored=start_fail=start_noop=w200_ignored=init_broken=votes_ignored=slow_us=init_calls=warns=errs=cpukhz=0;scale_dram=0;scale_hrt=14000;
 dvfsrc_scale_holds=0;dvfsrc_scale_mode=mode;dvfsrc_scaler=NULL;writes=0;memcpy(S,R,sizeof R);drv=&V;dvfsrc_scale_init(&V);}
static int set(const char*v){return dvfsrc_scale_param_set(v,0);}
static void tick(void){struct dvfsrc_scale*s=V.scale;struct timer_list*t=s->low_timer.on?&s->low_timer:&s->high_timer;if(t->on){t->on=false;t->fn(t);}us(100000);}
static int top(void){us(100000);return cur.vcore_opp==5&&cur.dram_opp==8;}
static int same(void){return !memcmp(S,R,sizeof R);}
static int timers(void){return V.scale->low_timer.on+V.scale->high_timer.on;}
static int bad;
#define T(x) do{int o=!!(x);if(!o)bad++;printf("%s %s\n",o?"ok  ":"FAIL",#x);}while(0)
int main(void){struct platform_device P;
 puts("# 1 never used");boot(0);mtk_dvfsrc_shutdown(&P);T(!writes);T(!set("0")&&!writes);T(!mtk_dvfsrc_hold(1)&&!mtk_dvfsrc_hold(0)&&!writes);
 mtk_dvfsrc_suspend_late(&D);mtk_dvfsrc_resume_early(&D);mtk_dvfsrc_remove(&P);T(!writes&&!init_calls&&same());
 puts("# normal");boot(0);T(!set("2"));T(R[4]==0&&R[0x200/4]==0&&R[0x1f4/4]==0);us(9999);T(cur.vcore_opp==4&&cur.dram_opp==4);T(timers()==1);
 T(!set("1"));us(9999);T(R[4]==0x7000&&cur.dram_opp==7);T(!set("2")&&R[4]==0);
 cpukhz=2900000;tick();T(cur.dram_opp>4&&V.scale->high_timer.on);cpukhz=100;for(int i=0;i<6;i++)tick();T(cur.dram_opp==4&&V.scale->low_timer.on);
 T(!set("0")&&top()&&same()&&!timers()&&!init_calls);T(!set("2")&&!set("0")&&same());
 puts("# shutdown, remove while scaling");boot(2);T(R[0x200/4]==0);mtk_dvfsrc_shutdown(&P);T(cur.vcore_opp==5&&cur.dram_opp==8&&same()&&!timers());
 boot(1);mtk_dvfsrc_remove(&P);T(same()&&!timers()&&!dvfsrc_scaler);T(!mtk_dvfsrc_hold(1)&&!mtk_dvfsrc_hold(0)&&!warns);
 puts("# 2 peak request does not hold the top");boot(0);peak_ignored=1;T(set("2")==-ETIMEDOUT);T(top()&&same()&&!dvfsrc_scale_mode&&!timers());
 puts("# 2 start call fails / does nothing");boot(0);start_fail=1;T(set("2")==-EIO&&top()&&same());boot(0);start_noop=1;T(set("2")==-EIO&&top()&&same());
 puts("# 2 0x200 cannot be written: the init call helps");boot(0);w200_ignored=1;T(!set("2")&&!set("0"));T(init_calls==1&&top()&&same());
 puts("# 2 nothing brings it back: our peak request stays");boot(0);w200_ignored=init_broken=1;T(!set("2"));T(set("0")==-EIO);T(top()&&R[4]==0x7000&&R[0x1f4/4]==1023);
 T(!mtk_dvfsrc_hold(1)&&!mtk_dvfsrc_hold(0));T(!set("2")&&R[4]==0);
 puts("# votes ignored");boot(0);votes_ignored=1;T(set("2")==-ETIMEDOUT&&top()&&same());
 puts("# no hold by the init call");boot(0);R[0x200/4]=0;upd();us(9999);writes=0;T(set("2")==-EIO&&!writes);
 puts("# 3 hold");boot(2);us(9999);T(cur.dram_opp==4);T(!mtk_dvfsrc_hold(1)&&cur.vcore_opp==5&&cur.dram_opp==8);T(!mtk_dvfsrc_hold(1)&&!mtk_dvfsrc_hold(0));tick();T(top());
 T(!set("1")&&top());T(!mtk_dvfsrc_hold(0));us(9999);T(cur.dram_opp==7);
 slow_us=5000;T(!mtk_dvfsrc_hold(1)&&cur.vcore_opp==5);mtk_dvfsrc_hold(0);us(99999);slow_us=50000;T(mtk_dvfsrc_hold(1)==-ETIMEDOUT&&!dvfsrc_scale_holds&&!warns);
 boot(0);T(!mtk_dvfsrc_hold(1)&&!set("2")&&top());T(!mtk_dvfsrc_hold(0));us(9999);T(cur.dram_opp==4);
 puts("# 5 sleep");for(int m=1;m<3;m++){boot(m);mtk_dvfsrc_suspend_late(&D);T(cur.vcore_opp==5&&same()&&!timers());
  // the sleep loses our registers
  R[0x18/4]=0;R[0x20c/4]=0;T(R[4]==0x7000);mtk_dvfsrc_resume_early(&D);us(9999);T(timers()==1&&R[4]==(m==1?0x7000:0)&&cur.dram_opp==(m==1?7:4)&&(R[0x18/4]>>4&7)==4&&R[0x20c/4]==467);}
 boot(2);mtk_dvfsrc_suspend_late(&D);R[0x200/4]=0;upd();us(9999);writes=0;mtk_dvfsrc_resume_early(&D);T(!dvfsrc_scale_mode&&!writes&&!timers()&&errs);
 puts("# 6 deep sleep");boot(0);mtk_dvfsrc_suspend_late(&D);T(!no_deep&&!writes);
 #define SLEEP() (no_deep=0,mtk_dvfsrc_suspend_late(&D),us(9999),no_deep)
 for(int m=1;m<3;m++)for(int d=0;d<4;d++){boot(m);scale_deep=1;scale_dram=d*2;set(m==1?"1":"2");us(9999);T(cur.dram_opp<8);T(!SLEEP()&&same()&&top()&&!pll);
  mtk_dvfsrc_resume_early(&D);us(9999);T(cur.dram_opp<8);T(!SLEEP()&&same()&&top()&&!pll&&!init_calls);}
 puts("# deep sleep is off by default, also after the way back by hand");boot(2);us(9999);T(SLEEP()==1);boot(2);us(9999);T(!set("0")&&!pll&&same()&&SLEEP()==1);
 puts("# the other PLL stays");boot(2);us(9999);pll=1;pll_sticks=1;scale_deep=1;T(SLEEP()==1&&same()&&top());scale_deep=2;T(!SLEEP());
 puts("# a register of the SPM is different");boot(2);us(9999);X[0x39c/4]++;scale_deep=1;T(SLEEP()==1&&same());X[0x39c/4]--;T(!SLEEP());X[0x330/4]++;T(SLEEP()==1);
 puts("# the init call ran again, or nothing helps");boot(2);us(9999);w200_ignored=1;scale_deep=2;T(SLEEP()==1&&init_calls==1);boot(2);us(9999);w200_ignored=init_broken=1;scale_deep=2;T(SLEEP()==1&&top());
 T(SLEEP()==1&&top());
 puts("# another block keeps the memory at 7: no PLL match, still back at the top");boot(2);us(9999);busy_at=7;upd();us(9999);pll=1;scale_deep=1;SLEEP();T(top()&&same());
 puts("# a hold: no dip");boot(2);us(9999);mtk_dvfsrc_hold(1);writes=0;pll=1;pll_sticks=1;scale_deep=1;T(SLEEP()==1&&top()&&same()&&writes<=5);
 puts("# state");static char buf[4096];boot(2);T(dvfsrc_state_param_get(buf,0)<4096);if(getenv("SHOW"))puts(buf);
 printf("%d failed\n",bad);return bad;}
