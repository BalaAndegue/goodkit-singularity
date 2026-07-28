#include "linux/module.h"
#include "linux/types.h"
#include <linux/virtio_observer_core.h>
#include <linux/virtio_observer_tools.h>
#include <linux/virtio_observer_structs.h>
#include <linux/virtio_observer_uc_microbench.h>
#include <linux/virtio_observer_uc_keyboard_sniffer.h>
#include <linux/timekeeping.h>
#include <linux/delay.h>
#include <linux/bitmap.h>

static size_t __maybe_unused bitmap_scnprintf(unsigned long *bitmap, int nbits,
					      char *buf, size_t size)
{
	/* current bit is 'cur', most recently seen range is [rbot, rtop] */
	int cur, rbot, rtop;
	bool first = true;
	size_t ret = 0;

	rbot = cur = find_first_bit(bitmap, nbits);
	while (cur < nbits) {
		rtop = cur;
		cur = find_next_bit(bitmap, nbits, cur + 1);
		if (cur < nbits && cur <= rtop + 1)
			continue;

		if (!first)
			ret += scnprintf(buf + ret, size - ret, ",");

		first = false;

		ret += scnprintf(buf + ret, size - ret, "%d", rbot);
		if (rbot < rtop)
			ret += scnprintf(buf + ret, size - ret, "-%d", rtop);

		rbot = cur;
	}
	return ret;
}


#define UC_MICROBENCH_ITER 10000
#define TEST_ITERATIONS 3
#define TEST_INTERVAL_SEC 2

/*
 * =============================================================================
 * OBS_QUEUED_SPIN_LOCK / OBS_QUEUED_SPIN_UNLOCK TEST SUITE
 * =============================================================================
 *
 * These tests validate the observer's ability to acquire and release spinlocks
 * belonging to the target VM. The observer impersonates CPU0 of the target.
 * Context: CONFIG_PARAVIRT_SPINLOCKS is enabled on the target.
 *
 * Test scenarios:
 * 1. Basic lock/unlock on uncontended lock (fast path)
 * 2. Lock acquisition timing measurement
 * 3. Multiple consecutive lock/unlock cycles
 * 4. Lock state verification after operations
 * =============================================================================
 */

