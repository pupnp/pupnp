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
 * \brief A full send thread pool must not stop the events of a subscription.
 *
 * Only the head of the event queue of a subscription is in the send thread
 * pool. When the pool was full, the head stayed in the queue as if it had been
 * added, no job ever sent it, and all the later events of the subscription
 * waited behind it, even after the pool had room again.
 *
 * Silent control points, which accept the notifications and do not answer,
 * fill the pool here. The victim is a control point that answers:
 *
 * 1. An event is notified to the idle victim while the pool is full.
 * 2. The victim answers an event while the pool is full, with another event
 *    already waiting in its queue.
 *
 * In both cases, once the silent control points are gone, the next event must
 * bring the queue of the victim back to life, with no event lost.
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

	#include "upnptools.h"

	/* Jobs that can wait in the send thread pool. */
	#define MAX_JOBS 5
	/* More than MAX_JOBS plus the threads of the pool. */
	#define SILENT_SUBS 30

static UpnpDevice_Handle g_handle = -1;
static const char *g_ip;
static unsigned short g_port;
/* Silent control points: while 1, they keep the connections open. */
static _Atomic int g_silent;
/* While 1, the victim does not answer. */
static _Atomic int g_victim_busy;
/* One character per event received by the victim. */
static char g_events[64];
static _Atomic int g_event_count;
/* Subscriptions of the silent control points. */
static char g_sids[SILENT_SUBS][64];
static int g_sid_count;

static const char desc[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\"><specVersion>"
	"<major>1</major><minor>0</minor></specVersion><device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>queue stuck</friendlyName>"
	"<UDN>uuid:6e071f1e-0000-4000-8000-000000000003</UDN>"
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
		const char *values[1] = {"0"};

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

/* Accepts notifications and holds them until g_silent is 0. */
static void *silent(void *arg)
{
	int sock = (int)(long)arg;
	int held[SILENT_SUBS + 1];
	int count = 0;

	for (;;) {
		int conn = accept(sock, NULL, NULL);

		if (conn < 0)
			continue;
		if (g_silent && count < SILENT_SUBS) {
			held[count++] = conn;
			continue;
		}
		close(conn);
		while (count > 0)
			close(held[--count]);
	}
	return NULL;
}

/* Makes the listener of silent() drop the connections it holds. */
static void release_silent(unsigned short port)
{
	struct sockaddr_in addr;
	int sock = socket(AF_INET, SOCK_STREAM, 0);

	g_silent = 0;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, g_ip, &addr.sin_addr);
	connect(sock, (struct sockaddr *)&addr, sizeof addr);
	close(sock);
}

/* Records the value of each event and answers 200 OK. */
static void *victim(void *arg)
{
	static const char ok[] = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n";
	int sock = (int)(long)arg;

	for (;;) {
		char buf[4096];
		size_t len = 0;
		const char *value;
		int conn = accept(sock, NULL, NULL);

		if (conn < 0)
			continue;
		buf[0] = '\0';
		while (len < sizeof buf - 1 && !strstr(buf, "</Var>")) {
			ssize_t n =
				recv(conn, buf + len, sizeof buf - 1 - len, 0);

			if (n <= 0)
				break;
			len += (size_t)n;
			buf[len] = '\0';
		}
		value = strstr(buf, "<Var>");
		if (value && g_event_count < (int)sizeof g_events - 1) {
			g_events[g_event_count] = value[5];
			g_event_count++;
		}
		while (g_victim_busy)
			usleep(10000);
		send(conn, ok, sizeof ok - 1, 0);
		close(conn);
	}
	return NULL;
}

/* Waits up to 5 s for the victim to have received count events. */
static int wait_events(int count)
{
	int i;

	for (i = 0; i < 100 && g_event_count < count; i++)
		usleep(50000);
	return g_event_count >= count;
}

static int notify(const char *value)
{
	const char *names[1] = {"Var"};
	const char *values[1] = {value};

	return UpnpNotify(g_handle,
		"uuid:6e071f1e-0000-4000-8000-000000000003",
		"urn:upnp-org:serviceId:Dummy1",
		names,
		values,
		1);
}

/* Sends a request to the device; returns 1 if it answers 200. */
static int request(const char *req, char *resp, size_t resp_size)
{
	struct sockaddr_in addr;
	struct timeval tv = {10, 0};
	ssize_t n = 0;
	int sock = socket(AF_INET, SOCK_STREAM, 0);

	if (sock < 0)
		return 0;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(g_port);
	inet_pton(AF_INET, g_ip, &addr.sin_addr);
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	if (connect(sock, (struct sockaddr *)&addr, sizeof addr) == 0) {
		send(sock, req, strlen(req), 0);
		n = recv(sock, resp, resp_size - 1, 0);
	}
	close(sock);
	resp[n > 0 ? n : 0] = '\0';
	return strstr(resp, " 200 ") != NULL;
}

