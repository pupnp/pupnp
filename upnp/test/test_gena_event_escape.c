/* test_gena_event_escape.c
 *
 * Regression test: the event notifications a device sends must escape the
 * values of the state variables.
 *
 * GeneratePropertySet() wrote the values given to UpnpAcceptSubscription()
 * and UpnpNotify() into the property set as they were, so a value holding
 * '&', '<', '>' or a quote made the event malformed XML that a control point
 * cannot parse, and a value holding markup reached the control point as
 * elements instead of text. UpnpAcceptSubscriptionExt() and UpnpNotifyExt(),
 * which take the property set as a DOM document, always escaped them.
 *
 * A subscriber here receives the initial event of a subscription and then an
 * event of UpnpNotify(), both with a value holding every character XML
 * escapes and a value holding markup. Each event must parse as XML and give
 * back the values unchanged.
 *
 * The stack runs on the loopback interface, so no network is needed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32

	#include "UpnpSubscriptionRequest.h"
	#include "ixml.h"
	#include "upnp.h"

	#include <arpa/inet.h>
	#include <ifaddrs.h>
	#include <net/if.h>
	#include <netinet/in.h>
	#include <pthread.h>
	#include <strings.h>
	#include <sys/socket.h>
	#include <sys/time.h>
	#include <unistd.h>

	#ifndef MSG_NOSIGNAL
		#define MSG_NOSIGNAL 0
	#endif

	#define UDN "uuid:e5c00000-0000-0000-0000-000000000001"
	#define SERVICE_ID "urn:upnp-org:serviceId:Basic"
	#define RAW_TEXT "a&b<c>d\"e'f"
	#define RAW_MARKUP "<b>bold</b>"

static UpnpDevice_Handle g_handle = -1;
static const char *g_ip;
static unsigned short g_port;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_body[4096];
static int g_events;

static const char *g_names[2] = {"Text", "Markup"};
static const char *g_values[2] = {RAW_TEXT, RAW_MARKUP};

static const char DEVICE_DESC[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>event escape</friendlyName>"
	"<manufacturer>Test</manufacturer>"
	"<modelName>Test</modelName>"
	"<UDN>" UDN "</UDN>"
	"<serviceList><service>"
	"<serviceType>urn:schemas-upnp-org:service:Basic:1</serviceType>"
	"<serviceId>" SERVICE_ID "</serviceId>"
	"<SCPDURL>/scpd.xml</SCPDURL>"
	"<controlURL>/control/esc</controlURL>"
	"<eventSubURL>/event/esc</eventSubURL>"
	"</service></serviceList>"
	"</device>"
	"</root>";

static int device_callback(Upnp_EventType type, void *event, void *cookie)
{
	(void)cookie;
	if (type == UPNP_EVENT_SUBSCRIPTION_REQUEST) {
		const UpnpSubscriptionRequest *req = event;

		UpnpAcceptSubscription(g_handle,
			UpnpSubscriptionRequest_get_UDN_cstr(req),
			UpnpSubscriptionRequest_get_ServiceId_cstr(req),
			g_names,
			g_values,
			2,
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
		listen(sock, 8) != 0 ||
		getsockname(sock, (struct sockaddr *)&addr, &len) != 0) {
		close(sock);
		return -1;
	}
	*bound = ntohs(addr.sin_port);

	return sock;
}

/* Returns the Content-Length of the headers in buf, or 0. */
static size_t content_length(const char *buf)
{
	static const char name[] = "content-length:";
	const size_t name_len = strlen(name);
	const char *line = buf;

	while ((line = strstr(line, "\r\n")) != NULL) {
		line += 2;
		if (strncasecmp(line, name, name_len) == 0)
			return (size_t)strtoul(&line[name_len], NULL, 10);
	}

	return 0;
}

