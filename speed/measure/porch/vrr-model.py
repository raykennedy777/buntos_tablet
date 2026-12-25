#!/usr/bin/env python3
"""vrr-model.py <mtk_crtc.c>: runs the code of patch 0380 against a model of the DSI and prints the frames that the panel would
show for some kinds of content, at a fixed 120 Hz and with the variable rate. "off the grid" has to be 0: such a frame makes the
touch controller restart. Then it tests late timers, clocks, and the ways off. Exit 1 if a test fails. Needs a C compiler, not the tablet."""
import re,subprocess,sys,tempfile
S=tempfile.mkdtemp(); src=open(sys.argv[1]).read()
i=src.index("/* A request has to be there this long"); code=src[i:src.index("/*\n * Without CMDQ, overlays that keep",i)]
open(S+"/t.c","w").write(r'''
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
typedef int64_t ktime_t; typedef uint64_t u64; typedef uint32_t u32; typedef int spinlock_t;
struct hrtimer { ktime_t at; bool on; }; enum hrtimer_restart { HRTIMER_NORESTART };
struct drm_display_mode { int clock, htotal, vtotal, vdisplay, vsync_start; };
struct crtc_state { struct drm_display_mode adjusted_mode; }; struct drm_device { void *dev; };
struct drm_crtc { struct crtc_state *state; struct drm_device *dev; }; struct mtk_ddp_comp { int x; };
struct mtk_crtc { struct drm_crtc base; struct mtk_ddp_comp *ddp_comp[2]; int second_pipe; bool write_at_commit, pending_needs_vblank, vrr, vrr_wanted, vrr_running, vrr_failed, vrr_missed; unsigned vrr_retries; struct drm_display_mode vrr_mode; unsigned vrr_porch_min, vrr_porch_max, vrr_porch; struct hrtimer vrr_timer; ktime_t vrr_vblank; spinlock_t config_lock; };
#define container_of(p,t,m) (&M)
#define HRTIMER_MODE_ABS 0
#define HRTIMER_MODE_REL 1
#define NSEC_PER_MSEC 1000000L
#define us_to_ktime(a) ((a)*1000LL)
#define spin_lock_irqsave(a,f) (void)(f=0)
#define spin_unlock_irqrestore(a,f) (void)f
#define ktime_get() T
#define ns_to_ktime(a) (a)
#define div_u64(a,b) ((a)/(b))
#define div64_u64(a,b) ((a)/(b))
#define ktime_add(a,b) ((a)+(b))
#define ktime_add_us(a,b) ((a)+(b)*1000LL)
#define ktime_sub(a,b) ((a)-(b))
#define drm_mode_copy(a,b) (*(a)=*(b))
#define dev_warn_once(d,...) (void)warned++
static struct mtk_crtc M; static struct crtc_state CS={{816720,3320,2050,1840,1866}}; static struct drm_device DD; static ktime_t T, sof;
static bool dirty, event, porch, go, hidden, novideo, stopped, idle_on;	// dirty: the layers have values that no frame has loaded. hidden: no register that the driver compares shows it
static unsigned vfp=26, min; static int refs, warned, calls, tests=0, faults; static double CLOCK=1.0035, LATE=1;	// the panel is 0.35 % slower than its mode (measured)
#define L(n) ((ktime_t)((n)*CLOCK*4064.93))
#define FAULT(t) (faults++, puts("FAULT: " t))
static ktime_t late(void){int r=rand()%1000; return (ktime_t)(LATE*(r<970?rand()%300:r<998?rand()%1500:rand()%30000))*1000;}
static void hrtimer_start(struct hrtimer *t,ktime_t d,int m){t->at=(m?T+d:d)+late();t->on=true;}	// each start has its own delay
static int drm_crtc_vblank_get(struct drm_crtc *c){refs++;return 0;} static void drm_crtc_vblank_put(struct drm_crtc *c){if(--refs<0)FAULT("one put too many");}
static bool mtk_ddp_comp_layers_latched(struct mtk_ddp_comp *c,bool g){return hidden||!dirty;}
static struct mtk_ddp_comp *mtk_crtc_output(struct mtk_crtc *m){return 0;}
static void mtk_ddp_comp_vrr_end_porch(struct mtk_ddp_comp *c,u32 l){if(!M.vrr_running)FAULT("a request while it is off");go=true;min=l;}
static void mtk_ddp_comp_vrr_set_porch(struct mtk_ddp_comp *c,u32 l){if(idle_on)FAULT("idle_hz has the porch");if(porch&&!novideo)FAULT("porch written inside of one");go=false;vfp=l;}
static u32 mtk_ddp_comp_vrr_longest_porch(struct mtk_ddp_comp *c,const struct drm_display_mode *m){return 6176;}
static int mtk_ddp_comp_vrr_line(struct mtk_ddp_comp *c){ktime_t t=T-sof-L(184); if(stopped)return -19; return novideo||porch||t<0?0:t/L(1)+1;}
static void mtk_crtc_finish_page_flip(struct mtk_crtc *m){event=true;}
static void mtk_crtc_idle_stop(struct mtk_crtc *m){idle_on=false;} static void mtk_crtc_idle_kick(struct mtk_crtc *m){}
static void mtk_crtc_idle_start(struct mtk_crtc *m,const struct drm_display_mode *d){if(vfp!=26)FAULT("idle_hz starts with a long porch");idle_on=true;}
'''+code+r'''
int main(int c,char**v){ // time between commits us (0: draw after each event), work us, jitter us, variable rate (2: on and off all the time), seconds, clock, lateness, hidden, end of the video (1: no picture, 2: host off)
  ktime_t every=atoi(v[1])*1000LL, work=atoi(v[2])*1000LL, jit=atoi(v[3])*1000LL, end=atoi(v[5])*1000000000LL, begin=1000000000, tog=20000000;
  int vrr=atoi(v[4]), stop=c>9?atoi(v[9]):0, frames=0, shows=0, off=0, before=0; bool busy=false; CLOCK=atof(v[6]); LATE=atof(v[7]); hidden=atoi(v[8]);
  M.write_at_commit=true; M.base.state=&CS; M.base.dev=&DD; idle_on=true; if(vrr==1) mtk_crtc_vrr_update(&M,true);
  ktime_t next=50000000, want=-1, porch_at=0, irq=-1, commit=0, lat=0, lmax=0, last=0, gmin=1e18, gmax=0; if(!every) want=next;
  for(T=0;T<end;T+=1000){
    if(novideo||stopped) ;
    else if(!porch && T-sof>=L(2024)){porch=true;porch_at=T;irq=T+(rand()%50?rand()%500:rand()%1100)*1000;}
    else if(porch && (T-porch_at>=L(vfp) || (go && T-porch_at>=L(min)))){
      double g=(double)(T-porch_at)/L(1)-26; g=g/2050; g-=(int)(g+.5); if(g<0)g=-g; if(g*2050>3)off++;
      porch=go=false; sof=T; if(T>begin)frames++;
      if(dirty){dirty=false; if(T>begin){shows++; lat+=T-commit; if(T-commit>lmax)lmax=T-commit; if(last){ktime_t x=T-last;if(x<gmin)gmin=x;if(x>gmax)gmax=x;}} last=T;}
    }
    if(irq>=0 && T>=irq){irq=-1; if(M.pending_needs_vblank && (hidden||!dirty||porch)){event=true;M.pending_needs_vblank=false;}}
    if(M.vrr_timer.on && T>=M.vrr_timer.at){M.vrr_timer.on=false; if(T>begin)calls++; mtk_crtc_vrr_timer(&M.vrr_timer);}
    if(event){event=false;busy=false; if(!every)want=T+work+(jit?rand()%jit:0);}
    if(vrr==2 && T>=tog){if(!M.vrr_running&&rand()%2&&!porch)vfp=6176; tog=T+rand()%60000*1000LL; mtk_crtc_vrr_update(&M,!M.vrr_wanted);}	// at times idle_hz had a long porch before
    if(every && T>=next){want=T+(jit?rand()%jit:0);next+=every;}
    if(want>=0 && T>=want && !busy){want=-1;busy=true;dirty=M.pending_needs_vblank=true;commit=T;T+=1000;mtk_crtc_vrr_kick(&M);}
    if(stop && T>=end/2 && !novideo && !stopped){before=calls; if(stop==1)novideo=true; else stopped=true;}
  }
  double s=(end-begin)/1e9;
  if(vrr==2){mtk_crtc_vrr_update(&M,false); for(ktime_t e=T+200000000;T<e;T+=1000){ktime_t p=(T-sof)%1; if(M.vrr_timer.on&&T>=M.vrr_timer.at){M.vrr_timer.on=false;mtk_crtc_vrr_timer(&M.vrr_timer);} if(!porch&&T-sof>=L(2024)){porch=true;porch_at=T;}else if(porch&&T-porch_at>=L(vfp)){porch=false;sof=T;}}
    if(M.vrr_running||refs||vfp!=26||!idle_on)FAULT("not off at the end");}
  if(stop){int n=calls-before; if(M.vrr_timer.on)FAULT("the timer goes on"); if(stop==1&&(warned!=1||refs||!M.vrr_failed||n>205||n<100))FAULT("no clean end without a picture"); if(stop==2&&(warned||refs!=1||n>1))FAULT("a stopped host needs no warning");}
  if(off)faults++;
  printf("%6.1f frames/s %6.1f pictures/s, commit to frame %5.2f ms, most %5.2f, between pictures %6.1f to %6.1f ms, timer %5.1f/s, off the grid %d%s\n",frames/s,shows/s,shows?lat/1e6/shows:0,lmax/1e6,gmin/1e6,gmax/1e6,calls/s,off,faults?"  <-- FAULT":"");
  return !!faults;
}''')
subprocess.check_call(["cc","-O2","-w","-o",S+"/t",S+"/t.c"])
bad=0
def run(name,every,work,jitter,vrr,seconds=21,clock=1.0035,late=1,hidden=0,stop=0,most=None,timers=None):
    global bad
    p=subprocess.run([S+"/t"]+[str(x) for x in (every,work,jitter,vrr,seconds,clock,late,hidden,stop)],capture_output=True,text=True)
    bad+=p.returncode!=0; out=p.stdout.strip().split("\n"); 
    if most and float(re.search(r"most +([\d.]+)",out[-1])[1])>most or timers and float(re.search(r"timer +([\d.]+)",out[-1])[1])>timers: bad+=1; out[-1]+="  <-- FAULT, over the limit"
    print(f"{name:34}",out[-1],*sorted(set(out[:-1])),sep="\n    " if out[:-1] else " ")
