/* test_webserver_vdir_query.c
 *
 * The request path is percent-decoded before dot segments are removed, and
 * remove_dots() stops at the first '?' or '#'. A '?' or '#' encoded in the
 * path (%3F, %23) became a delimiter once decoded, so a virtual directory
 * got every "../" after it unchecked:
 *     GET /vd/%3F/../../../../etc/passwd ->
 * get_info("/vd/?/../../../../etc/passwd") The document root branch opens only
 * the checked part (GHSA-gjgg-q6hf-2x3j); a virtual directory gets the whole
 * string, so such requests are refused.
 *
 * A real query, an encoded delimiter inside the query and other escapes in
 * the path must still reach the virtual directory as before.
 *
 * Set UPNP_TEST_PORT to choose the server port (default: any).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32

	#include "upnp.h"

	#include <arpa/inet.h>
	#include <ifaddrs.h>
	#include <net/if.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
	#include <unistd.h>

static char g_seen[512];
static int g_calls;
static int g_handle;

static int get_info(const char *filename,
	UpnpFileInfo *info,
	const void *cookie,
	const void **request_cookie)
{
	(void)cookie;
	(void)request_cookie;
	snprintf(g_seen, sizeof g_seen, "%s", filename);
	g_calls++;
	UpnpFileInfo_set_FileLength(info, 0);
	UpnpFileInfo_set_IsReadable(info, 1);
	UpnpFileInfo_set_IsDirectory(info, 0);
	UpnpFileInfo_set_ContentType(info, "text/plain");
	return 0;
}

static UpnpWebFileHandle vd_open(const char *filename,
	enum UpnpOpenFileMode mode,
	const void *cookie,
	const void *request_cookie)
{
	(void)filename;
	(void)mode;
	(void)cookie;
	(void)request_cookie;
	return &g_handle;
}

static int vd_read(UpnpWebFileHandle h,
	char *buf,
	size_t len,
	const void *cookie,
	const void *request_cookie)
{
	(void)h;
	(void)buf;
	(void)len;
	(void)cookie;
	(void)request_cookie;
	return 0;
}

static int vd_close(
	UpnpWebFileHandle h, const void *cookie, const void *request_cookie)
{
	(void)h;
	(void)cookie;
	(void)request_cookie;
	return 0;
}

/* Copies the name of an up IPv4 loopback interface. */
static int find_loopback(char *name, size_t name_size)
{
	struct ifaddrs *ifap;
	struct ifaddrs *ifa;
	int found = 0;

	if (getifaddrs(&ifap) != 0)
		return 0;
	for (ifa = ifap; ifa != NULL; ifa = ifa->ifa_next) {
		if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET ||
			!(ifa->ifa_flags & IFF_LOOPBACK) ||
			!(ifa->ifa_flags & IFF_UP))
			continue;
		snprintf(name, name_size, "%s", ifa->ifa_name);
		found = 1;
		break;
	}
	freeifaddrs(ifap);
	return found;
}

/* Sends a GET of path; returns the status code, or -1. */
static int get(const char *ip, unsigned short port, const char *path)
{
	int sock;
	struct sockaddr_in addr;
	struct timeval tv = {5, 0};
	char req[512];
	char buf[1024];
	ssize_t n;
	size_t total = 0;
	int status = -1;

	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0)
		return -1;
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, ip, &addr.sin_addr);
	if (connect(sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
		close(sock);
		return -1;
	}
	snprintf(req,
		sizeof req,
		"GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\n\r\n",
		path,
		ip,
		port);
	send(sock, req, strlen(req), 0);
	while (total < sizeof buf - 1 &&
		(n = recv(sock, buf + total, sizeof buf - 1 - total, 0)) > 0)
		total += (size_t)n;
	buf[total] = '\0';
	close(sock);
	sscanf(buf, "HTTP/%*d.%*d %d", &status);
	return status;
}

static int check(const char *ip,
	unsigned short port,
	const char *path,
	int want_status,
	const char *want_seen)
{
	int status;

	g_seen[0] = '\0';
	g_calls = 0;
	status = get(ip, port, path);
	printf("GET %s -> %d, get_info %s%s\n",
		path,
		status,
		g_calls ? "got " : "not called",
		g_calls ? g_seen : "");
	if (status != want_status ||
		(want_seen ? (g_calls == 0 || strcmp(g_seen, want_seen) != 0)
			   : g_calls != 0)) {
		fprintf(stderr, "  FAIL: %s\n", path);
		return 1;
	}
	return 0;
}

int main(void)
{
	int err = 0;
	const char *ip;
	unsigned short port;
	unsigned short want_port = 0;
	const char *env = getenv("UPNP_TEST_PORT");
	char lo[IF_NAMESIZE + 1];

	if (env)
		want_port = (unsigned short)atoi(env);
	if (!find_loopback(lo, sizeof lo)) {
		fprintf(stderr, "no loopback interface; skipping\n");
		return EXIT_SUCCESS;
	}
	if (UpnpInit2(lo, want_port) != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpInit2 failed; skipping (no network?)\n");
		return EXIT_SUCCESS;
	}
	ip = UpnpGetServerIpAddress();
	port = UpnpGetServerPort();
	if (UpnpVirtualDir_set_GetInfoCallback(get_info) != UPNP_E_SUCCESS ||
		UpnpVirtualDir_set_OpenCallback(vd_open) != UPNP_E_SUCCESS ||
		UpnpVirtualDir_set_ReadCallback(vd_read) != UPNP_E_SUCCESS ||
		UpnpVirtualDir_set_CloseCallback(vd_close) != UPNP_E_SUCCESS ||
		UpnpAddVirtualDir("/vd", NULL, NULL) != UPNP_E_SUCCESS) {
		fprintf(stderr, "web server setup failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}

	/* An encoded delimiter in the path: refused, the app sees nothing. */
	err |= check(ip, port, "/vd/%3F/../../../../etc/passwd", 400, NULL);
	err |= check(ip, port, "/vd/%3f/../../x", 400, NULL);
	err |= check(ip, port, "/vd/%23/../../../../etc/passwd", 400, NULL);
	/* Unchanged: a real query, an encoded '?' inside the query, other
	 * escapes in the path. */
	err |= check(ip, port, "/vd/a.txt?x=../y", 200, "/vd/a.txt?x=../y");
	err |= check(ip, port, "/vd/a.txt?x=%3F", 200, "/vd/a.txt?x=?");
	err |= check(ip, port, "/vd/a%20b.txt", 200, "/vd/a b.txt");

	UpnpFinish();
	if (!err)
		puts("test_webserver_vdir_query: PASS");

	return err ? EXIT_FAILURE : EXIT_SUCCESS;
}

#else /* _WIN32 */

int main(void)
{
	puts("SKIP: test uses POSIX sockets (not available on Windows).");
	return EXIT_SUCCESS;
}

#endif /* _WIN32 */
