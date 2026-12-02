/* -*- Mode: C; tab-width: 8; indent-tabs-mode: t; c-basic-offset: 8 -*- */
/**************************************************************************
 *
 * Copyright (c) 2026 The pupnp contributors
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * * Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 * * Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL INTEL OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 **************************************************************************/

/*!
 * \file
 * \brief Regression test for GHSA-rrvq-43fw-cpw7 (virtual directory requests
 * outside the HTTP layer's limits).
 *
 * A POST to a virtual directory must be received within the limits the HTTP
 * layer applies to every other request body:
 *
 *   - a body announced larger than UpnpSetMaxContentLength() is refused with
 *     413 before the file is opened (it used to be read and kept in memory
 *     whole, even after it had been handed to the write callback);
 *   - a client that stops sending the body is dropped after the HTTP
 *     timeout (the body used to be read with no timeout at all, holding a
 *     miniserver worker for as long as the client kept the connection);
 *   - a POST to a virtual directory whose application registered no write
 *     callback is refused (the callback is optional; it used to be called
 *     through a NULL pointer).
 *
 * The other optional virtual directory callbacks are checked the same way:
 *
 *   - a GET to a virtual directory whose application registered no read
 *     callback gets 404 (read was called through a NULL pointer);
 *   - a GET with a Range header to a virtual directory whose application
 *     registered no seek callback is answered in full, the range being
 *     ignored (seek was called through a NULL pointer).
 *
 * The idle timeout of the POST body (HTTP_DEFAULT_TIMEOUT, 30 s) is lowered
 * to POST_TIMEOUT seconds through a unit-test hook, so that the stalled
 * request is dropped quickly.
 *
 * Based on the test in the report by Travis Baldwin (w116tjb).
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
	#include <time.h>
	#include <unistd.h>

	#ifndef MSG_NOSIGNAL
		#define MSG_NOSIGNAL 0
	#endif

	/* Idle timeout of the POST body for this test, instead of
	 * HTTP_DEFAULT_TIMEOUT (30 s). */
	#define POST_TIMEOUT 1
	#define MAX_CONTENT 1000

extern void web_server_ut_set_post_timeout(int seconds);

static int g_opened_for_write;
static size_t g_written;
static int g_closes;
static int g_handle;
static const char g_content[] = "0123456789";
static size_t g_read_pos;

static int get_info(const char *filename,
	UpnpFileInfo *info,
	const void *cookie,
	const void **request_cookie)
{
	(void)filename;
	(void)cookie;
	(void)request_cookie;
	UpnpFileInfo_set_FileLength(info, (off_t)(sizeof g_content - 1));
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
	(void)cookie;
	(void)request_cookie;
	if (mode == UPNP_WRITE)
		g_opened_for_write++;
	g_read_pos = 0;
	return &g_handle;
}

static int vd_read(UpnpWebFileHandle h,
	char *buf,
	size_t len,
	const void *cookie,
	const void *request_cookie)
{
	size_t left = sizeof g_content - 1 - g_read_pos;

	(void)h;
	(void)cookie;
	(void)request_cookie;
	if (len > left)
		len = left;
	memcpy(buf, g_content + g_read_pos, len);
	g_read_pos += len;
	return (int)len;
}

static int vd_write(UpnpWebFileHandle h,
	char *buf,
	size_t len,
	const void *cookie,
	const void *request_cookie)
{
	(void)h;
	(void)buf;
	(void)cookie;
	(void)request_cookie;
	g_written += len;
	return (int)len;
}

static int vd_close(
	UpnpWebFileHandle h, const void *cookie, const void *request_cookie)
{
	(void)cookie;
	(void)request_cookie;
	if (h == &g_handle)
		g_closes++;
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

static int connect_to(const char *ip, unsigned short port)
{
	int sock;
	struct sockaddr_in addr;

	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0)
		return -1;
	#ifdef SO_NOSIGPIPE
	{
		int one = 1;
		setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
	}
	#endif
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, ip, &addr.sin_addr);
	if (connect(sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
		close(sock);
		return -1;
	}
	return sock;
}

/* Sends the headers of a POST announcing clen bytes, then the first
 * send_len bytes of the body. Returns the socket, or -1. */
static int start_post(
	const char *ip, unsigned short port, size_t clen, size_t send_len)
{
	char req[256];
	char body[4096];
	int sock;

	sock = connect_to(ip, port);
	if (sock < 0)
		return -1;
	snprintf(req,
		sizeof req,
		"POST /vd/up.bin HTTP/1.1\r\n"
		"Host: %s:%u\r\n"
		"Content-Type: application/octet-stream\r\n"
		"Content-Length: %u\r\n"
		"Connection: close\r\n\r\n",
		ip,
		port,
		(unsigned)clen);
	memset(body, 'a', sizeof body);
	send(sock, req, strlen(req), MSG_NOSIGNAL);
	while (send_len > 0) {
		size_t n = send_len < sizeof body ? send_len : sizeof body;
		if (send(sock, body, n, MSG_NOSIGNAL) <= 0)
			break;
		send_len -= n;
	}
	return sock;
}

/* Waits up to secs seconds for the status line. Returns the code, or -1. */
static int read_status(int sock, int secs)
{
	char buf[512];
	ssize_t n;
	int status = -1;
	struct timeval tv;

	tv.tv_sec = secs;
	tv.tv_usec = 0;
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	n = recv(sock, buf, sizeof buf - 1, 0);
	if (n > 0) {
		buf[n] = '\0';
		sscanf(buf, "HTTP/%*d.%*d %d", &status);
	}
	return status;
}

