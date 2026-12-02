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
 * \brief A GENA notification tries a bounded number of delivery URLs.
 *
 * A subscriber chooses the delivery URLs of its subscription (CALLBACK
 * header), and a notification tries them in turn until one answers, each
 * with its own connect, send and receive timeouts. With no limit, a
 * subscription listing many unreachable URLs held a thread of the send
 * thread pool for the sum of all those timeouts.
 *
 * The delivery URLs here all point to a listener that accepts and closes
 * every connection at once, so each attempt fails quickly and the listener
 * counts the attempts made for the initial event of a subscription:
 *
 * 1. A subscription listing 20 URLs: only the first MAX_URLS are kept.
 * 2. With the notification deadline set to 0 s through a unit-test hook, a
 *    subscription listing 3 URLs: only the first one is tried.
 *
 * Based on the report and the test of Travis Baldwin (w116tjb).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32

	#include "UpnpSubscriptionRequest.h"
	#include "upnp.h"

	#include <arpa/inet.h>
	#include <ifaddrs.h>
	#include <net/if.h>
	#include <netinet/in.h>
	#include <pthread.h>
	#include <sys/socket.h>
	#include <sys/time.h>
	#include <unistd.h>

	/* GENA_MAX_DELIVERY_URLS in config.h (a private header). */
	#define MAX_URLS 8

extern void gena_ut_set_notify_deadline(int seconds);

static UpnpDevice_Handle g_handle = -1;
static const char *g_ip;
static unsigned short g_port;
static _Atomic int g_attempts;