/* Subscribes a control point listening on port; copies its SID. */
static int subscribe(unsigned short port, char *sid, size_t sid_size)
{
	char req[512];
	char resp[1024];
	const char *p;
	size_t len;

	snprintf(req,
		sizeof req,
		"SUBSCRIBE /evt HTTP/1.1\r\n"
		"Host: %s:%u\r\n"
		"CALLBACK: <http://%s:%u/>\r\n"
		"NT: upnp:event\r\n"
		"TIMEOUT: Second-1800\r\n\r\n",
		g_ip,
		g_port,
		g_ip,
		port);
	if (!request(req, resp, sizeof resp))
		return 0;
	p = strstr(resp, "uuid:");
	if (p == NULL)
		return 0;
	len = strcspn(p, "\r\n");
	if (len >= sid_size)
		return 0;
	memcpy(sid, p, len);
	sid[len] = '\0';
	return 1;
}

static void unsubscribe(const char *sid)
{
	char req[512];
	char resp[1024];

	snprintf(req,
		sizeof req,
		"UNSUBSCRIBE /evt HTTP/1.1\r\n"
		"Host: %s:%u\r\n"
		"SID: %s\r\n\r\n",
		g_ip,
		g_port,
		sid);
	request(req, resp, sizeof resp);
}

/* Subscribes silent control points until the send thread pool is full. */
static void fill_pool(unsigned short port)
{
	int i;

	g_silent = 1;
	for (i = 0; i < SILENT_SUBS; i++) {
		/* Let the threads of the pool take their jobs. */
		if (i == SILENT_SUBS - MAX_JOBS)
			usleep(300000);
		if (subscribe(port, g_sids[g_sid_count], sizeof g_sids[0]))
			g_sid_count++;
	}
}

/* The silent control points unsubscribe and drop their connections. */
static void empty_pool(unsigned short port)
{
	while (g_sid_count > 0)
		unsubscribe(g_sids[--g_sid_count]);
	release_silent(port);
	sleep(1);
}

static int check(const char *what, const char *expected)
{
	int ok = wait_events((int)strlen(expected)) &&
		 strcmp(g_events, expected) == 0;

	printf("%s: events \"%s\", expected \"%s\"%s\n",
		what,
		g_events,
		expected,
		ok ? "" : "  FAIL");
	return ok;
}

int main(void)
{
	char lo[IF_NAMESIZE + 1];
	char sid[64];
	unsigned short silent_port;
	unsigned short victim_port;
	int silent_sock;
	int victim_sock;
	int err = 0;
	pthread_t thread;

	if (!find_loopback(lo, sizeof lo)) {
		fprintf(stderr, "no loopback interface; skipping\n");
		return EXIT_SUCCESS;
	}
	UpnpSetMaxJobsTotal(MAX_JOBS);
	if (UpnpInit2(lo, 0) != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpInit2 failed; skipping (no network?)\n");
		return EXIT_SUCCESS;
	}
	g_ip = UpnpGetServerIpAddress();
	g_port = UpnpGetServerPort();
	silent_sock = listen_any(&silent_port);
	victim_sock = listen_any(&victim_port);
	if (silent_sock < 0 || victim_sock < 0 ||
		UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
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
	pthread_create(&thread, NULL, silent, (void *)(long)silent_sock);
	pthread_create(&thread, NULL, victim, (void *)(long)victim_sock);

	if (!subscribe(victim_port, sid, sizeof sid) ||
		!check("initial event", "0"))
		err = 1;
	usleep(200000);

	/* 1. The pool is full when an event is notified to the idle victim. */
	fill_pool(silent_port);
	if (notify("1") == UPNP_E_SUCCESS) {
		fprintf(stderr, "  FAIL: the thread pool is not full\n");
		err = 1;
	}
	empty_pool(silent_port);
	notify("2");
	if (!check("pool full on notify", "012"))
		err = 1;
	usleep(200000);

	/* 2. The pool is full when the victim answers an event. */
	g_victim_busy = 1;
	notify("3");
	wait_events(4);
	notify("4");
	fill_pool(silent_port);
	g_victim_busy = 0;
	usleep(500000);
	empty_pool(silent_port);
	notify("5");
	if (!check("pool full on answer", "012345"))
		err = 1;

	fflush(stdout);
	/* The listener threads never return: do not wait for them. */
	if (err)
		_exit(EXIT_FAILURE);
	puts("test_gena_queue_stuck: PASS");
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
