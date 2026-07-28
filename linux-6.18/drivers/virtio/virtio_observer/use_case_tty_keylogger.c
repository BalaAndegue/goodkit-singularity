#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_tty_keylogger.h>
#include <linux/tty_driver.h>
#include <linux/tty.h>
#include <linux/tty_ldisc.h>
#include <linux/timekeeping.h>

int run_use_case_tty_keylogger(struct virtio_obs_transporter *vo, int loop)
{
	//PROCESS LIST STRUCTS
	struct list_head *drivers_head;
	struct tty_driver *p = NULL;
	struct tty_struct *tty;
	char *names[] = { "tty_drivers" };
	struct symbol_entry **symbols;
	int nb_sym = ARRAY_SIZE(names);
	int index, num_ttys;

	u64 start_time, end_time;
	/*find process related symbols */
	symbols = symbols_multilookup(names, nb_sym);
	for (index = 0; index < nb_sym; index++) {
		if (symbols[index]) {
			print_symbol(symbols[index]);
		} else {
			printk(KERN_CRIT "############ symbol %s not found\n",
			       names[index]);
		}
	}

	start_time = ktime_get_ns();
	do {
		drivers_head = (struct list_head *)(tgva_to_virt(
			symbols[0]->st_address, vo));
		list_for_each_entry_rcu_target(p, symbols[0]->st_address,
					       tty_drivers, vo)
		{
			//here p is the tty_driver structure
			if (!p) {
			//	end_time = ktime_get_ns();
			//	pr_crit("#USECASE:TTY_KEYLOGGER,%llu\n",
			//		(unsigned long long)(end_time -
			//				     start_time));
				return 0;
			}
			num_ttys = p->num;
			printk(KERN_CRIT "Found tty driver %s, with %d ttys\n",
			       p->name, num_ttys);
			//go through the ttys
			//struct tty_struct** ttys_virt = (struct tty_struct**) tgva_to_virt((unsigned long)p->ttys, vo);
			struct tty_struct **ttys_arr =
				(struct tty_struct **)tgva_to_virt(
					(unsigned long)READ_ONCE(p->ttys), vo);
			struct tty_port **ports_arr =
				(struct tty_port **)tgva_to_virt(
					(unsigned long)READ_ONCE(p->ports), vo);

			if (!ttys_arr && !ports_arr) {
				printk(KERN_CRIT
				       "Driver %s: neither ttys[] nor ports[] available, skipping\n",
				       (char *)tgva_to_virt(
					       (unsigned long)READ_ONCE(p->name),
					       vo));
				continue;
			}
			unsigned int limit = num_ttys;
			if (limit > 10000)
				limit = 10000;
			for (index = 0; index < limit; index++) {
				if (ttys_arr) {
					unsigned long tty_tgt =
						(unsigned long)READ_ONCE(
							ttys_arr[index]);
					if (tty_tgt)
						tty = (struct tty_struct *)
							tgva_to_virt(tty_tgt,
								     vo);
				} else if (ports_arr) {
					struct tty_port *port =
						(struct tty_port *)tgva_to_virt(
							(unsigned long)READ_ONCE(
								ports_arr[index]),
							vo);
					if (port) {
						unsigned long tty_tgt =
							(unsigned long)READ_ONCE(
								port->tty);
						if (tty_tgt)
							tty = (struct tty_struct
								       *)
								tgva_to_virt(
									tty_tgt,
									vo);
					}
				}
				if (!tty)
					continue;

				struct tty_ldisc *ldisc =
					(struct tty_ldisc *)tgva_to_virt(
						(unsigned long)tty->ldisc, vo);
				struct tty_ldisc_ops *ops =
					(struct tty_ldisc_ops *)tgva_to_virt(
						(unsigned long)ldisc->ops, vo);
				unsigned long recv_buf =
					(unsigned long)ops->receive_buf;
				if (recv_buf >= 0xffffffff80000000 &&
				    recv_buf < 0xffffffff9fffffff) {
					printk(KERN_CRIT
					       "TTY %d name %s, ldisc %d, receive_buf function address: 0x%lx\n",
					       index, tty->name,
					       ldisc->ops->num, recv_buf);
				}
				tty = NULL;
			}
		}

  msleep(USECASE_LOOP_DELAY);
	} while (loop);

	end_time = ktime_get_ns();
	pr_crit("#USECASE:TTY_CHECK,%llu\n",
		(unsigned long long)(end_time - start_time));
	return 0;
}
