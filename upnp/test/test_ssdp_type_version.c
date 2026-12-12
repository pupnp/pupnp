/* test_ssdp_type_version.c
 *
 * Regression test: M-SEARCH for a device or service type with a version
 * of two or more digits.
 *
 * AdvertiseAndReply() took the version of the device or service type from
 * its last character only, and compared the type names on all but the
 * last two characters of the search target. A device of version 12 was
 * then taken as version 2: a search for version 12 or 10 got no answer.
 * The name compare was a prefix compare, so a search for "device:Te:1"
 * was answered by a "device:Test:12" device.
 *
 * The versions were then read with atoi(), which accepts trailing junk,
 * signs and text, and whose overflow is undefined: with glibc a search for
 * version 4294967308 (2^32 + 12) was answered as version 12, and "abc" or
 * "-1" as a lower version.
 *
 * The test registers a device "Test:12" with a service "Svc:12" and
 * checks which search targets are answered.
 */

#include "upnp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
	#include <arpa/inet.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
	#include <sys/time.h>
	#include <unistd.h>
#endif

#define DEV_PREFIX "urn:schemas-upnp-org:device:"
#define SVC_PREFIX "urn:schemas-upnp-org:service:"
#define REPLY_WINDOW_SEC 2

#ifndef _WIN32

static int device_callback(Upnp_EventType t, void *e, void *c)
{
	(void)t;
	(void)e;
	(void)c;
	return 0;
}

static const char desc[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>" DEV_PREFIX "Test:12</deviceType>"
	"<friendlyName>typeversion</friendlyName>"
	"<manufacturer>Test</manufacturer>"
	"<modelName>Test</modelName>"
	"<UDN>uuid:typeversion-0000-0000-0000-000000000000</UDN>"
	"<serviceList><service>"
	"<serviceType>" SVC_PREFIX "Svc:12</serviceType>"
	"<serviceId>urn:upnp-org:serviceId:Svc</serviceId>"
	"<SCPDURL>/svc.xml</SCPDURL>"
	"<controlURL>/svc/control</controlURL>"
	"<eventSubURL>/svc/event</eventSubURL>"
	"</service></serviceList>"
	"</device>"
	"</root>";

/* Unicast an M-SEARCH for each of the n targets in st to the SSDP port of
 * server_ip, all at once, then collect the answers for the reply window.
 * answered[i] is set to 1 if an answer with ST st[i] arrives, else 0.
 * Returns 0, or -1 on socket error. One window for all the searches keeps
 * the test well within the CI per-test timeout. */
static int search_answered(
	const char *server_ip, const char *const *st, int *answered, size_t n)
{
	int fd;
	char req[512];
	char want[512];
	char resp[2048];
	struct sockaddr_in addr;
	struct timeval tv;
	ssize_t len;
	size_t i;

	fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0)
		return -1;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(1900);
	tv.tv_sec = REPLY_WINDOW_SEC;
	tv.tv_usec = 0;
	if (inet_pton(AF_INET, server_ip, &addr.sin_addr) != 1 ||
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0) {
		close(fd);
		return -1;
	}
	for (i = 0; i < n; i++) {
		answered[i] = 0;
		snprintf(req,
			sizeof(req),
			"M-SEARCH * HTTP/1.1\r\n"
			"HOST: 239.255.255.250:1900\r\n"
			"MAN: \"ssdp:discover\"\r\n"
			"MX: 1\r\n"
			"ST: %s\r\n\r\n",
			st[i]);
		if (sendto(fd,
			    req,
			    strlen(req),
			    0,
			    (struct sockaddr *)&addr,
			    sizeof(addr)) < 0) {
			close(fd);
			return -1;
		}
	}
	while ((len = recv(fd, resp, sizeof(resp) - 1, 0)) > 0) {
		resp[len] = '\0';
		for (i = 0; i < n; i++) {
			snprintf(want, sizeof(want), "ST: %s\r\n", st[i]);
			if (strstr(resp, want))
				answered[i] = 1;
		}
	}
	close(fd);

	return 0;
}

int main(void)
{
	static const struct
	{
		const char *st;
		int answered;
	} cases[] = {
		{DEV_PREFIX "Test:12", 1},
		{DEV_PREFIX "Test:10", 1},
		{DEV_PREFIX "Test:1", 1},
		{DEV_PREFIX "Test:13", 0},
		{DEV_PREFIX "Te:1", 0},
		{SVC_PREFIX "Svc:12", 1},
		{SVC_PREFIX "Svc:10", 1},
		{SVC_PREFIX "Svc:13", 0},
		{SVC_PREFIX "Sv:1", 0},
		{DEV_PREFIX "Test:4294967308", 0},
		{DEV_PREFIX "Test:99999999999999999999", 0},
		{DEV_PREFIX "Test:abc", 0},
		{DEV_PREFIX "Test:", 0},
		{DEV_PREFIX "Test:-1", 0},
		{DEV_PREFIX "Test: 1", 0},
		{DEV_PREFIX "Test:1x", 0},
		{SVC_PREFIX "Svc:4294967308", 0},
		{SVC_PREFIX "Svc:abc", 0},
	};
	const char *st[sizeof(cases) / sizeof(cases[0])];
	int answered[sizeof(cases) / sizeof(cases[0])];
	static const char *const root[] = {"upnp:rootdevice"};
	int root_answered;
	int rc;
	int failed = 0;
	size_t i;
	UpnpDevice_Handle h = -1;
	const char *server_ip;

	rc = UpnpInit2(NULL, 0);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr,
			"UpnpInit2 failed (%d); skipping (no network?)\n",
			rc);
		return EXIT_SUCCESS;
	}
	server_ip = UpnpGetServerIpAddress();
	if (!server_ip) {
		fprintf(stderr, "no server address; skipping\n");
		UpnpFinish();
		return EXIT_SUCCESS;
	}
	rc = UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
		desc,
		strlen(desc),
		1,
		device_callback,
		NULL,
		&h);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr, "register failed (%d)\n", rc);
		UpnpFinish();
		return EXIT_FAILURE;
	}

	/* Baseline: the device answers a root device search. */
	rc = search_answered(server_ip, root, &root_answered, 1);
	if (rc != 0 || !root_answered) {
		fprintf(stderr,
			"Baseline failed (%d); skipping (environment?)\n",
			rc);
		UpnpFinish();
		return EXIT_SUCCESS;
	}

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
		st[i] = cases[i].st;
	if (search_answered(server_ip,
		    st,
		    answered,
		    sizeof(cases) / sizeof(cases[0])) != 0) {
		fprintf(stderr, "search failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		printf("%s: answered %d, expected %d\n",
			cases[i].st,
			answered[i],
			cases[i].answered);
		if (answered[i] != cases[i].answered)
			failed = 1;
	}
	UpnpFinish();
	if (failed) {
		fprintf(stderr, "test_ssdp_type_version: FAIL\n");
		return EXIT_FAILURE;
	}

	puts("test_ssdp_type_version: PASS");

	return EXIT_SUCCESS;
}

#else /* _WIN32 */

int main(void)
{
	/* Raw POSIX sockets; not exercised on Windows. */
	return EXIT_SUCCESS;
}

#endif /* !_WIN32 */
