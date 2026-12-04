/* test_webserver_te_http10.c
 *
 * Regression test: a request that announced HTTP/1.0 must not be answered
 * with "Transfer-Encoding: chunked".
 *
 * CheckOtherHTTPHeaders() set RespInstr->IsChunkActive for any TE header in
 * the request without looking at its HTTP version, and nothing cleared it
 * again for a file under the document root. "GET /hello.txt HTTP/1.0" with
 * a TE header was answered with "HTTP/1.0 200 OK", "Transfer-Encoding:
 * chunked", no Content-Length and a chunk framed body, which an HTTP/1.0
 * recipient must ignore the header of and so reads as body bytes (RFC 9112,
 * section 6.1).
 *
 * The HTTP/1.1 case next to it is checked too, so the fix cannot stop
 * chunking a response that may be chunked.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32

	#include "upnp.h"

	#include <arpa/inet.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
	#include <unistd.h>

	#ifndef MSG_NOSIGNAL
		#define MSG_NOSIGNAL 0
	#endif

/* Sends a GET for /hello.txt with the given version and TE header and copies
 * the whole reply to buf. Returns the status code, or -1. */
static int get_with_te(const char *ip,
	unsigned short port,
	const char *version,
	char *buf,
	size_t buf_size)
{
	int sock;
	struct sockaddr_in addr;
	char req[256];
	ssize_t n;
	size_t total = 0;
	int status = -1;

	buf[0] = '\0';
	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0)
		return -1;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, ip, &addr.sin_addr);
	if (connect(sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
		close(sock);
		return -1;
	}
	/* The miniserver only accepts a numeric ip:port Host header. */
	snprintf(req,
		sizeof req,
		"GET /hello.txt %s\r\n"
		"Host: %s:%u\r\n"
		"TE: trailers\r\n"
		"Connection: close\r\n\r\n",
		version,
		ip,
		port);
	send(sock, req, strlen(req), MSG_NOSIGNAL);
	while (total < buf_size - 1 &&
		(n = recv(sock, buf + total, buf_size - 1 - total, 0)) > 0) {
		total += (size_t)n;
	}
	buf[total] = '\0';
	close(sock);
	if (total > 0)
		sscanf(buf, "HTTP/%*d.%*d %d", &status);

	return status;
}

int main(void)
{
	int rc;
	int err = 0;
	const char *ip;
	unsigned short port;
	char buf[2048];
	int status;
	char root[] = "/tmp/upnp_te10_XXXXXX";
	char file[sizeof root + 16];
	FILE *f;

	rc = UpnpInit2(NULL, 0);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr,
			"UpnpInit2 failed (%d); skipping (no network?)\n",
			rc);
		return EXIT_SUCCESS;
	}
	ip = UpnpGetServerIpAddress();
	port = UpnpGetServerPort();
	if (!ip || !port) {
		fprintf(stderr, "no server address; skipping\n");
		UpnpFinish();
		return EXIT_SUCCESS;
	}
	if (!mkdtemp(root)) {
		perror("mkdtemp");
		UpnpFinish();
		return EXIT_FAILURE;
	}
	snprintf(file, sizeof file, "%s/hello.txt", root);
	f = fopen(file, "w");
	if (!f) {
		perror("fopen");
		rmdir(root);
		UpnpFinish();
		return EXIT_FAILURE;
	}
	fputs("hello\n", f); /* 6 bytes */
	fclose(f);
	if (UpnpSetWebServerRootDir(root) != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpSetWebServerRootDir failed\n");
		err = 1;
	}

	if (!err) {
		/* An HTTP/1.0 requester cannot parse chunked framing. */
		status = get_with_te(ip, port, "HTTP/1.0", buf, sizeof buf);
		printf("HTTP/1.0 + TE -> %d\n", status);
		if (status != 200) {
			fprintf(stderr, "  FAIL: expected status 200\n");
			err = 1;
		}
		if (strstr(buf, "Transfer-Encoding: chunked")) {
			fprintf(stderr, "  FAIL: HTTP/1.0 reply is chunked\n");
			err = 1;
		}
		if (!strstr(buf, "Content-Length: 6")) {
			fprintf(stderr,
				"  FAIL: expected 'Content-Length: 6'\n");
			err = 1;
		}
		if (!strstr(buf, "\r\n\r\nhello\n")) {
			fprintf(stderr, "  FAIL: expected the body unframed\n");
			err = 1;
		}
		/* An HTTP/1.1 requester still gets what it asked for. */
		status = get_with_te(ip, port, "HTTP/1.1", buf, sizeof buf);
		printf("HTTP/1.1 + TE -> %d\n", status);
		if (status != 200) {
			fprintf(stderr, "  FAIL: expected status 200\n");
			err = 1;
		}
		if (!strstr(buf, "Transfer-Encoding: chunked")) {
			fprintf(stderr,
				"  FAIL: HTTP/1.1 reply is not chunked\n");
			err = 1;
		}
	}

	UpnpFinish();
	unlink(file);
	rmdir(root);
	if (!err)
		puts("test_webserver_te_http10: PASS");

	return err ? EXIT_FAILURE : EXIT_SUCCESS;
}

#else /* _WIN32 */

int main(void)
{
	puts("SKIP: test uses POSIX sockets (not available on Windows).");
	return EXIT_SUCCESS;
}

#endif /* _WIN32 */
