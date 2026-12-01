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
 * \brief Regression test for GHSA-8qhc-v27r-66fp (XML alias checked without
 * the lock before alias_grab()).
 *
 * Root cause: a request outside a virtual directory checked the global XML
 * alias (the description installed by a root device registered with
 * config_baseURL) without gWebMutex, then took a reference to it under the
 * lock, assuming it was still installed.  Since the GHSA-wcf8-pjfj-w9wv fix
 * forgets the alias on every release, a device unregistered (or registered
 * again) between the two left alias_grab() copying an empty alias and
 * incrementing its reference count through a NULL pointer (an assert() in
 * debug builds).
 *
 * 1. Requests served while the device is unregistered and registered again
 *    must not crash (the real race, run for a few seconds).
 * 2. Taking a reference while no alias is installed must do nothing
 *    (deterministic, through the web_server_ut_* hooks).
 *
 * Based on the test in the report by Travis Baldwin (w116tjb).
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32

	#include "upnp.h"

	#include <arpa/inet.h>
	#include <ifaddrs.h>
	#include <net/if.h>
	#include <netinet/in.h>
	#include <pthread.h>
	#include <sys/socket.h>
	#include <time.h>
	#include <unistd.h>

	#define CLIENTS 5
	#define RACE_SECONDS 4

extern void web_server_ut_grab_alias(void);
extern void web_server_ut_release_alias(void);
extern int web_server_ut_set_alias(
	const char *name, const char *content, size_t len);

static const char desc[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\"><specVersion>"
	"<major>1</major><minor>0</minor></specVersion><device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>alias grab</friendlyName>"
	"<UDN>uuid:5a1e5a1e-0000-4000-8000-000000000001</UDN>"
	"</device></root>";

static const char *g_ip;
static unsigned short g_port;
static volatile int g_stop;
static volatile long g_requests;

static int device_callback(Upnp_EventType type, void *event, void *cookie)
{
	(void)type;
	(void)event;
	(void)cookie;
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

/* GET of a path that is neither a virtual directory nor the alias. */
static void *client(void *arg)
{
	char req[128];
	char buf[512];
	struct sockaddr_in addr;

	(void)arg;
	snprintf(req,
		sizeof req,
		"GET /none HTTP/1.1\r\nHost: %s:%u\r\n\r\n",
		g_ip,
		g_port);
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(g_port);
	inet_pton(AF_INET, g_ip, &addr.sin_addr);
	while (!g_stop) {
		int sock = socket(AF_INET, SOCK_STREAM, 0);

		if (sock < 0)
			break;
		if (connect(sock, (struct sockaddr *)&addr, sizeof addr) == 0) {
			send(sock, req, strlen(req), 0);
			while (recv(sock, buf, sizeof buf, 0) > 0)
				;
			g_requests++;
		}
		close(sock);
	}
	return NULL;
}

static int register_device(UpnpDevice_Handle *handle)
{
	return UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
		desc,
		strlen(desc),
		1, /* config_baseURL: the description becomes the alias */
		device_callback,
		NULL,
		handle);
}

int main(void)
{
	int rc;
	int i;
	int cycles = 0;
	char lo[IF_NAMESIZE + 1];
	pthread_t threads[CLIENTS];
	UpnpDevice_Handle handle = -1;
	time_t start;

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
	g_ip = UpnpGetServerIpAddress();
	g_port = UpnpGetServerPort();

	/* 1. Requests while the device comes and goes. */
	rc = register_device(&handle);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpRegisterRootDevice2 failed (%d)\n", rc);
		UpnpFinish();
		return EXIT_FAILURE;
	}
	for (i = 0; i < CLIENTS; i++)
		pthread_create(&threads[i], NULL, client, NULL);
	start = time(NULL);
	while (time(NULL) - start < RACE_SECONDS) {
		UpnpUnRegisterRootDevice(handle);
		if (register_device(&handle) != UPNP_E_SUCCESS)
			break;
		cycles++;
	}
	g_stop = 1;
	for (i = 0; i < CLIENTS; i++)
		pthread_join(threads[i], NULL);
	printf("%d unregister/register cycles, %ld requests served\n",
		cycles,
		g_requests);

	UpnpUnRegisterRootDevice(handle);

	/* 2. No alias installed: taking a reference does nothing, and
	 * releasing that empty copy does nothing either. */
	web_server_ut_set_alias(NULL, NULL, 0);
	web_server_ut_grab_alias();
	web_server_ut_release_alias();
	printf("reference to an uninstalled alias: ignored\n");

	UpnpFinish();
	puts("poc_ghsa_8qhc_alias_grab: PASS");

	return EXIT_SUCCESS;
}

#else /* _WIN32 */

int main(void)
{
	puts("SKIP: test uses POSIX sockets (not available on Windows).");
	return EXIT_SUCCESS;
}

#endif /* _WIN32 */
