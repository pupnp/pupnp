/* test_subscribe_out_sid.c
 *
 * Regression test for PR #720.
 *
 * The SubsId argument of UpnpSubscribe() is an output, so the caller need
 * not initialize it, but UpnpSubscribe() copied it into a temporary string
 * with strdup() before doing anything else, reading past the caller's
 * buffer until it found a NUL.
 *
 * The test puts a Upnp_SID with no NUL in it at the very end of a page
 * followed by an inaccessible page, and calls UpnpSubscribe() with an
 * invalid handle. Reading past the Upnp_SID faults; without the read, the
 * call returns UPNP_E_INVALID_HANDLE.
 */

#include "upnp.h"

#include <stdio.h>
#include <stdlib.h>

#if !defined(_WIN32) && defined(UPNP_HAVE_CLIENT) && defined(UPNP_HAVE_GENA)
	#include <string.h>
	#include <sys/mman.h>
	#include <unistd.h>

int main(void)
{
	long page = sysconf(_SC_PAGESIZE);
	char *pages;
	char *sid;
	int timeout = 1800;
	int rc;

	rc = UpnpInit2(NULL, 0);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr,
			"UpnpInit2 failed (%d); skipping (no network?)\n",
			rc);
		return EXIT_SUCCESS;
	}

	pages = mmap(NULL,
		(size_t)(2 * page),
		PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS,
		-1,
		0);
	if (pages == MAP_FAILED ||
		mprotect(pages + page, (size_t)page, PROT_NONE) != 0) {
		perror("mmap/mprotect");
		UpnpFinish();
		return EXIT_FAILURE;
	}
	/* The SID ends where the inaccessible page starts, with no NUL. */
	sid = pages + page - sizeof(Upnp_SID);
	memset(sid, 'A', sizeof(Upnp_SID));

	rc = UpnpSubscribe(-1, "http://127.0.0.1:1/event", &timeout, sid);

	munmap(pages, (size_t)(2 * page));
	UpnpFinish();

	if (rc != UPNP_E_INVALID_HANDLE) {
		fprintf(stderr,
			"FAIL: UpnpSubscribe returned %d, expected %d\n",
			rc,
			UPNP_E_INVALID_HANDLE);
		return EXIT_FAILURE;
	}
	printf("PASS: UpnpSubscribe did not read the output SID\n");
	return EXIT_SUCCESS;
}
#else
int main(void)
{
	puts("SKIP: needs POSIX mmap() and the client GENA API.");
	return EXIT_SUCCESS;
}
#endif
