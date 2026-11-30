/* Run a function in a thread with a small, fixed stack.
 *
 * Tests for unbounded recursion cannot rely on the default stack: how deep a
 * document must be to overflow it depends on its size (8 MiB with glibc, much
 * less on musl or Windows) and on the frame size the compiler picks, so a
 * Release build may survive a depth that crashes a Debug one. With a small
 * stack, a moderately deep document overflows any recursive version while an
 * iterative one needs only a few frames. Build the input in the main thread
 * and run only the call under test here.
 *
 * Windows uses its own threads, so that the tests need no pthreads DLL. */

#ifndef SMALL_STACK_H
#define SMALL_STACK_H

#include <stddef.h>

#ifdef _WIN32
	#include <windows.h>
#else
	#include <pthread.h>
#endif

#define SMALL_STACK_SIZE ((size_t)128 * 1024)

#ifdef _WIN32
struct small_stack_call
{
	void *(*fn)(void *);
	void *arg;
};

static DWORD WINAPI small_stack_trampoline(LPVOID p)
{
	struct small_stack_call *call = p;

	call->fn(call->arg);
	return 0;
}
#endif

/* Run fn(arg) in a thread with a SMALL_STACK_SIZE stack and wait for it.
 * Returns 0 on success. */
static int run_on_small_stack(void *(*fn)(void *), void *arg)
{
#ifdef _WIN32
	struct small_stack_call call = {fn, arg};
	HANDLE thread = CreateThread(NULL,
		SMALL_STACK_SIZE,
		small_stack_trampoline,
		&call,
		STACK_SIZE_PARAM_IS_A_RESERVATION,
		NULL);

	if (!thread)
		return -1;
	if (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0) {
		CloseHandle(thread);
		return -1;
	}
	CloseHandle(thread);
	return 0;
#else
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
#endif
}

#endif /* SMALL_STACK_H */