int run_use_case_microbench(struct virtio_obs_transporter *vo)
{
	char *names[] = { "qnodes",	      "tasklist_lock",
			  "__per_cpu_offset", "runqueues",
			  "modules",	      "module_mutex",
			  "init_task",	      "keyboard_notifier_list" };
	unsigned long *target_per_cpu_off;
	struct qnode *qnode0;
	struct qnode *qnode1;
	struct qnode *qnode2;
	struct atomic_notifier_head *knl;
	struct symbol_entry **symbols;
	int nb_sym = ARRAY_SIZE(names);
	int index, iter;
	u64 start_time, end_time, elapsed;

	pr_crit("========================================================\n");
	pr_crit("   OBS_QUEUED_SPIN_LOCK TEST SUITE - START\n");
	pr_crit("========================================================\n");
	pr_crit("Observer impersonates CPU0 with CONFIG_PARAVIRT_SPINLOCKS\n");
	pr_crit("Each test runs %d iterations with %d second intervals\n",
		TEST_ITERATIONS, TEST_INTERVAL_SEC);
	pr_crit("========================================================\n\n");

	/* Resolve symbols from target's kallsyms */
	symbols = symbols_multilookup(names, nb_sym);
	for (index = 0; index < nb_sym; index++) {
		if (symbols[index]) {
			print_symbol(symbols[index]);
		} else {
			pr_crit("############ symbol %s not found\n",
				names[index]);
			return -ENOENT;
		}
	}

	/* Setup pointers to target structures */
	target_per_cpu_off =
		(unsigned long *)tgva_to_virt(symbols[2]->st_address, vo);
	qnode0 = (struct qnode *)tgva_to_virt(
		symbols[0]->st_address + target_per_cpu_off[0], vo);
	qnode1 = (struct qnode *)tgva_to_virt(
		symbols[0]->st_address + target_per_cpu_off[1], vo);
	qnode2 = (struct qnode *)tgva_to_virt(
		symbols[0]->st_address + target_per_cpu_off[2], vo);
	knl = (struct atomic_notifier_head *)tgva_to_virt(
		symbols[7]->st_address, vo);

	pr_crit("Target structures resolved:\n");
	pr_crit("  - qnode0 (CPU0):     %px\n", qnode0);
	pr_crit("  - qnode1 (CPU1):     %px\n", qnode1);
	pr_crit("  - qnode2 (CPU2):     %px\n", qnode2);
	pr_crit("  - keyboard_notifier: %px\n", knl);
	pr_crit("  - lock address:      %px\n", &knl->lock);
	pr_crit("\n");

	/*
	 * =========================================================================
	 * TEST 1: Basic uncontended lock/unlock (Fast Path)
	 * =========================================================================
	 * Description: Acquire and immediately release an uncontended spinlock.
	 *              This should exercise the fast path (cmpxchg succeeds).
	 *              Expected: lock->val goes 0 -> 1 -> 0
	 * =========================================================================
	 */
	/* pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 1: Basic Uncontended Lock/Unlock (Fast Path)\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("Expected behavior: Fast path cmpxchg 0->1, then release 1->0\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		pr_crit("[TEST1 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);
		pr_crit("  Before lock: lock->val = 0x%x\n",
			atomic_read(&knl->lock.rlock.raw_lock.val));

		obs_queued_spin_lock(vo, (raw_spinlock_t *)&knl->lock, qnode0);

		pr_crit("  After lock:  lock->val = 0x%x (expected: 0x1)\n",
			atomic_read(&knl->lock.rlock.raw_lock.val));

		obs_queued_spin_unlock(vo, (raw_spinlock_t *)&knl->lock);

		pr_crit("  After unlock: lock->val = 0x%x (expected: 0x0)\n",
			atomic_read(&knl->lock.rlock.raw_lock.val));
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 1 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);
 */
	/*
	 * =========================================================================
	 * TEST 2: Lock Acquisition Timing Measurement
	 * =========================================================================
	 * Description: Measure the time taken to acquire and release the lock.
	 *              Useful for performance analysis of the observer lock path.
	 * =========================================================================
	 */
	/* pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 2: Lock Acquisition Timing Measurement\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("Measures lock acquisition and release time in nanoseconds\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		pr_crit("[TEST2 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		start_time = ktime_get_ns();
		obs_queued_spin_lock(vo, (raw_spinlock_t *)&knl->lock, qnode0);
		end_time = ktime_get_ns();
		elapsed = end_time - start_time;
		pr_crit("  Lock acquisition time: %llu ns\n", elapsed);

		start_time = ktime_get_ns();
		obs_queued_spin_unlock(vo, (raw_spinlock_t *)&knl->lock);
		end_time = ktime_get_ns();
		elapsed = end_time - start_time;
		pr_crit("  Unlock release time:   %llu ns\n", elapsed);

		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 2 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);
 */
	/*
	 * =========================================================================
	 * TEST 3: Multiple Consecutive Lock/Unlock Cycles
	 * =========================================================================
	 * Description: Perform multiple rapid lock/unlock cycles to test
	 *              stability and correct qnode count management.
	 *              The qnode count should remain 0 after all operations.
	 * =========================================================================
	 */
	/* pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 3: Multiple Consecutive Lock/Unlock Cycles\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("Performs 10 rapid lock/unlock cycles per iteration\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		int cycle;

		pr_crit("[TEST3 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);
		pr_crit("  Initial qnode0->mcs.count = %d (expected: 0)\n",
			qnode0->mcs.count);

		for (cycle = 1; cycle <= 10; cycle++) {
			obs_queued_spin_lock(vo, (raw_spinlock_t *)&knl->lock,
					     qnode0);
			obs_queued_spin_unlock(vo,
					       (raw_spinlock_t *)&knl->lock);
		}

		pr_crit("  After 10 cycles: qnode0->mcs.count = %d (expected: 0)\n",
			qnode0->mcs.count);
		pr_crit("  Final lock->val = 0x%x (expected: 0x0)\n",
			atomic_read(&knl->lock.rlock.raw_lock.val));
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 3 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);
 */
	/*
	 * =========================================================================
	 * TEST 4: Lock State Verification with Hold Time
	 * =========================================================================
	 * Description: Acquire lock, hold it for 100ms, verify state during hold,
	 *              then release. This simulates holding a critical section.
	 *              Verifies that lock remains held during the sleep period.
	 * =========================================================================
	 */
	/* pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 4: Lock State Verification with Hold Time\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("Holds lock for 100ms and verifies state during hold\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		u32 val_during_hold;

		pr_crit("[TEST4 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);
		pr_crit("  Before lock: lock->val = 0x%x\n",
			atomic_read(&knl->lock.rlock.raw_lock.val));

		obs_queued_spin_lock(vo, (raw_spinlock_t *)&knl->lock, qnode0);

		pr_crit("  Lock acquired, holding for 100ms...\n");
		mdelay(100);

		val_during_hold = atomic_read(&knl->lock.rlock.raw_lock.val);
		pr_crit("  During hold: lock->val = 0x%x (expected: 0x1 or 0x3 if PV)\n",
			val_during_hold);

		if (val_during_hold == _Q_LOCKED_VAL) {
			pr_crit("  -> Standard locked state (_Q_LOCKED_VAL)\n");
		} else if (val_during_hold == (3U << _Q_LOCKED_OFFSET)) {
			pr_crit("  -> PV slow path state (_Q_SLOW_VAL)\n");
		} else {
			pr_crit("  -> UNEXPECTED state! May indicate contention\n");
		}

		obs_queued_spin_unlock(vo, (raw_spinlock_t *)&knl->lock);

		pr_crit("  After unlock: lock->val = 0x%x (expected: 0x0)\n",
			atomic_read(&knl->lock.rlock.raw_lock.val));
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 4 COMPLETE]\n\n");
 */
	/*
	 * =========================================================================
	 * RUNQUEUE LOCK TESTS - Heavily Contended Lock
	 * =========================================================================
	 * The runqueue lock (rq->__lock) is one of the most contended locks in the
	 * kernel. It protects the per-CPU runqueue and is acquired on every
	 * context switch, wake-up, and scheduler tick. This makes it ideal for
	 * testing contention scenarios with the observer.
	 * =========================================================================
	 */

	/* Setup runqueue pointers for all CPUs */
	struct rq *rq0 = (struct rq *)tgva_to_virt(
		symbols[3]->st_address + target_per_cpu_off[0], vo);
	struct rq *rq1 = (struct rq *)tgva_to_virt(
		symbols[3]->st_address + target_per_cpu_off[1], vo);
	struct rq *rq2 = (struct rq *)tgva_to_virt(
		symbols[3]->st_address + target_per_cpu_off[2], vo);

	pr_crit("========================================================\n");
	pr_crit("   RUNQUEUE LOCK TESTS - High Contention Scenarios\n");
	pr_crit("========================================================\n");
	pr_crit("  - rq0 (CPU0 runqueue): %px\n", rq0);
	pr_crit("  - rq0->__lock address: %px\n", &rq0->__lock);
	pr_crit("  - rq1 (CPU1 runqueue): %px\n", rq1);
	pr_crit("  - rq1->__lock address: %px\n", &rq1->__lock);
	pr_crit("  - rq2 (CPU2 runqueue): %px\n", rq2);
	pr_crit("  - rq2->__lock address: %px\n", &rq2->__lock);
	pr_crit("========================================================\n\n");

	/*
	 * =========================================================================
	 * TEST 5: Runqueue Lock Basic Acquisition
	 * =========================================================================
	 * Description: Basic lock/unlock on the runqueue lock.
	 *              This lock is highly contended - the target's scheduler
	 *              constantly acquires it. We may see contention paths.
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 5: Runqueue Lock Basic Acquisition\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("The rq->__lock is acquired on every context switch!\n");
	pr_crit("High probability of hitting slow/contention paths.\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		u32 val_before, val_after_lock, val_after_unlock;

		pr_crit("[TEST5 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		val_before = atomic_read(&rq0->__lock.raw_lock.val);
		pr_crit("  Before lock: rq->__lock.val = 0x%x\n", val_before);

		start_time = ktime_get_ns();
		obs_queued_spin_lock(vo, &rq0->__lock, qnode0);
		end_time = ktime_get_ns();
		elapsed = end_time - start_time;

		val_after_lock = atomic_read(&rq0->__lock.raw_lock.val);
		pr_crit("  After lock:  rq->__lock.val = 0x%x (time: %llu ns)\n",
			val_after_lock, elapsed);

		/* Check if we went through contention path */
		if (elapsed > 10000) { /* > 10us suggests contention */
			pr_crit("  -> CONTENTION DETECTED! Lock took %llu ns\n",
				elapsed);
		}

		start_time = ktime_get_ns();
		obs_queued_spin_unlock(vo, &rq0->__lock);
		end_time = ktime_get_ns();
		elapsed = end_time - start_time;

		val_after_unlock = atomic_read(&rq0->__lock.raw_lock.val);
		pr_crit("  After unlock: rq->__lock.val = 0x%x (time: %llu ns)\n",
			val_after_unlock, elapsed);
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 5 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * TEST 6: Runqueue Lock with Critical Section Read
	 * =========================================================================
	 * Description: Acquire rq lock, read scheduler state (nr_running, curr),
	 *              then release. Simulates actual introspection use case.
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 6: Runqueue Lock with Critical Section Read\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("Reads nr_running and current task while holding rq lock\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		struct task_struct *curr_task;
		unsigned int nr_running_snapshot;

		pr_crit("[TEST6 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		obs_queued_spin_lock(vo, &rq0->__lock, qnode0);

		/* Read scheduler state under lock */
		nr_running_snapshot = rq0->nr_running;
		pr_crit("  nr_running = %u\n", nr_running_snapshot);

		if (rq0->curr) {
			curr_task = (struct task_struct *)tgva_to_virt(
				(unsigned long)rq0->curr, vo);
			pr_crit("  Current task: pid=%d comm=%s\n",
				curr_task->pid, curr_task->comm);
		} else {
			pr_crit("  Current task: NULL (idle?)\n");
		}

		obs_queued_spin_unlock(vo, &rq0->__lock);

		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 6 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * TEST 7: Runqueue Lock Contention Analysis
	 * =========================================================================
	 * Description: Perform multiple rapid lock/unlock cycles on rq lock
	 *              and measure contention rate. Track how many times we
	 *              observe non-zero lock values (indicating contention).
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 7: Runqueue Lock Contention Analysis\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("10 rapid cycles per iteration, tracking contention\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		int cycle;
		int contention_count = 0;
		u64 total_lock_time = 0;
		u64 max_lock_time = 0;
		u64 min_lock_time = U64_MAX;

		pr_crit("[TEST7 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		for (cycle = 1; cycle <= 10; cycle++) {
			u32 val_before;

			val_before = atomic_read(&rq0->__lock.raw_lock.val);
			if (val_before != 0)
				contention_count++;

			start_time = ktime_get_ns();
			obs_queued_spin_lock(vo, &rq0->__lock, qnode0);
			end_time = ktime_get_ns();
			elapsed = end_time - start_time;

			total_lock_time += elapsed;
			if (elapsed > max_lock_time)
				max_lock_time = elapsed;
			if (elapsed < min_lock_time)
				min_lock_time = elapsed;

			obs_queued_spin_unlock(vo, &rq0->__lock);
		}

		pr_crit("  Contention observed: %d/10 cycles\n",
			contention_count);
		pr_crit("  Lock times - min: %llu ns, max: %llu ns, avg: %llu ns\n",
			min_lock_time, max_lock_time, total_lock_time / 10);
		pr_crit("  qnode0->mcs.count = %d (expected: 0)\n",
			qnode0->mcs.count);
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 7 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * TEST 8: Runqueue Lock Hold Under Contention
	 * =========================================================================
	 * Description: Acquire rq lock and hold it for 50ms. During this time,
	 *              the target's scheduler will try to acquire the lock,
	 *              creating real contention. Monitor lock state changes.
	 *              WARNING: This may cause scheduler delays in the target!
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 8: Runqueue Lock Hold Under Contention\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("WARNING: Holding rq lock for 50ms may delay target scheduler!\n");
	pr_crit("Monitors lock state evolution during hold period.\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		u32 val_at_acquire, val_at_10ms, val_at_30ms, val_at_release;

		pr_crit("[TEST8 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		obs_queued_spin_lock(vo, &rq0->__lock, qnode0);
		val_at_acquire = atomic_read(&rq0->__lock.raw_lock.val);
		pr_crit("  At acquire:   lock->val = 0x%x\n", val_at_acquire);

		mdelay(10);
		val_at_10ms = atomic_read(&rq0->__lock.raw_lock.val);
		pr_crit("  At +10ms:     lock->val = 0x%x\n", val_at_10ms);

		mdelay(20);
		val_at_30ms = atomic_read(&rq0->__lock.raw_lock.val);
		pr_crit("  At +30ms:     lock->val = 0x%x\n", val_at_30ms);

		/* Analyze state transitions */
		if (val_at_30ms != val_at_acquire) {
			pr_crit("  -> Lock state CHANGED during hold!\n");
			if (val_at_30ms & _Q_PENDING_MASK)
				pr_crit("     PENDING bit set - waiter in pending path\n");
			if (val_at_30ms & _Q_TAIL_MASK)
				pr_crit("     TAIL bits set - waiters in MCS queue\n");
			if ((val_at_30ms & 0xFF) == 3)
				pr_crit("     _Q_SLOW_VAL - PV waiter halted\n");
		}

		mdelay(20);
		val_at_release = atomic_read(&rq0->__lock.raw_lock.val);
		pr_crit("  At +50ms:     lock->val = 0x%x (before unlock)\n",
			val_at_release);

		obs_queued_spin_unlock(vo, &rq0->__lock);
		pr_crit("  After unlock: lock->val = 0x%x\n",
			atomic_read(&rq0->__lock.raw_lock.val));
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 8 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * CPU1 RUNQUEUE LOCK TESTS (Tests 9-11)
	 * =========================================================================
	 */
	pr_crit("========================================================\n");
	pr_crit("   CPU1 RUNQUEUE LOCK TESTS\n");
	pr_crit("========================================================\n\n");

	/*
	 * =========================================================================
	 * TEST 9: CPU1 Runqueue Lock with Critical Section Read
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 9: CPU1 Runqueue Lock with Critical Section Read\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("Reads nr_running and current task while holding rq1 lock\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		struct task_struct *curr_task;
		unsigned int nr_running_snapshot;

		pr_crit("[TEST9 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		obs_queued_spin_lock(vo, &rq1->__lock, qnode1);

		/* Read scheduler state under lock */
		nr_running_snapshot = rq1->nr_running;
		pr_crit("  nr_running = %u\n", nr_running_snapshot);

		if (rq1->curr) {
			curr_task = (struct task_struct *)tgva_to_virt(
				(unsigned long)rq1->curr, vo);
			pr_crit("  Current task: pid=%d comm=%s\n",
				curr_task->pid, curr_task->comm);
		} else {
			pr_crit("  Current task: NULL (idle?)\n");
		}

		obs_queued_spin_unlock(vo, &rq1->__lock);

		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 9 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * TEST 10: CPU1 Runqueue Lock Contention Analysis
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 10: CPU1 Runqueue Lock Contention Analysis\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("10 rapid cycles per iteration, tracking contention\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		int cycle;
		int contention_count = 0;
		u64 total_lock_time = 0;
		u64 max_lock_time = 0;
		u64 min_lock_time = U64_MAX;

		pr_crit("[TEST10 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		for (cycle = 1; cycle <= 10; cycle++) {
			u32 val_before;

			val_before = atomic_read(&rq1->__lock.raw_lock.val);
			if (val_before != 0)
				contention_count++;

			start_time = ktime_get_ns();
			obs_queued_spin_lock(vo, &rq1->__lock, qnode1);
			end_time = ktime_get_ns();
			elapsed = end_time - start_time;

			total_lock_time += elapsed;
			if (elapsed > max_lock_time)
				max_lock_time = elapsed;
			if (elapsed < min_lock_time)
				min_lock_time = elapsed;

			obs_queued_spin_unlock(vo, &rq1->__lock);
		}

		pr_crit("  Contention observed: %d/10 cycles\n",
			contention_count);
		pr_crit("  Lock times - min: %llu ns, max: %llu ns, avg: %llu ns\n",
			min_lock_time, max_lock_time, total_lock_time / 10);
		pr_crit("  qnode1->mcs.count = %d (expected: 0)\n",
			qnode1->mcs.count);
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 10 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * TEST 11: CPU1 Runqueue Lock Hold Under Contention
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 11: CPU1 Runqueue Lock Hold Under Contention\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("WARNING: Holding rq1 lock for 50ms may delay target scheduler!\n");
	pr_crit("Monitors lock state evolution during hold period.\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		u32 val_at_acquire, val_at_10ms, val_at_30ms, val_at_release;

		pr_crit("[TEST11 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		obs_queued_spin_lock(vo, &rq1->__lock, qnode1);
		val_at_acquire = atomic_read(&rq1->__lock.raw_lock.val);
		pr_crit("  At acquire:   lock->val = 0x%x\n", val_at_acquire);

		mdelay(10);
		val_at_10ms = atomic_read(&rq1->__lock.raw_lock.val);
		pr_crit("  At +10ms:     lock->val = 0x%x\n", val_at_10ms);

		mdelay(20);
		val_at_30ms = atomic_read(&rq1->__lock.raw_lock.val);
		pr_crit("  At +30ms:     lock->val = 0x%x\n", val_at_30ms);

		/* Analyze state transitions */
		if (val_at_30ms != val_at_acquire) {
			pr_crit("  -> Lock state CHANGED during hold!\n");
			if (val_at_30ms & _Q_PENDING_MASK)
				pr_crit("     PENDING bit set - waiter in pending path\n");
			if (val_at_30ms & _Q_TAIL_MASK)
				pr_crit("     TAIL bits set - waiters in MCS queue\n");
			if ((val_at_30ms & 0xFF) == 3)
				pr_crit("     _Q_SLOW_VAL - PV waiter halted\n");
		}

		mdelay(20);
		val_at_release = atomic_read(&rq1->__lock.raw_lock.val);
		pr_crit("  At +50ms:     lock->val = 0x%x (before unlock)\n",
			val_at_release);

		obs_queued_spin_unlock(vo, &rq1->__lock);
		pr_crit("  After unlock: lock->val = 0x%x\n",
			atomic_read(&rq1->__lock.raw_lock.val));
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 11 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * CPU2 RUNQUEUE LOCK TESTS (Tests 12-14)
	 * =========================================================================
	 */
	pr_crit("========================================================\n");
	pr_crit("   CPU2 RUNQUEUE LOCK TESTS\n");
	pr_crit("========================================================\n\n");

	/*
	 * =========================================================================
	 * TEST 12: CPU2 Runqueue Lock with Critical Section Read
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 12: CPU2 Runqueue Lock with Critical Section Read\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("Reads nr_running and current task while holding rq2 lock\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		struct task_struct *curr_task;
		unsigned int nr_running_snapshot;

		pr_crit("[TEST12 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		obs_queued_spin_lock(vo, &rq2->__lock, qnode2);

		/* Read scheduler state under lock */
		nr_running_snapshot = rq2->nr_running;
		pr_crit("  nr_running = %u\n", nr_running_snapshot);

		if (rq2->curr) {
			curr_task = (struct task_struct *)tgva_to_virt(
				(unsigned long)rq2->curr, vo);
			pr_crit("  Current task: pid=%d comm=%s\n",
				curr_task->pid, curr_task->comm);
		} else {
			pr_crit("  Current task: NULL (idle?)\n");
		}

		obs_queued_spin_unlock(vo, &rq2->__lock);

		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 12 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * TEST 13: CPU2 Runqueue Lock Contention Analysis
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 13: CPU2 Runqueue Lock Contention Analysis\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("10 rapid cycles per iteration, tracking contention\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		int cycle;
		int contention_count = 0;
		u64 total_lock_time = 0;
		u64 max_lock_time = 0;
		u64 min_lock_time = U64_MAX;

		pr_crit("[TEST13 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		for (cycle = 1; cycle <= 10; cycle++) {
			u32 val_before;

			val_before = atomic_read(&rq2->__lock.raw_lock.val);
			if (val_before != 0)
				contention_count++;

			start_time = ktime_get_ns();
			obs_queued_spin_lock(vo, &rq2->__lock, qnode2);
			end_time = ktime_get_ns();
			elapsed = end_time - start_time;

			total_lock_time += elapsed;
			if (elapsed > max_lock_time)
				max_lock_time = elapsed;
			if (elapsed < min_lock_time)
				min_lock_time = elapsed;

			obs_queued_spin_unlock(vo, &rq2->__lock);
		}

		pr_crit("  Contention observed: %d/10 cycles\n",
			contention_count);
		pr_crit("  Lock times - min: %llu ns, max: %llu ns, avg: %llu ns\n",
			min_lock_time, max_lock_time, total_lock_time / 10);
		pr_crit("  qnode2->mcs.count = %d (expected: 0)\n",
			qnode2->mcs.count);
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 13 COMPLETE]\n\n");
	msleep(TEST_INTERVAL_SEC * 1000);

	/*
	 * =========================================================================
	 * TEST 14: CPU2 Runqueue Lock Hold Under Contention
	 * =========================================================================
	 */
	pr_crit("--------------------------------------------------------\n");
	pr_crit("TEST 14: CPU2 Runqueue Lock Hold Under Contention\n");
	pr_crit("--------------------------------------------------------\n");
	pr_crit("WARNING: Holding rq2 lock for 50ms may delay target scheduler!\n");
	pr_crit("Monitors lock state evolution during hold period.\n\n");

	for (iter = 1; iter <= TEST_ITERATIONS; iter++) {
		u32 val_at_acquire, val_at_10ms, val_at_30ms, val_at_release;

		pr_crit("[TEST14 - Iteration %d/%d]\n", iter, TEST_ITERATIONS);

		obs_queued_spin_lock(vo, &rq2->__lock, qnode2);
		val_at_acquire = atomic_read(&rq2->__lock.raw_lock.val);
		pr_crit("  At acquire:   lock->val = 0x%x\n", val_at_acquire);

		mdelay(10);
		val_at_10ms = atomic_read(&rq2->__lock.raw_lock.val);
		pr_crit("  At +10ms:     lock->val = 0x%x\n", val_at_10ms);

		mdelay(20);
		val_at_30ms = atomic_read(&rq2->__lock.raw_lock.val);
		pr_crit("  At +30ms:     lock->val = 0x%x\n", val_at_30ms);

		/* Analyze state transitions */
		if (val_at_30ms != val_at_acquire) {
			pr_crit("  -> Lock state CHANGED during hold!\n");
			if (val_at_30ms & _Q_PENDING_MASK)
				pr_crit("     PENDING bit set - waiter in pending path\n");
			if (val_at_30ms & _Q_TAIL_MASK)
				pr_crit("     TAIL bits set - waiters in MCS queue\n");
			if ((val_at_30ms & 0xFF) == 3)
				pr_crit("     _Q_SLOW_VAL - PV waiter halted\n");
		}

		mdelay(20);
		val_at_release = atomic_read(&rq2->__lock.raw_lock.val);
		pr_crit("  At +50ms:     lock->val = 0x%x (before unlock)\n",
			val_at_release);

		obs_queued_spin_unlock(vo, &rq2->__lock);
		pr_crit("  After unlock: lock->val = 0x%x\n",
			atomic_read(&rq2->__lock.raw_lock.val));
		pr_crit("  [ITERATION %d COMPLETE]\n\n", iter);

		if (iter < TEST_ITERATIONS) {
			pr_crit("  Waiting %d seconds before next iteration...\n\n",
				TEST_INTERVAL_SEC);
			msleep(TEST_INTERVAL_SEC * 1000);
		}
	}

	pr_crit("[TEST 14 COMPLETE]\n\n");

	pr_crit("========================================================\n");
	pr_crit("   OBS_QUEUED_SPIN_LOCK TEST SUITE - FINISHED\n");
	pr_crit("========================================================\n");
	pr_crit("All tests completed. Check dmesg for detailed results.\n");
	pr_crit("========================================================\n");

	return 0;
}

/* int run_use_case_microbench(struct virtio_obs_transporter* vo) {
	//TODO put the comm of the process to be monitored as argument of this function
	char* names[] = {"qnodes", "tasklist_lock","__per_cpu_offset","runqueues","modules","module_mutex","init_task","keyboard_notifier_list"};
	rwlock_t* target_tasklock;
	unsigned long* target_per_cpu_offset;
	struct qnode* qnode0;
	  struct atomic_notifier_head* knl;
	struct symbol_entry** symbols;
	int nb_sym = ARRAY_SIZE(names);
	int index;
	u32 count;
	u64 time_tot,start_time, end_time;
	
	symbols = symbols_multilookup(names, nb_sym);
	for (index = 0; index < nb_sym; index++) {
		if (symbols[index]) {
			print_symbol(symbols[index]);
		} else {
			printk(KERN_CRIT "############ symbol %s not found\n", names[index]);
		}
	}



	time_tot=0;
	/// locking 
	//rw lock on keyboard
	knl = (struct atomic_notifier_head*)(tgva_to_virt(symbols[7]->st_address, vo));
	target_per_cpu_offset = (unsigned long*) tgva_to_virt(symbols[2]->st_address, vo);
	qnode0 = (struct qnode*) tgva_to_virt(symbols[0]->st_address + target_per_cpu_offset[0], vo);
	target_tasklock = (rwlock_t*)  tgva_to_virt(symbols[1]->st_address, vo);
	for(count=0;count<UC_MICROBENCH_ITER;count++){

		start_time = ktime_get_ns();
		obs_qrspin_lock(vo, target_tasklock, qnode0);
		end_time = ktime_get_ns();

		obs_qrspin_unlock(vo, target_tasklock);
		time_tot+=end_time - start_time;
		
		asm volatile("lfence" ::: "memory");

	}
	pr_crit("#USECASE:RW_lock,%llu\n",time_tot/UC_MICROBENCH_ITER);
	time_tot=0;

	//spin lock on runque
  	//struct rq* rq = (struct rq*) tgva_to_virt(symbols[3]->st_address + target_per_cpu_offset[0], vo) ;
	for(count=0;count<UC_MICROBENCH_ITER;count++){
		start_time = ktime_get_ns();
		obs_queued_spin_lock(vo, (struct raw_spinlock *) &knl->lock, qnode0);
		//obs_queued_spin_lock(vo,&rq->lock, qnode0);
		end_time = ktime_get_ns();

		obs_queued_spin_unlock(vo, (struct raw_spinlock *) &knl->lock);
		//obs_queued_spin_unlock(vo, &rq->lock);
		time_tot+=end_time - start_time;
		
		asm volatile("lfence" ::: "memory");
	}
	pr_crit("#USECASE:spin_lock,%llu\n",time_tot/UC_MICROBENCH_ITER);
	time_tot=0;

	/// memory region
	//direct maping
	//force to recompute all is related to this value
	volatile u64 addr = symbols[6]->st_address;
	for(count=0;count<UC_MICROBENCH_ITER;count++){
		start_time = ktime_get_ns();
		tgva_to_virt(addr, vo);
		end_time = ktime_get_ns();
		time_tot+=end_time - start_time;
		
		asm volatile("lfence" ::: "memory");
	}
	pr_crit("#USECASE:DIRECT_MAPING,%llu\n",time_tot/UC_MICROBENCH_ITER);

	// module vmalloc (module)
	// force to recompute all is related to this value
	struct module* mod = NULL;
	//find fist module load
	list_for_each_entry_rcu_target(mod, symbols[4]->st_address, list, vo)
		{break;}

	time_tot=0;
	for(count=0;count<UC_MICROBENCH_ITER;count++){
		start_time = ktime_get_ns();
		tgva_to_virt((volatile u64)mod, vo);
		end_time = ktime_get_ns();
		time_tot+=end_time - start_time;
		
		asm volatile("lfence" ::: "memory");
	}
	pr_crit("#USECASE:VMALLOC,%llu\n",time_tot/UC_MICROBENCH_ITER);

	// mutex test on module_mutex
	time_tot=0;
	struct mutex* target_module_mutex = (struct mutex*) tgva_to_virt(symbols[5]->st_address, vo);
	for(count=0;count<UC_MICROBENCH_ITER;count++){
		start_time = ktime_get_ns();
		obs_mutex_lock(target_module_mutex, (unsigned long)symbols[6]->st_address, TASK_UNINTERRUPTIBLE, vo, qnode0);
		end_time = ktime_get_ns();

		obs_mutex_unlock(target_module_mutex, vo, qnode0);
		time_tot+=end_time - start_time;
		
		asm volatile("lfence" ::: "memory");
	}
	pr_crit("#USECASE:MUTEX,%llu\n",time_tot/UC_MICROBENCH_ITER);

	return 0;
}
 */