/* test_soap_action_error.c
 *
 * Regression test: how a control point reports a SOAP fault from a device.
 *
 * upnp.h says that a positive return value of UpnpSendAction() is a
 * SOAP-protocol error code and that its error description can then be read
 * from RespNode. get_response_value() returned before building RespNode for
 * every error code above 400, that is for every code the UPnP Device
 * Architecture defines (401 to 899), and built it only for codes outside that
 * range. A fault with errorCode 0 even made UpnpSendAction() return
 * UPNP_E_SUCCESS with the fault as the response.
 *
 * Now an errorCode from 401 to 899 gives that code, with the UPnPError
 * element in RespNode, and UpnpGetServiceVarStatus() gives that code with no
 * value; any other errorCode, or one that is not a number, gives
 * UPNP_E_BAD_RESPONSE. errorDescription is only recommended by the
 * specification, so a fault without it is still a SOAP error.
 *
 * Part 1 uses a device of this SDK whose callback fails with error codes 501,
 * 701 and 300. Part 2 uses a minimal HTTP server that sends faults this SDK
 * never sends: errorCode 0, -101, a non-number, and 402 without a
 * description.
 *
 * Everything runs on the loopback interface, so no network is needed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32

	#include "ixml.h"
	#include "upnp.h"
	#include "upnptools.h"

	#include <arpa/inet.h>
	#include <ifaddrs.h>
	#include <net/if.h>
	#include <netinet/in.h>
	#include <pthread.h>
	#include <sys/socket.h>
	#include <sys/time.h>
	#include <unistd.h>

	#ifndef MSG_NOSIGNAL
		#define MSG_NOSIGNAL 0
	#endif

	#define CONTROL_URL_PATH "/control/err"
	#define SERVICE_TYPE "urn:schemas-upnp-org:service:Basic:1"

static const char DEVICE_DESC[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>err</friendlyName>"
	"<manufacturer>Test</manufacturer>"
	"<modelName>Test</modelName>"
	"<UDN>uuid:e1100000-0000-0000-0000-000000000000</UDN>"
	"<serviceList><service>"
	"<serviceType>" SERVICE_TYPE "</serviceType>"
	"<serviceId>urn:upnp-org:serviceId:Basic</serviceId>"
	"<SCPDURL>/scpd.xml</SCPDURL>"
	"<controlURL>" CONTROL_URL_PATH "</controlURL>"
	"<eventSubURL>/event/err</eventSubURL>"
	"</service></serviceList>"
	"</device>"
	"</root>";

/* The error code the device callback fails with, and the UPnPError element
 * the next fake response carries. Set by the main thread, read by the SDK and
 * fake server threads. */
static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_device_code;
static const char *g_fake_error;

static void set_device_code(int code)
{
	pthread_mutex_lock(&g_mutex);
	g_device_code = code;
	pthread_mutex_unlock(&g_mutex);
}

static int get_device_code(void)
{
	int code;

	pthread_mutex_lock(&g_mutex);
	code = g_device_code;
	pthread_mutex_unlock(&g_mutex);

	return code;
}

static void set_fake_error(const char *error)
{
	pthread_mutex_lock(&g_mutex);
	g_fake_error = error;
	pthread_mutex_unlock(&g_mutex);
}

static const char *get_fake_error(void)
{
	const char *error;

	pthread_mutex_lock(&g_mutex);
	error = g_fake_error;
	pthread_mutex_unlock(&g_mutex);

	return error;
}

static int device_callback(Upnp_EventType t, void *e, void *c)
{
	(void)c;
	if (t == UPNP_CONTROL_ACTION_REQUEST) {
		UpnpActionRequest_set_ErrCode(e, get_device_code());
		UpnpActionRequest_strcpy_ErrStr(e, "Device description");
	} else if (t == UPNP_CONTROL_GET_VAR_REQUEST) {
		UpnpStateVarRequest_set_CurrentVal(e, "1");
		UpnpStateVarRequest_set_ErrCode(e, get_device_code());
		UpnpStateVarRequest_strcpy_ErrStr(e, "Device description");
	}

	return 0;
}

