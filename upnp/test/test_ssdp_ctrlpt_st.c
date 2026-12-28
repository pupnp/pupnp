/* test_ssdp_ctrlpt_st.c
 *
 * Regression test: a control point must take a search reply only when the
 * ST of the reply is the target of the search.
 *
 * ssdp_handle_ctrlpt_msg() compared the ST of a reply with the search
 * target as a prefix, or for upnp:rootdevice only checked that the ST
 * looked like a root device. A search for MediaServer:1 then accepted a
 * reply whose ST was MediaServer:10, MediaServer:1evil, or a shorter
 * prefix of the target. A search for one UUID accepted a shorter UUID.
 * A search for upnp:rootdevice accepted any ST that contained
 * ":rootdevice".
 *
 * The reply carries the LOCATION the control point will use. Accepting a
 * reply for another target lets a host on the network hand the control
 * point a description it did not ask for.
 *
 * ssdp_handle_ctrlpt_msg() is not exported from the shared library, so
 * this test links the static library.
 */

#include "httpparser.h"
#include "ssdplib.h"
#include "upnp.h"

#include <stdio.h>
#include <string.h>

#ifndef _WIN32
	#include <arpa/inet.h>
	#include <unistd.h>
#endif

#ifndef _WIN32

static int results;
static int failures;

static int callback(Upnp_EventType type, void *event, void *cookie)
{
	(void)event;
	(void)cookie;
	if (type == UPNP_DISCOVERY_SEARCH_RESULT)
		results++;
	return 0;
}

static void deliver(const char *st, const char *usn)
{
	char resp[1024];
	http_parser_t parser;
	struct sockaddr_storage from;
	struct sockaddr_in *sin = (struct sockaddr_in *)&from;

	snprintf(resp,
		sizeof resp,
		"HTTP/1.1 200 OK\r\n"
		"CACHE-CONTROL: max-age=1800\r\n"
		"EXT:\r\n"
		"LOCATION: http://127.0.0.1:1/desc.xml\r\n"
		"SERVER: test/1.0 UPnP/1.0\r\n"
		"ST: %s\r\n"
		"USN: %s\r\n"
		"\r\n",
		st,
		usn);
	parser_response_init(&parser, HTTPMETHOD_MSEARCH);
	if (parser_append(&parser, resp, strlen(resp)) != PARSE_SUCCESS) {
		printf("FAIL: could not parse reply with ST %s\n", st);
		failures++;
		httpmsg_destroy(&parser.msg);
		return;
	}
	memset(&from, 0, sizeof from);
	sin->sin_family = AF_INET;
	sin->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	sin->sin_port = htons(1900);
	ssdp_handle_ctrlpt_msg(&parser.msg, &from, 0);
	httpmsg_destroy(&parser.msg);
}

static void expect_reply(
	const char *search, const char *st, const char *usn, int want_accepted)
{
	int before = results;
	int waited;
	int accepted;

	deliver(st, usn);
	/* The result is queued on the receive thread pool. */
	for (waited = 0; waited < 50 && results == before; waited++) {
	#ifndef _WIN32
		usleep(20000);
	#endif
	}
	accepted = results > before;
	if (accepted != want_accepted) {
		printf("FAIL: search %s, reply ST %s was %s, expected %s\n",
			search,
			st,
			accepted ? "accepted" : "ignored",
			want_accepted ? "accepted" : "ignored");
		failures++;
		return;
	}
	printf("PASS: search %s, reply ST %s was %s\n",
		search,
		st,
		accepted ? "accepted" : "ignored");
}

#endif /* !_WIN32 */

int main(void)
{
#ifdef _WIN32
	puts("SKIP: this test uses the internal SSDP reply path.");
	return 0;
#else
	UpnpClient_Handle handle = -1;
	int rc;

	rc = UpnpInit2(NULL, 0);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpInit2 failed (%d); skipping\n", rc);
		return 0;
	}
	rc = UpnpRegisterClient(callback, NULL, &handle);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpRegisterClient failed (%d)\n", rc);
		UpnpFinish();
		return 1;
	}

	UpnpSearchAsync(
		handle, 3, "urn:schemas-upnp-org:device:MediaServer:1", NULL);
	expect_reply("MediaServer:1",
		"urn:schemas-upnp-org:device:MediaServer:1",
		"uuid:exact::urn:schemas-upnp-org:device:MediaServer:1",
		1);
	/* Same prefix, longer ST: MediaServer:1 is a prefix of :10. */
	expect_reply("MediaServer:1",
		"urn:schemas-upnp-org:device:MediaServer:10",
		"uuid:v10::urn:schemas-upnp-org:device:MediaServer:10",
		0);
	expect_reply("MediaServer:1",
		"urn:schemas-upnp-org:device:MediaServer:1evil",
		"uuid:evil::urn:schemas-upnp-org:device:MediaServer:1evil",
		0);
	expect_reply("MediaServer:1",
		"urn:schemas-upnp-org:device:Media",
		"uuid:short::urn:schemas-upnp-org:device:Media",
		0);
	expect_reply("MediaServer:1",
		"urn:schemas-upnp-org:device:MediaRenderer:1",
		"uuid:other::urn:schemas-upnp-org:device:MediaRenderer:1",
		0);

	UpnpSearchAsync(handle, 3, "uuid:abcdef-1111", NULL);
	expect_reply("uuid:abcdef-1111",
		"uuid:abcdef-1111",
		"uuid:abcdef-1111::upnp:rootdevice",
		1);
	expect_reply("uuid:abcdef-1111",
		"uuid:abcdef",
		"uuid:abcdef::upnp:rootdevice",
		0);

	UpnpSearchAsync(handle, 3, "upnp:rootdevice", NULL);
	expect_reply("upnp:rootdevice",
		"upnp:rootdevice",
		"uuid:root::upnp:rootdevice",
		1);
	expect_reply("upnp:rootdevice",
		"not:rootdevice",
		"uuid:fake::upnp:rootdevice",
		0);
	expect_reply("upnp:rootdevice",
		"upnp:rootdevice-extra",
		"uuid:extra::upnp:rootdevice",
		0);

	UpnpSearchAsync(handle,
		3,
		"urn:schemas-upnp-org:service:ContentDirectory:1",
		NULL);
	expect_reply("ContentDirectory:1",
		"urn:schemas-upnp-org:service:ContentDirectory:1",
		"uuid:svc::urn:schemas-upnp-org:service:ContentDirectory:1",
		1);
	expect_reply("ContentDirectory:1",
		"urn:schemas-upnp-org:service:ContentDirectory:10",
		"uuid:svc10::urn:schemas-upnp-org:service:ContentDirectory:10",
		0);

	UpnpUnRegisterClient(handle);
	UpnpFinish();
	if (failures != 0) {
		printf("%d check(s) failed\n", failures);
		return 1;
	}
	puts("All checks passed.");
	return 0;
#endif
}
