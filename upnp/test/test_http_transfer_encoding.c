/* test_http_transfer_encoding.c
 *
 * Regression test: a request whose body framing is ambiguous, or whose
 * transfer coding is not the one this library implements, must be refused
 * instead of being read as a chunked body.
 *
 * parser_get_entity_read_method() chose the framing with a substring search
 * for "chunked" anywhere in the Transfer-Encoding field value, so
 * "chunkedx", "x-chunked" and "chunked, gzip" all selected chunked framing,
 * and a transfer coding the library cannot undo was never refused. It also
 * went on to ignore Content-Length as soon as a Transfer-Encoding was
 * there, without refusing the request, so "Transfer-Encoding: chunked" next
 * to "Content-Length: 5" was read as a chunked body while a recipient that
 * framed the same bytes by the Content-Length read a second request out of
 * them (RFC 9112, sections 6.1 and 6.3).
 *
 * A field value whose last coding is not chunked leaves the body with no
 * framing at all and is answered 400 (section 6.3, item 4); chunked last
 * with codings under it frames the body but cannot be undone here, and is
 * answered 501 (section 6.1).
 *
 * The requests go out as NOTIFY, since a GET has no body and the parser
 * never reaches the framing of one. The well formed chunked request is
 * checked too, so that refusing every request cannot pass.
 */

#include "upnp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
	#include <winsock2.h>
	#include <ws2tcpip.h>
typedef SOCKET sock_t;
	#define SOCK_INVALID INVALID_SOCKET
	#define sock_close closesocket
#else
	#include <arpa/inet.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
	#include <sys/time.h>
	#include <unistd.h>
typedef int sock_t;
	#define SOCK_INVALID (-1)
	#define sock_close close
#endif

#ifndef MSG_NOSIGNAL
	#define MSG_NOSIGNAL 0
#endif

/* An event body the GENA layer accepts, so that the answer to a well formed
 * request comes from the subscription lookup and not from the XML parser. */
#define EVENT_BODY \
	"<e:propertyset xmlns:e=\"urn:schemas-upnp-org:event-1-0\">" \
	"<e:property><x>1</x></e:property></e:propertyset>"

static void set_recv_timeout(sock_t fd, int seconds)
{
#ifdef _WIN32
	DWORD ms = (DWORD)seconds * 1000;

	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
#else
	struct timeval tv;

	tv.tv_sec = seconds;
	tv.tv_usec = 0;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
}

/* Sends a NOTIFY with the given extra header lines and body, and returns the
 * status code of the answer, or -1. */
static int notify(const char *ip,
	unsigned short port,
	const char *extra_headers,
	const char *body)
{
	sock_t fd;
	struct sockaddr_in addr;
	char req[1024];
	char buf[2048];
	size_t total = 0;
	int n;
	int status = -1;

	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd == SOCK_INVALID)
		return -1;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, ip, &addr.sin_addr);
	if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
		sock_close(fd);
		return -1;
	}
	set_recv_timeout(fd, 5);
	/* The miniserver only accepts a numeric ip:port Host header. */
	snprintf(req,
		sizeof req,
		"NOTIFY /evt HTTP/1.1\r\n"
		"Host: %s:%u\r\n"
		"NT: upnp:event\r\n"
		"NTS: upnp:propchange\r\n"
		"SID: uuid:no-such-subscription\r\n"
		"SEQ: 1\r\n"
		"Content-Type: text/xml\r\n"
		"%s"
		"\r\n"
		"%s",
		ip,
		port,
		extra_headers,
		body);
	send(fd, req, (int)strlen(req), MSG_NOSIGNAL);
	while (total < sizeof buf - 1 &&
		(n = recv(fd, buf + total, (int)(sizeof buf - 1 - total), 0)) >
			0) {
		total += (size_t)n;
	}
	buf[total] = '\0';
	sock_close(fd);
	if (strncmp(buf, "HTTP/", 5) == 0) {
		const char *space = strchr(buf, ' ');

		if (space)
			status = atoi(space + 1);
	}

	return status;
}

static int expect(const char *ip,
	unsigned short port,
	const char *what,
	const char *extra_headers,
	const char *body,
	int wanted)
{
	int status = notify(ip, port, extra_headers, body);

	printf("%-34s -> %d (expected %d)\n", what, status, wanted);
	if (status != wanted) {
		fprintf(stderr, "  FAIL: %s\n", what);
		return 1;
	}

	return 0;
}

int main(void)
{
	int rc;
	int err = 0;
	const char *ip;
	unsigned short port;
	char one_chunk[sizeof EVENT_BODY + 32];

	/* Keep the progress lines if the test is killed on a timeout. */
	setvbuf(stdout, NULL, _IONBF, 0);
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
	snprintf(one_chunk,
		sizeof one_chunk,
		"%x\r\n" EVENT_BODY "\r\n0\r\n\r\n",
		(unsigned)(sizeof EVENT_BODY - 1));

	/* A well formed chunked body is still read, and the answer is the one
	 * the GENA layer gives an event for a subscription it does not know. */
	err |= expect(ip,
		port,
		"Transfer-Encoding: chunked",
		"Transfer-Encoding: chunked\r\n",
		one_chunk,
		412);
	/* A coding whose name only contains "chunked" is a coding of its own,
	 * so nothing frames the body. */
	err |= expect(ip,
		port,
		"Transfer-Encoding: chunkedx",
		"Transfer-Encoding: chunkedx\r\n",
		one_chunk,
		400);
	err |= expect(ip,
		port,
		"Transfer-Encoding: x-chunked",
		"Transfer-Encoding: x-chunked\r\n",
		one_chunk,
		400);
	/* chunked has to be the last coding applied, or the body does not
	 * frame itself. */
	err |= expect(ip,
		port,
		"Transfer-Encoding: chunked, gzip",
		"Transfer-Encoding: chunked, gzip\r\n",
		one_chunk,
		400);
	err |= expect(ip,
		port,
		"Transfer-Encoding: gzip",
		"Transfer-Encoding: gzip\r\n",
		one_chunk,
		400);
	/* Two field lines are one field value of two codings. */
	err |= expect(ip,
		port,
		"Transfer-Encoding twice",
		"Transfer-Encoding: chunked\r\n"
		"Transfer-Encoding: gzip\r\n",
		one_chunk,
		400);
	/* chunked last does frame the body, but the coding under it is one
	 * this library cannot undo. */
	err |= expect(ip,
		port,
		"Transfer-Encoding: gzip, chunked",
		"Transfer-Encoding: gzip, chunked\r\n",
		one_chunk,
		501);
	/* Both framings at once: the body is read as chunked here and as the
	 * five bytes of the Content-Length by a recipient that lets that one
	 * win, which leaves the rest of the bytes to be read as a request of
	 * its own. */
	err |= expect(ip,
		port,
		"chunked and Content-Length",
		"Transfer-Encoding: chunked\r\nContent-Length: 5\r\n",
		one_chunk,
		400);

	UpnpFinish();
	if (!err)
		puts("test_http_transfer_encoding: PASS");

	return err ? EXIT_FAILURE : EXIT_SUCCESS;
}