static int client_callback(Upnp_EventType t, void *e, void *c)
{
	(void)t;
	(void)e;
	(void)c;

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

static int g_listen_fd = -1;

/* Answers every connection with a SOAP fault holding g_fake_error. */
static void *fake_server(void *arg)
{
	(void)arg;
	for (;;) {
		char req[4096];
		char body[1024];
		char resp[2048];
		size_t total = 0;
		ssize_t n;
		struct timeval tv;
		int fd = accept(g_listen_fd, NULL, NULL);

		if (fd < 0)
			return NULL;
		tv.tv_sec = 5;
		tv.tv_usec = 0;
		setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
		/* The whole request, headers and body, ends with the body of
		 * the SOAP envelope. */
		while (total < sizeof req - 1 &&
			(n = recv(fd, req + total, sizeof req - 1 - total, 0)) >
				0) {
			total += (size_t)n;
			req[total] = '\0';
			if (strstr(req, "Envelope>") &&
				strstr(strstr(req, "\r\n\r\n"), "Envelope>"))
				break;
		}
		snprintf(body,
			sizeof body,
			"<s:Envelope "
			"xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
			"s:encodingStyle="
			"\"http://schemas.xmlsoap.org/soap/encoding/\">"
			"<s:Body><s:Fault>"
			"<faultcode>s:Client</faultcode>"
			"<faultstring>UPnPError</faultstring>"
			"<detail>"
			"<UPnPError xmlns=\"urn:schemas-upnp-org:control-1-0\">"
			"%s"
			"</UPnPError>"
			"</detail>"
			"</s:Fault></s:Body></s:Envelope>",
			get_fake_error());
		snprintf(resp,
			sizeof resp,
			"HTTP/1.1 500 Internal Server Error\r\n"
			"Content-Type: text/xml; charset=\"utf-8\"\r\n"
			"Content-Length: %u\r\n"
			"Connection: close\r\n\r\n"
			"%s",
			(unsigned)strlen(body),
			body);
		send(fd, resp, strlen(resp), MSG_NOSIGNAL);
		close(fd);
	}
}

/* Starts fake_server() on ip; writes its port. Returns 0 on success. */
static int start_fake_server(const char *ip, unsigned short *port)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof addr;
	pthread_t thread;

	g_listen_fd = socket(AF_INET, SOCK_STREAM, 0);
	if (g_listen_fd < 0)
		return -1;
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	inet_pton(AF_INET, ip, &addr.sin_addr);
	if (bind(g_listen_fd, (struct sockaddr *)&addr, sizeof addr) != 0 ||
		listen(g_listen_fd, 4) != 0 ||
		getsockname(g_listen_fd, (struct sockaddr *)&addr, &len) != 0 ||
		pthread_create(&thread, NULL, fake_server, NULL) != 0) {
		close(g_listen_fd);
		return -1;
	}
	pthread_detach(thread);
	*port = ntohs(addr.sin_port);

	return 0;
}

/* Returns the text of the first element named tag in doc, or NULL. */
static const char *element_text(IXML_Document *doc, const char *tag)
{
	IXML_NodeList *list = ixmlDocument_getElementsByTagName(doc, tag);
	IXML_Node *text = NULL;

	if (list)
		text = ixmlNode_getFirstChild(ixmlNodeList_item(list, 0));
	ixmlNodeList_free(list);

	return text ? ixmlNode_getNodeValue(text) : NULL;
}

/* Sends an action to url and checks the return code, and that RespNode holds
 * the UPnPError with code and desc (desc may be NULL) when expected_rc is
 * positive, and is NULL otherwise. Returns 0 when it all holds. */
static int check_action(UpnpClient_Handle client,
	const char *what,
	const char *url,
	int expected_rc,
	const char *code,
	const char *desc)
{
	IXML_Document *act = UpnpMakeAction("Act", SERVICE_TYPE, 0, NULL);
	IXML_Document *resp = NULL;
	const char *got_code = NULL;
	const char *got_desc = NULL;
	int rc;
	int err = 0;

	rc = UpnpSendAction(client, url, SERVICE_TYPE, NULL, act, &resp);
	if (resp) {
		got_code = element_text(resp, "errorCode");
		got_desc = element_text(resp, "errorDescription");
	}
	if (rc != expected_rc) {
		err = 1;
	} else if (expected_rc > 0) {
		if (!resp || !got_code || strcmp(got_code, code) != 0 ||
			(desc && (!got_desc || strcmp(got_desc, desc) != 0)))
			err = 1;
	} else if (resp) {
		err = 1;
	}
	if (err)
		fprintf(stderr,
			"%s: expected %d, got %d; RespNode %s, errorCode %s, "
			"errorDescription %s\n",
			what,
			expected_rc,
			rc,
			resp ? "set" : "NULL",
			got_code ? got_code : "(none)",
			got_desc ? got_desc : "(none)");
	ixmlDocument_free(resp);
	ixmlDocument_free(act);

	return err;
}

