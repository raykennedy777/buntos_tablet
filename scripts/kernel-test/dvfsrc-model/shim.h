// Just enough of the kernel for mtk-dvfsrc.c's scaling part, with a model of the DVFSRC registers
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifndef EPROTO
#define EPROTO 71
#endif
#include <assert.h>
typedef uint64_t u64; typedef uint32_t u32; typedef uint16_t u16; typedef uint8_t u8; typedef uint64_t phys_addr_t;
#define __iomem
#define SZ_4K 4096
#define GENMASK(h,l) (((2u<<(h))-1)&~((1u<<(l))-1))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(*(a)))
#define U64_MAX UINT64_MAX
#define NR_CPUS 8
#define BIT(n) (1u<<(n))
#define EXPORT_SYMBOL_GPL(x)
#define module_param(a,b,c)
#define module_param_cb(a,b,c,d)
#define MODULE_PARM_DESC(a,b)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x,v) ((x)=(v))
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#define clamp(v,l,h) ((v)<(l)?(l):(v)>(h)?(h):(v))
#define WARN_ON_ONCE(c) ({ int _c=!!(c); if(_c) {warns++;} _c; })
#define container_of(p,t,m) ((t*)((char*)(p)-__builtin_offsetof(t,m)))
#define msecs_to_jiffies(x) ((x)/4+1)
#define SCHED_CAPACITY_SCALE 1024
#define GFP_KERNEL 0
#define TIMER_DEFERRABLE 1
#define DVFSRC_POLL_TIMEOUT_US 1000
#define MTK_SIP_DVFSRC_VCOREFS_CONTROL 0
#define MTK_SIP_DVFSRC_INIT 0
#define MTK_SIP_DVFSRC_START 1
#define MTK_SIP_DVFSRC_GET_VCORE_UV 4
#define LATE_SYSTEM_SLEEP_PM_OPS(a,b) .s=a,.r=b
extern int warns, mtx, spin;
struct device{int x;}; struct dev_pm_ops{int(*s)(struct device*);int(*r)(struct device*);};
struct platform_device{struct device dev;}; struct kernel_param{int x;};
struct kernel_param_ops{int(*set)(const char*,const struct kernel_param*);int(*get)(char*,const struct kernel_param*);};
static int param_get_int(char*b,const struct kernel_param*k){return 0;}
struct timer_list{void(*fn)(struct timer_list*);bool on;};
#define timer_setup(t,f,g) ((t)->fn=(f))
static unsigned long jiffies;
static void mod_timer(struct timer_list*t,unsigned long j){t->on=true;}
static void timer_delete_sync(struct timer_list*t){assert(!spin);t->on=false;}
struct mutex{int x;}; typedef int spinlock_t;
#define DEFINE_MUTEX(n) struct mutex n
#define spin_lock_init(l)
#define spin_lock_irqsave(l,f) do{f=0;assert(!spin);spin=1;}while(0)
#define spin_unlock_irqrestore(l,f) do{(void)f;spin=0;}while(0)
#define lockdep_assert_held(l) assert(_Generic((l),struct mutex*:mtx,spinlock_t*:spin))
static inline void un_m(int*x){mtx=0;} static inline void un_s(int*x){spin=0;}
static inline int lk_m(void){assert(!mtx&&!spin);return mtx=1;} static inline int lk_s(void){assert(!spin);return spin=1;}
#define guard_mutex(l) int _gm __attribute__((cleanup(un_m)))=lk_m();(void)_gm;(void)(l)
#define guard_spinlock_irqsave(l) int _gs __attribute__((cleanup(un_s)))=lk_s();(void)_gs;(void)(l)
#define guard(k) guard_##k
#define scoped_guard(k,l) for(int _g __attribute__((cleanup(un_s)))=lk_s(),_o=1;_o&&_g;_o=0)
struct arm_smccc_res{unsigned long a0,a1;};
void smc(int cmd,struct arm_smccc_res*r); u32 rd(int reg); void wr(int reg,u32 v); void us(int n);
#define arm_smccc_smc(a,cmd,c,d,e,f,g,h,r) smc(cmd,r)
#define usleep_range(a,b) do{assert(!spin);us(a);}while(0)
#define readx_poll_timeout(op,arg,val,cond,sl,to) ({int _t=0,_r=0;assert(!spin);for(;;){val=op(arg);if(cond)break;if(_t>(to)){_r=-ETIMEDOUT;break;}us(sl);_t+=sl;}_r;})
#define dev_info(d,...) ((void)0)
#define dev_dbg(d,...) ((void)0)
#define dev_err(d,...) (errs++,quiet?0:printf("    log: " __VA_ARGS__))
extern int errs,quiet;
struct mtk_dvfsrc; struct dvfsrc_opp{u32 vcore_opp,dram_opp,emi_opp;};
struct ops{void(*set_dram_peak_bw)(struct mtk_dvfsrc*,u64);void(*set_vcore_level)(struct mtk_dvfsrc*,u32);void(*set_dram_hrt_bw)(struct mtk_dvfsrc*,u64);};
struct dvfsrc_scale;
struct mtk_dvfsrc{struct device*dev;void*regs;const struct ops*dvd;struct dvfsrc_scale*scale;};
enum{DVFSRC_SW_REQ_BOOT=0x10,DVFSRC_SW_REQ=0x18,DVFSRC_SW_PEAK_BW=0x1f4,DVFSRC_SW_BW_INIT=0x200,DVFSRC_SW_HRT_BW=0x20c};
#define dvfsrc_readl(d,r) rd(r)
#define dvfsrc_writel(d,r,v) wr(r,v)
static struct dvfsrc_opp cur; const struct dvfsrc_opp*level(void);
#define dvfsrc_get_current_opp(d) level()
static void sp(struct mtk_dvfsrc*d,u64 b){u64 v=(b/1000+99)/100;wr(DVFSRC_SW_PEAK_BW,v>1023?1023:v);}
static void sh(struct mtk_dvfsrc*d,u64 b){u64 v=(b/1000+29)/30;wr(DVFSRC_SW_HRT_BW,v>1023?1023:v);}
static void sv(struct mtk_dvfsrc*d,u32 l){wr(DVFSRC_SW_REQ,(rd(DVFSRC_SW_REQ)&~0x70)|l<<4);}
static void dvfsrc_set_dram_level_v4(struct mtk_dvfsrc*d,u32 l){wr(DVFSRC_SW_REQ,(rd(DVFSRC_SW_REQ)&~0xf000)|l<<12);}
static struct device D; static void*drv;
#define dev_get_drvdata(d) drv
#define platform_get_drvdata(d) drv
#define devm_kzalloc(d,s,g) calloc(1,s)
#define kstrtoint(v,b,m) (*(m)=atoi(v),0)
#define sysfs_emit sprintf
#define sysfs_emit_at(b,l,...) sprintf((b)+(l),__VA_ARGS__)
/* Registers of the other blocks: the model gives the address back, and reads it with xrd() */
u32 xrd(uint64_t a); extern int no_deep;
#define devm_ioremap(d,p,n) ((void*)(uintptr_t)(p))
#define readl(a) xrd((uint64_t)(uintptr_t)(a))
static void mt6897_sleep_no_deep(void){no_deep++;}
extern int cpukhz;
#define for_each_online_cpu(c) for(c=0;c<8;c++)
#define arch_scale_cpu_capacity(c) ((c)<4?300:900)
static u64 get_cpu_idle_time_us(int c,u64*w){static u64 n;n+=1000;*w=n;return 1;}
#define cpufreq_quick_get(c) cpukhz
#define cpufreq_get_hw_max_freq(c) 3000000
