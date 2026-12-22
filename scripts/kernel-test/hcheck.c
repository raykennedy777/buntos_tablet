// SPDX-License-Identifier: GPL-2.0-only
/* Count h_load_next pointers that do not lead to a live task group.
 * insmod hcheck.ko groups=0x<address of task_groups>; the module never stays loaded. */
#include <linux/module.h>
#include <linux/delay.h>
#include "kernel/sched/sched.h"
static unsigned long groups;
module_param(groups, ulong, 0);
static int __init hcheck_init(void)
{
	struct list_head *head = (void *)groups;
	struct task_group *tg, *o;
	int cpu, n = 0, set = 0, stale = 0;

	rcu_barrier();
	msleep(200);
	rcu_barrier();
	rcu_read_lock();
	list_for_each_entry_rcu(tg, head, list) {
		n++;
		for_each_possible_cpu(cpu) {
			struct sched_entity *se = READ_ONCE(tg_cfs_rq(tg, cpu)->h_load_next);
			bool live = false;

			if (!se)
				continue;
			set++;
			list_for_each_entry_rcu(o, head, list)
				if (o->parent && &container_of(tg_cfs_rq(o, cpu), struct cfs_tg_state, cfs_rq)->se == se) {
					live = true;
					break;
				}
			stale += !live;
		}
	}
	rcu_read_unlock();
	pr_emerg("HCHECK groups=%d set=%d stale=%d\n", n, set, stale);
	return -EAGAIN;
}
module_init(hcheck_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("h_load_next check");
