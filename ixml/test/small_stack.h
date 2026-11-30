/* Run a function in a thread with a small, fixed stack.
 *
 * Tests for unbounded recursion cannot rely on the default stack: how deep a
 * document must be to overflow it depends on its size (8 MiB with glibc, much
 * less on musl or Windows) and on the frame size the compiler picks, so a
 * Release build may survive a depth that crashes a Debug one. With a small
 * stack, a moderately deep document overflows any recursive version while an
 * iterative one needs only a few frames. Build the input in the main thread
 * and run only the call under test here. */

#ifndef SMALL_STACK_H
#define SMALL_STACK_H

#include <pthread.h>
#include <stddef.h>

#define SMALL_STACK_SIZE ((size_t)128 * 1024)

/* Run fn(arg) in a thread with a SMALL_STACK_SIZE stack and wait for it.
 * Returns 0 on success. */
static int run_on_small_stack(void *(*fn)(void *), void *arg)
{
	pthread_attr_t attr;
	pthread_t thread;
	int rc;

	if (pthread_attr_init(&attr) != 0)
		return -1;
	rc = pthread_attr_setstacksize(&attr, SMALL_STACK_SIZE);
	if (rc == 0)
		rc = pthread_create(&thread, &attr, fn, arg);
	pthread_attr_destroy(&attr);
	if (rc == 0)
		rc = pthread_join(thread, NULL);
	return rc;
}

#endif /* SMALL_STACK_H */
