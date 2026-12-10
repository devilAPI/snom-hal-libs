/* SPDX-License-Identifier: GPL-2.0 */
#ifndef SNOM_LOCK_H
#define SNOM_LOCK_H

/*
 * The phone has glibc 2.19, where pthread_mutex_* lives in libpthread.  Newer
 * build hosts moved those symbols to GLIBC_2.34, which the phone does not
 * have.  These functions are short and never sleep, so a local spinlock keeps
 * the shared objects free of newer symbol versions.
 */
static volatile int snom_lock_word;

static inline void snom_lock_acquire(void)
{
	while (__sync_lock_test_and_set(&snom_lock_word, 1)) {
		while (snom_lock_word)
			__asm__ __volatile__("" ::: "memory");
	}
}

static inline void snom_lock_release(void)
{
	__sync_lock_release(&snom_lock_word);
}

#endif