/* Sends a GET for /vd/file.txt with the extra header lines. Returns the
 * status code, or -1. */
static int get(const char *ip, unsigned short port, const char *extra)
{
	char req[256];
	int sock;
	int status;

	sock = connect_to(ip, port);
	if (sock < 0)
		return -1;
	snprintf(req,
		sizeof req,
		"GET /vd/file.txt HTTP/1.1\r\n"
		"Host: %s:%u\r\n"
		"%s"
		"Connection: close\r\n\r\n",
		ip,
		port,
		extra);
	send(sock, req, strlen(req), MSG_NOSIGNAL);
	status = read_status(sock, 10);
	close(sock);
	return status;
}

static int post(const char *ip, unsigned short port, size_t clen)
{
	int sock = start_post(ip, port, clen, clen);
	int status;

	if (sock < 0)
		return -1;
	status = read_status(sock, 10);
	close(sock);
	return status;
}

int main(void)
{
	int rc;
	int err = 0;
	int status;
	int sock;
	const char *ip;
	unsigned short port;
	char lo[IF_NAMESIZE + 1];
	time_t t0;

	if (!find_loopback(lo, sizeof lo)) {
		fprintf(stderr, "no loopback interface; skipping\n");
		return EXIT_SUCCESS;
	}
	rc = UpnpInit2(lo, 0);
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
	if (UpnpVirtualDir_set_GetInfoCallback(get_info) != UPNP_E_SUCCESS ||
		UpnpVirtualDir_set_OpenCallback(vd_open) != UPNP_E_SUCCESS ||
		UpnpVirtualDir_set_CloseCallback(vd_close) != UPNP_E_SUCCESS ||
		UpnpAddVirtualDir("/vd", NULL, NULL) != UPNP_E_SUCCESS ||
		UpnpSetMaxContentLength(MAX_CONTENT) != UPNP_E_SUCCESS) {
		fprintf(stderr, "web server setup failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}

	web_server_ut_set_post_timeout(POST_TIMEOUT);

	/* No write callback yet: the POST is refused, nothing is opened. */
	status = post(ip, port, 4);
	printf("POST without a write callback -> %d, %d open(s) for write\n",
		status,
		g_opened_for_write);
	if (status < 400 || g_opened_for_write != 0) {
		fprintf(stderr, "  FAIL: POST without a write callback\n");
		err = 1;
	}
	if (UpnpVirtualDir_set_WriteCallback(vd_write) != UPNP_E_SUCCESS) {
		fprintf(stderr, "set write callback failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}

	/* A body of exactly the limit is accepted. */
	status = post(ip, port, MAX_CONTENT);
	printf("POST %d bytes -> %d, %zu bytes written\n",
		MAX_CONTENT,
		status,
		g_written);
	if (status != 200 || g_written != MAX_CONTENT) {
		fprintf(stderr, "  FAIL: POST at the limit\n");
		err = 1;
	}

	/* One byte over the limit: 413, and the file is never opened. */
	g_opened_for_write = 0;
	g_written = 0;
	status = post(ip, port, MAX_CONTENT + 1);
	printf("POST %d bytes -> %d, %d open(s) for write, %zu bytes "
	       "written\n",
		MAX_CONTENT + 1,
		status,
		g_opened_for_write,
		g_written);
	if (status != 413 || g_opened_for_write != 0 || g_written != 0) {
		fprintf(stderr, "  FAIL: POST over the limit\n");
		err = 1;
	}

	/* A client that stops sending the body is dropped after the HTTP
	 * timeout, and the file is closed. */
	g_closes = 0;
	t0 = time(NULL);
	sock = start_post(ip, port, 100, 1);
	status = -1;
	if (sock >= 0) {
		status = read_status(sock, POST_TIMEOUT + 10);
		close(sock);
	}
	printf("stalled POST -> %d after %ld s, %d close(s)\n",
		status,
		(long)(time(NULL) - t0),
		g_closes);
	if (status < 400 || g_closes != 1) {
		fprintf(stderr, "  FAIL: stalled POST\n");
		err = 1;
	}

	/* No read callback yet: a GET is refused, nothing is called
	 * through a NULL pointer. */
	status = get(ip, port, "");
	printf("GET without a read callback -> %d\n", status);
	if (status != 404) {
		fprintf(stderr, "  FAIL: GET without a read callback\n");
		err = 1;
	}
	if (UpnpVirtualDir_set_ReadCallback(vd_read) != UPNP_E_SUCCESS) {
		fprintf(stderr, "set read callback failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}

	/* No seek callback: the range is ignored, the whole file is sent. */
	status = get(ip, port, "Range: bytes=1-\r\n");
	printf("GET with a Range header, no seek callback -> %d\n", status);
	if (status != 200) {
		fprintf(stderr, "  FAIL: GET with a Range header\n");
		err = 1;
	}

	UpnpFinish();
	if (!err)
		puts("poc_ghsa_rrvq_vdir_limits: PASS");

	return err ? EXIT_FAILURE : EXIT_SUCCESS;
}

#else /* _WIN32 */

int main(void)
{
	puts("SKIP: test uses POSIX sockets (not available on Windows).");
	return EXIT_SUCCESS;
}

#endif /* _WIN32 */