/* The control point: keeps the body of each NOTIFY and answers 200. */
static void *subscriber(void *arg)
{
	static const char ok[] = "HTTP/1.1 200 OK\r\n"
				 "Content-Length: 0\r\n\r\n";
	int sock = (int)(long)arg;

	for (;;) {
		char buf[8192];
		struct timeval tv = {5, 0};
		char *body = NULL;
		size_t len = 0;
		size_t want = 0;
		int conn = accept(sock, NULL, NULL);

		if (conn < 0)
			continue;
		setsockopt(conn, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
		while (len < sizeof buf - 1) {
			ssize_t n =
				recv(conn, buf + len, sizeof buf - 1 - len, 0);

			if (n <= 0)
				break;
			len += (size_t)n;
			buf[len] = '\0';
			if (!body) {
				body = strstr(buf, "\r\n\r\n");
				if (!body)
					continue;
				body += 4;
				want = content_length(buf);
			}
			if (len - (size_t)(body - buf) >= want)
				break;
		}
		send(conn, ok, sizeof ok - 1, MSG_NOSIGNAL);
		close(conn);
		if (!body)
			continue;
		pthread_mutex_lock(&g_lock);
		snprintf(g_body, sizeof g_body, "%s", body);
		g_events++;
		pthread_mutex_unlock(&g_lock);
	}

	return NULL;
}

static int subscribe(unsigned short port)
{
	char req[512];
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
			"SUBSCRIBE /event/esc HTTP/1.1\r\n"
			"Host: %s:%u\r\n"
			"CALLBACK: <http://%s:%u/>\r\n"
			"NT: upnp:event\r\n"
			"TIMEOUT: Second-1800\r\n\r\n",
			g_ip,
			g_port,
			g_ip,
			port);
		send(sock, req, strlen(req), MSG_NOSIGNAL);
		n = recv(sock, resp, sizeof resp - 1, 0);
		if (n > 0) {
			resp[n] = '\0';
			ok = strstr(resp, " 200 ") != NULL;
		}
	}
	close(sock);

	return ok;
}

/* Waits up to tenths * 0.1 s for event number count; copies its body. */
static int wait_event(int count, int tenths, char *body, size_t body_size)
{
	int i;
	int got = 0;

	for (i = 0; i < tenths && !got; i++) {
		pthread_mutex_lock(&g_lock);
		if (g_events >= count) {
			snprintf(body, body_size, "%s", g_body);
			got = 1;
		}
		pthread_mutex_unlock(&g_lock);
		if (!got)
			usleep(100000);
	}

	return got;
}

/* The element name must hold the text want, and nothing else. */
static int check_value(IXML_Document *doc, const char *name, const char *want)
{
	IXML_NodeList *list = ixmlDocument_getElementsByTagName(doc, name);
	IXML_Node *elem = list ? ixmlNodeList_item(list, 0) : NULL;
	IXML_Node *text = elem ? ixmlNode_getFirstChild(elem) : NULL;
	const char *got = NULL;
	int err = 0;

	if (text && ixmlNode_getNodeType(text) == eTEXT_NODE &&
		!ixmlNode_getNextSibling(text))
		got = ixmlNode_getNodeValue(text);
	if (!got || strcmp(got, want) != 0) {
		fprintf(stderr,
			"  FAIL: <%s> holds %s%s, expected the text %s\n",
			name,
			got ? "the text " : "",
			got ? got : "no single text node",
			want);
		err = 1;
	}
	ixmlNodeList_free(list);

	return err;
}

static int check_event(const char *what, const char *body)
{
	IXML_Document *doc = NULL;
	int rc = ixmlParseBufferEx(body, &doc);
	int err;

	printf("%s:\n%s\n", what, body);
	if (rc != IXML_SUCCESS) {
		fprintf(stderr,
			"  FAIL: the %s is not well-formed XML (%d)\n",
			what,
			rc);
		return 1;
	}
	err = check_value(doc, g_names[0], g_values[0]);
	err += check_value(doc, g_names[1], g_values[1]);
	ixmlDocument_free(doc);

	return err;
}

int main(void)
{
	char lo[IF_NAMESIZE + 1];
	char body[sizeof g_body];
	unsigned short port;
	pthread_t thread;
	int sock;
	int err = 0;
	int i;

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
				DEVICE_DESC,
				strlen(DEVICE_DESC),
				1,
				device_callback,
				NULL,
				&g_handle) != UPNP_E_SUCCESS) {
		fprintf(stderr, "setup failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}
	pthread_create(&thread, NULL, subscriber, (void *)(long)sock);

	/* 1. The initial event of a subscription. */
	if (!subscribe(port) || !wait_event(1, 100, body, sizeof body)) {
		fprintf(stderr, "  FAIL: no initial event\n");
		err = 1;
	} else {
		err += check_event("initial event", body);
	}

	/* 2. An event of UpnpNotify(). The subscription takes it once its
	 * initial event was answered, so send until one arrives. */
	for (i = 0; i < 20 && !err; i++) {
		UpnpNotify(g_handle, UDN, SERVICE_ID, g_names, g_values, 2);
		if (wait_event(2, 5, body, sizeof body))
			break;
	}
	if (!err) {
		if (i == 20) {
			fprintf(stderr, "  FAIL: no event of UpnpNotify()\n");
			err = 1;
		} else {
			err += check_event("event of UpnpNotify()", body);
		}
	}

	fflush(stdout);
	/* The subscriber thread never returns: do not wait for it. */
	if (err)
		_exit(EXIT_FAILURE);
	puts("test_gena_event_escape: PASS");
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