for n,e,r,j in (("one picture per second",1000003,0,0),("caret, 2 Hz",500000,0,3000),("typing",90000,0,30000),("film 24",41667,0,1000),("film 30",33333,0,1000),("video 50",20000,0,1000),("video 60",16667,0,1000),("video 60, 3 ms jitter",16667,0,3000),("scrolling, 3 ms work",0,3000,0),("scrolling, 5 to 7 ms",0,5000,2000),("scrolling, 10 ms",0,10000,0),("scrolling, 20 ms",0,20000,0)):
    for vrr in (0,1): run(f"{n:24}{'variable' if vrr else 'fixed'}",e,r,j,vrr)
print("clock of the panel against its mode, random commits:")
for c in (0.992,0.997,1.0,1.0035,1.007,1.02): run(str(c),23000,0,22000,1,60,c)
print("each timer later, by this factor (1: most up to 0.3 ms, some 1.5, a few 30):")
for l in (0,1,5,20,40): run(str(l),23000,0,22000,1,60,late=l)
print("a commit without a new address or place, which the registers do not show:")
for vrr in (0,1): run("random"+(" variable" if vrr else " fixed"),23000,0,22000,vrr,60,hidden=1)
run("random variable, timers in time",23000,0,22000,1,60,late=0,hidden=1,most=8.9); run("still picture, timers in time",1000003,0,0,1,late=0,timers=31)
print("on and off at random, at times after idle_hz with a long porch:")
run("random",23000,0,22000,2,60); run("late timers",23000,0,22000,2,60,late=20)
print("the video ends:"); run("no picture any more",23000,0,22000,1,10,stop=1); run("the host stops",23000,0,22000,1,10,stop=2)
print("FAILED: %d"%bad if bad else "all tests passed"); sys.exit(bad>0)
