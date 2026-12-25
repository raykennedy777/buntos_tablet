#!/usr/bin/env python3
"""vrr-model.py <mtk_crtc.c>: runs the code of patch 0380 against a model of the DSI and prints the frames that the panel would
show for some kinds of content, at a fixed 120 Hz and with the variable rate. "off the grid" has to be 0: such a frame makes the
touch controller restart. Needs a C compiler, not the tablet."""
import subprocess,sys,tempfile
S=tempfile.mkdtemp(); src=open(sys.argv[1]).read()
def fn(sig):
    i=src.index(sig); return src[i:src.index("\n}\n",i)+3]
i=src.index("/* A request has to be there this long"); code=src[i:src.index("/* Turn the variable rate on or off")]
open(S+"/t.c","w").write(r'''
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
typedef int64_t ktime_t; typedef uint64_t u64; typedef uint32_t u32; typedef int spinlock_t;
struct hrtimer { ktime_t at; bool on; }; enum hrtimer_restart { HRTIMER_NORESTART };
struct crtc { int x; }; struct mtk_ddp_comp { int x; }; struct drm_display_mode { int clock, htotal, vtotal, vdisplay, vsync_start; };
struct mtk_crtc { struct crtc base; struct mtk_ddp_comp *ddp_comp[2]; int second_pipe; bool pending_needs_vblank, vrr, vrr_wanted, vrr_ref; struct drm_display_mode vrr_mode; unsigned vrr_porch_min, vrr_porch_max, vrr_porch; struct hrtimer vrr_timer; ktime_t vrr_vblank; spinlock_t config_lock; };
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
#define ktime_add_ns(a,b) ((a)+(b))
#define ktime_add_us(a,b) ((a)+(b)*1000LL)
#define ktime_sub(a,b) ((a)-(b))
#define ktime_after(a,b) ((a)>(b))
static struct mtk_crtc M; static ktime_t T; static bool dirty, event;	// dirty: the layers have values that no frame has loaded
static ktime_t sof; static bool porch, go; static unsigned vfp = 26, min; static void drm_crtc_vblank_put(struct crtc *c){}
static bool mtk_ddp_comp_layers_latched(struct mtk_ddp_comp *c){return !dirty;}
static struct mtk_ddp_comp *mtk_crtc_output(struct mtk_crtc *m){return 0;}
static void mtk_ddp_comp_vrr_end_porch(struct mtk_ddp_comp *c,u32 l){go=true;min=l;}
static void mtk_ddp_comp_vrr_set_porch(struct mtk_ddp_comp *c,u32 l){go=false;vfp=l;if(porch)puts("FAULT: porch written inside of one");}
#define L(n) ((ktime_t)((n)*CLOCK*4064.93))	// the panel: 0.35 % slower than its mode (measured), or as the test says
static double CLOCK=1.0035;
static u32 mtk_ddp_comp_vrr_line(struct mtk_ddp_comp *c){ktime_t t=T-sof-L(184); return porch||t<0?0:t/L(1)+1;}
static void mtk_crtc_finish_page_flip(struct mtk_crtc *m){event=true;}
static void hrtimer_start(struct hrtimer *t,ktime_t d,int m){t->at=m?T+d:d;t->on=true;}
'''+code+r'''
int main(int c,char**v){ // time between commits us (0: draw after each event), work us, jitter us, vrr, seconds
  ktime_t every=atoi(v[1])*1000LL, work=atoi(v[2])*1000LL, jit=atoi(v[3])*1000LL, end=atoi(v[5])*1000000000LL, begin=1000000000;
  int vrr=atoi(v[4]), frames=0, shows=0, off=0; bool busy=false;
  M.vrr_mode=(struct drm_display_mode){816720,3320,2050,1840,1866}; M.vrr_porch_min=26; M.vrr_porch_max=6176; if(vrr){M.vrr_ref=M.vrr_wanted=true;M.vrr_timer.on=true;} if(c>6)CLOCK=atof(v[6]);
  ktime_t next=50000000, want=-1, porch_at=0, irq=-1, commit=0, lat=0, lmax=0, last=0, gmin=1e18, gmax=0, tl=0; if(!every) want=next;
  for(T=0;T<end;T+=1000){
    if(!porch && T-sof>=L(2024)){porch=true;porch_at=T;irq=T+(rand()%50?rand()%500:rand()%1100)*1000;}
    else if(porch && (T-porch_at>=L(vfp) || (go && T-porch_at>=L(min)))){
      double g=(double)(T-porch_at)/L(1)-26; g=g/2050; g-=(int)(g+.5); if(g<0)g=-g; if(g*2050>3)off++;
      porch=go=false; sof=T; if(T>begin)frames++;
      if(dirty){dirty=false; if(T>begin){shows++; lat+=T-commit; if(T-commit>lmax)lmax=T-commit; if(last){ktime_t x=T-last;if(x<gmin)gmin=x;if(x>gmax)gmax=x;}} last=T;}
    }
    if(irq>=0 && T>=irq){irq=-1; if(M.pending_needs_vblank && (!dirty||porch)){event=true;M.pending_needs_vblank=false;}}
    if(!M.vrr_timer.on) tl=(rand()%50?rand()%300:rand()%500?rand()%1000:rand()%30000)*1000;
    if(M.vrr_timer.on && T>=M.vrr_timer.at+tl){M.vrr_timer.on=false; mtk_crtc_vrr_timer(&M.vrr_timer);}
    if(event){event=false;busy=false; if(!every)want=T+work+(jit?rand()%jit:0);}
    if(every && T>=next){want=T+(jit?rand()%jit:0);next+=every;}
    if(want>=0 && T>=want && !busy){want=-1;busy=true;dirty=M.pending_needs_vblank=true;commit=T;T+=1000;mtk_crtc_vrr_kick(&M);}
  }
  double s=(end-begin)/1e9; printf("%6.1f frames/s %6.1f pictures/s, commit to frame %5.2f ms, most %5.2f, between pictures %6.1f to %6.1f ms, off the grid %d\n",frames/s,shows/s,shows?lat/1e6/shows:0,lmax/1e6,gmin/1e6,gmax/1e6,off);
}''')
subprocess.check_call(["cc","-O2","-w","-o",S+"/t",S+"/t.c"])
for n,e,r,j in (("one picture per second",1000003,0,0),("caret, 2 Hz",500000,0,3000),("typing",90000,0,30000),("film 24",41667,0,1000),("film 30",33333,0,1000),("video 50",20000,0,1000),("video 60",16667,0,1000),("video 60, 3 ms jitter",16667,0,3000),("scrolling, 3 ms work",0,3000,0),("scrolling, 5 to 7 ms",0,5000,2000),("scrolling, 10 ms",0,10000,0),("scrolling, 20 ms",0,20000,0)):
    for vrr in (0,1): print(f"{n:24}{'VRR  ' if vrr else 'fixed'}",subprocess.check_output([S+"/t",str(e),str(r),str(j),str(vrr),"21"],text=True).strip())
print("clock of the panel against its mode, random commits:")
for c in ("0.992","0.997","1.0","1.0035","1.007","1.02"): print(f"{c:29}",subprocess.check_output([S+"/t","23000","0","22000","1","60",c],text=True).strip())