static const char desc[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\"><specVersion>"
	"<major>1</major><minor>0</minor></specVersion><device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>notify limits</friendlyName>"
	"<UDN>uuid:6e071f1e-0000-4000-8000-000000000002</UDN>"
	"<serviceList><service>"
	"<serviceType>urn:schemas-upnp-org:service:Dummy:1</serviceType>"
	"<serviceId>urn:upnp-org:serviceId:Dummy1</serviceId>"
	"<SCPDURL>/scpd.xml</SCPDURL><controlURL>/ctl</controlURL>"
	"<eventSubURL>/evt</eventSubURL></service></serviceList>"
	"</device></root>";

static int device_callback(Upnp_EventType type, void *event, void *cookie)
{
	(void)cookie;
	if (type == UPNP_EVENT_SUBSCRIPTION_REQUEST) {
		const UpnpSubscriptionRequest *req = event;
		const char *names[1] = {"Var"};
		const char *values[1] = {"1"};

		UpnpAcceptSubscription(g_handle,
			UpnpSubscriptionRequest_get_UDN_cstr(req),
			UpnpSubscriptionRequest_get_ServiceId_cstr(req),
			names,
			values,
			1,
			UpnpSubscriptionRequest_get_SID_cstr(req));
	}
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

/* Listens on an ephemeral port of g_ip; returns the socket, sets *bound. */
static int listen_any(unsigned short *bound)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof addr;
	int sock = socket(AF_INET, SOCK_STREAM, 0);

	if (sock < 0)
		return -1;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	inet_pton(AF_INET, g_ip, &addr.sin_addr);
	if (bind(sock, (struct sockaddr *)&addr, sizeof addr) != 0 ||
		listen(sock, 64) != 0 ||
		getsockname(sock, (struct sockaddr *)&addr, &len) != 0) {
		close(sock);
		return -1;
	}
	*bound = ntohs(addr.sin_port);
	return sock;
}

/* A broken control point: counts each connection and closes it at once, so
 * the notification fails and the next delivery URL is tried. */
static void *counter(void *arg)
{
	int sock = (int)(long)arg;

	for (;;) {
		int conn = accept(sock, NULL, NULL);

		if (conn < 0)
			continue;
		g_attempts++;
		close(conn);
	}
	return NULL;
}

static int subscribe(const char *callback)
{
	char req[2048];
	char resp[512];
	struct sockaddr_in addr;
	struct timeval tv = {10, 0};
	int ok = 0;
	ssize_t n;
	int sock = socket(AF_INET, SOCK_STREAM, 0);

	if (sock < 0)
		return 0;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(g_port);
	inet_pton(AF_INET, g_ip, &addr.sin_addr);
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	if (connect(sock, (struct sockaddr *)&addr, sizeof addr) == 0) {
		snprintf(req,
			sizeof req,
			"SUBSCRIBE /evt HTTP/1.1\r\n"
			"Host: %s:%u\r\n"
			"CALLBACK: %s\r\n"
			"NT: upnp:event\r\n"
			"TIMEOUT: Second-1800\r\n\r\n",
			g_ip,
			g_port,
			callback);
		send(sock, req, strlen(req), 0);
		n = recv(sock, resp, sizeof resp - 1, 0);
		if (n > 0) {
			resp[n] = '\0';
			ok = strstr(resp, " 200 ") != NULL;
		}
	}
	close(sock);
	return ok;
}

/* Subscribes with urls delivery URLs on the counter and returns the number
 * of connections the initial event made, once it stopped growing. */
static int attempts_for(unsigned short port, int urls)
{
	char callback[1024];
	size_t len = 0;
	int last;
	int i;

	for (i = 0; i < urls; i++)
		len += (size_t)snprintf(callback + len,
			sizeof callback - len,
			"<http://%s:%u/%d>",
			g_ip,
			port,
			i);
	g_attempts = 0;
	if (!subscribe(callback))
		return -1;
	/* Wait until no new attempt came for 0.3 s (at most 9 s). */
	last = -1;
	for (i = 0; i < 30; i++) {
		usleep(300000);
		if (g_attempts > 0 && g_attempts == last)
			break;
		last = g_attempts;
	}
	return g_attempts;
}

int main(void)
{
	char lo[IF_NAMESIZE + 1];
	unsigned short port;
	int sock;
	int n;
	int err = 0;
	pthread_t thread;

	if (!find_loopback(lo, sizeof lo)) {
		fprintf(stderr, "no loopback interface; skipping\n");
		return EXIT_SUCCESS;
	}
	if (UpnpInit2(lo, 0) != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpInit2 failed; skipping (no network?)\n");
		return EXIT_SUCCESS;
	}
	g_ip = UpnpGetServerIpAddress();
	g_port = UpnpGetServerPort();
	sock = listen_any(&port);
	if (sock < 0 || UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
				desc,
				strlen(desc),
				1,
				device_callback,
				NULL,
				&g_handle) != UPNP_E_SUCCESS) {
		fprintf(stderr, "setup failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}
	pthread_create(&thread, NULL, counter, (void *)(long)sock);

	/* 1. Only the first MAX_URLS delivery URLs are kept. */
	n = attempts_for(port, 20);
	printf("20 delivery urls -> %d attempt(s)\n", n);
	if (n != MAX_URLS) {
		fprintf(stderr, "  FAIL: expected %d attempts\n", MAX_URLS);
		err = 1;
	}

	/* 2. Past the deadline, no further delivery URL is tried. */
	gena_ut_set_notify_deadline(0);
	n = attempts_for(port, 3);
	printf("3 delivery urls, deadline 0 s -> %d attempt(s)\n", n);
	if (n != 1) {
		fprintf(stderr, "  FAIL: expected 1 attempt\n");
		err = 1;
	}

	fflush(stdout);
	/* The counter thread never returns: do not wait for it. */
	if (err)
		_exit(EXIT_FAILURE);
	puts("test_gena_notify_limits: PASS");
	fflush(stdout);
	_exit(EXIT_SUCCESS);
}

#else /* _WIN32 */

int main(void)
{
	puts("SKIP: test uses POSIX sockets (not available on Windows).");
	return EXIT_SUCCESS;
}

#endif /* _WIN32 */