/* Queries a variable at url and checks the return code and that no value is
 * given back. Returns 0 when it holds. */
static int check_var(UpnpClient_Handle client,
	const char *what,
	const char *url,
	int expected_rc)
{
	DOMString value = NULL;
	int rc = UpnpGetServiceVarStatus(client, url, "Var", &value);
	int err = rc != expected_rc || value != NULL;

	if (err)
		fprintf(stderr,
			"%s: expected %d and no value, got %d and %s\n",
			what,
			expected_rc,
			rc,
			value ? value : "no value");
	ixmlFreeDOMString(value);

	return err;
}

int main(void)
{
	char name[64];
	char url[128];
	const char *ip;
	unsigned short port;
	UpnpDevice_Handle device = -1;
	UpnpClient_Handle client = -1;
	int rc;
	int err = 0;

	if (!find_loopback(name, sizeof name)) {
		puts("SKIP: no IPv4 loopback interface is up");
		return EXIT_SUCCESS;
	}
	rc = UpnpInit2(name, 0);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpInit2(\"%s\") failed (%d)\n", name, rc);
		return EXIT_FAILURE;
	}
	ip = UpnpGetServerIpAddress();
	if (UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
		    DEVICE_DESC,
		    sizeof DEVICE_DESC - 1,
		    1,
		    device_callback,
		    NULL,
		    &device) != UPNP_E_SUCCESS ||
		UpnpRegisterClient(client_callback, NULL, &client) !=
			UPNP_E_SUCCESS) {
		fprintf(stderr, "device or client registration failed\n");
		UpnpFinish();
		return EXIT_FAILURE;
	}

	/* Part 1: faults from a device of this SDK. */
	snprintf(url,
		sizeof url,
		"http://%s:%u" CONTROL_URL_PATH,
		ip,
		UpnpGetServerPort());
	set_device_code(501);
	err |= check_action(
		client, "device 501", url, 501, "501", "Device description");
	err |= check_var(client, "device var 501", url, 501);
	set_device_code(701);
	err |= check_action(
		client, "device 701", url, 701, "701", "Device description");
	set_device_code(300);
	err |= check_action(
		client, "device 300", url, UPNP_E_BAD_RESPONSE, NULL, NULL);
	err |= check_var(client, "device var 300", url, UPNP_E_BAD_RESPONSE);

	/* Part 2: faults this SDK never sends. */
	if (start_fake_server(ip, &port) != 0) {
		fprintf(stderr, "cannot start the fake server\n");
		err = 1;
	} else {
		snprintf(url, sizeof url, "http://%s:%u/ctl", ip, port);
		set_fake_error("<errorCode>0</errorCode>"
			       "<errorDescription>Zero</errorDescription>");
		err |= check_action(client,
			"errorCode 0",
			url,
			UPNP_E_BAD_RESPONSE,
			NULL,
			NULL);
		err |= check_var(
			client, "var errorCode 0", url, UPNP_E_BAD_RESPONSE);
		set_fake_error("<errorCode>-101</errorCode>"
			       "<errorDescription>Minus</errorDescription>");
		err |= check_action(client,
			"errorCode -101",
			url,
			UPNP_E_BAD_RESPONSE,
			NULL,
			NULL);
		set_fake_error("<errorCode>abc</errorCode>"
			       "<errorDescription>Text</errorDescription>");
		err |= check_action(client,
			"errorCode abc",
			url,
			UPNP_E_BAD_RESPONSE,
			NULL,
			NULL);
		set_fake_error("<errorCode>402</errorCode>");
		err |= check_action(client,
			"402 without description",
			url,
			402,
			"402",
			NULL);
		err |= check_var(
			client, "var 402 without description", url, 402);
		/* The fake server thread stays in accept() until exit. */
	}

	UpnpUnRegisterClient(client);
	UpnpUnRegisterRootDevice(device);
	UpnpFinish();
	if (!err)
		puts("PASS");

	return err ? EXIT_FAILURE : EXIT_SUCCESS;
}

#else /* _WIN32 */

int main(void)
{
	puts("SKIP: test uses POSIX sockets (not available on Windows).");
	return EXIT_SUCCESS;
}

#endif /* _WIN32 */
