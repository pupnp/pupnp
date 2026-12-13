/* test_soap_xml_escape.c
 *
 * Regression test: the SOAP responses a device sends must escape the text
 * that the device callback supplies.
 *
 * send_var_query_response() wrote the value of a state variable, and
 * send_error_response() the error description, into the XML body as they
 * were, so a value or a description holding '&', '<', '>' or a quote made
 * the response malformed XML that a control point cannot parse.
 *
 * The device callback answers the variable "Value" with a value holding every
 * character XML escapes, and the variable "Denied" and every action with an
 * error code and a description holding the same characters. Each response
 * must parse as XML and give back the text of the callback unchanged, and its
 * Content-Length must match the body sent.
 *
 * The other way round, SoapGetServiceVarStatus() wrote the variable name into
 * the QueryStateVariable request as it was, so a control point of this SDK
 * querying the variable a&b<c>d"e'f sent malformed XML. The device callback
 * must now get that name unchanged.
 *
 * The stack runs on the loopback interface, so no network is needed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32

	#include "ixml.h"
	#include "upnp.h"

	#include <arpa/inet.h>
	#include <ifaddrs.h>
	#include <net/if.h>
	#include <netinet/in.h>
	#include <sys/socket.h>
	#include <sys/time.h>
	#include <unistd.h>

	#ifndef MSG_NOSIGNAL
		#define MSG_NOSIGNAL 0
	#endif

	#define CONTROL_URL_PATH "/control/esc"
	#define SERVICE_TYPE "urn:schemas-upnp-org:service:Basic:1"
	#define RAW_TEXT "a&b<c>d\"e'f"
	#define ERR_CODE 600
	#define NAME_OK "name received unchanged"

static const char DEVICE_DESC[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>esc</friendlyName>"
	"<manufacturer>Test</manufacturer>"
	"<modelName>Test</modelName>"
	"<UDN>uuid:e5c00000-0000-0000-0000-000000000000</UDN>"
	"<serviceList><service>"
	"<serviceType>" SERVICE_TYPE "</serviceType>"
	"<serviceId>urn:upnp-org:serviceId:Basic</serviceId>"
	"<SCPDURL>/scpd.xml</SCPDURL>"
	"<controlURL>" CONTROL_URL_PATH "</controlURL>"
	"<eventSubURL>/event/esc</eventSubURL>"
	"</service></serviceList>"
	"</device>"
	"</root>";

static int device_callback(Upnp_EventType t, void *e, void *c)
{
	(void)c;
	if (t == UPNP_CONTROL_GET_VAR_REQUEST) {
		UpnpStateVarRequest *req = e;
		const char *name =
			UpnpStateVarRequest_get_StateVarName_cstr(req);

		UpnpStateVarRequest_set_CurrentVal(req, RAW_TEXT);
		if (name && strcmp(name, RAW_TEXT) == 0) {
			UpnpStateVarRequest_set_CurrentVal(req, NAME_OK);
		} else if (name && strcmp(name, "Denied") == 0) {
			UpnpStateVarRequest_set_ErrCode(req, ERR_CODE);
			UpnpStateVarRequest_strcpy_ErrStr(req, RAW_TEXT);
		}
	} else if (t == UPNP_CONTROL_ACTION_REQUEST) {
		UpnpActionRequest *req = e;

		UpnpActionRequest_set_ErrCode(req, ERR_CODE);
		UpnpActionRequest_strcpy_ErrStr(req, RAW_TEXT);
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

/* Sends a SOAP request with the given SOAPACTION and body, and reads the
 * whole answer into resp. Returns the status code, or -1. */
static int post(const char *ip,
	unsigned short port,
	const char *soap_action,
	const char *body,
	char *resp,
	size_t resp_size)
{
	int sock;
	struct sockaddr_in addr;
	struct timeval tv;
	char req[2048];
	ssize_t n;
	size_t total = 0;
	int status = -1;

	/* The miniserver only accepts a numeric ip:port Host header. */
	snprintf(req,
		sizeof req,
		"POST " CONTROL_URL_PATH " HTTP/1.1\r\n"
		"Host: %s:%u\r\n"
		"Content-Type: text/xml; charset=\"utf-8\"\r\n"
		"SOAPACTION: \"%s\"\r\n"
		"Content-Length: %u\r\n"
		"Connection: close\r\n\r\n"
		"%s",
		ip,
		port,
		soap_action,
		(unsigned)strlen(body),
		body);

	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock < 0)
		return -1;
	tv.tv_sec = 5;
	tv.tv_usec = 0;
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	inet_pton(AF_INET, ip, &addr.sin_addr);
	if (connect(sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
		close(sock);
		return -1;
	}
	send(sock, req, strlen(req), MSG_NOSIGNAL);
	while (total < resp_size - 1 &&
		(n = recv(sock, resp + total, resp_size - 1 - total, 0)) > 0) {
		total += (size_t)n;
	}
	resp[total] = '\0';
	close(sock);
	if (total > 0)
		sscanf(resp, "HTTP/%*d.%*d %d", &status);

	return status;
}

/* Checks that the response has the expected status, that its Content-Length
 * matches its body, and that its body parses and holds RAW_TEXT as the text
 * of the element tag. Returns 0 when it does. */
static int check(const char *what,
	const char *resp,
	int status,
	int expected_status,
	const char *tag)
{
	const char *body = strstr(resp, "\r\n\r\n");
	const char *clen = strstr(resp, "Content-Length: ");
	IXML_Document *doc = NULL;
	IXML_NodeList *list = NULL;
	IXML_Node *text = NULL;
	const char *value = NULL;
	int ret = 1;

	if (status != expected_status || !body || !clen) {
		fprintf(stderr,
			"%s: expected %d, got %d:\n%s\n",
			what,
			expected_status,
			status,
			resp);
		return 1;
	}
	body += 4;
	if ((size_t)atol(clen + strlen("Content-Length: ")) != strlen(body)) {
		fprintf(stderr,
			"%s: Content-Length %ld, body has %zu bytes:\n%s\n",
			what,
			atol(clen + strlen("Content-Length: ")),
			strlen(body),
			resp);
		return 1;
	}
	if (ixmlParseBufferEx(body, &doc) != IXML_SUCCESS) {
		fprintf(stderr, "%s: body is not XML:\n%s\n", what, body);
		return 1;
	}
	list = ixmlDocument_getElementsByTagName(doc, tag);
	if (list)
		text = ixmlNode_getFirstChild(ixmlNodeList_item(list, 0));
	if (text)
		value = ixmlNode_getNodeValue(text);
	if (value && strcmp(value, RAW_TEXT) == 0)
		ret = 0;
	else
		fprintf(stderr,
			"%s: <%s> holds \"%s\", expected \"%s\"\n",
			what,
			tag,
			value ? value : "(none)",
			RAW_TEXT);
	ixmlNodeList_free(list);
	ixmlDocument_free(doc);

	return ret;
}

static int query(const char *ip,
	unsigned short port,
	const char *var,
	char *resp,
	size_t resp_size)
{
	char body[512];

	snprintf(body,
		sizeof body,
		"<?xml version=\"1.0\"?>"
		"<s:Envelope "
		"xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
		"s:encodingStyle="
		"\"http://schemas.xmlsoap.org/soap/encoding/\">"
		"<s:Body>"
		"<u:QueryStateVariable "
		"xmlns:u=\"urn:schemas-upnp-org:control-1-0\">"
		"<u:varName>%s</u:varName>"
		"</u:QueryStateVariable>"
		"</s:Body>"
		"</s:Envelope>",
		var);

	return post(ip,
		port,
		"urn:schemas-upnp-org:control-1-0#QueryStateVariable",
		body,
		resp,
		resp_size);
}

static int invoke(
	const char *ip, unsigned short port, char *resp, size_t resp_size)
{
	static const char body[] =
		"<?xml version=\"1.0\"?>"
		"<s:Envelope "
		"xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
		"s:encodingStyle="
		"\"http://schemas.xmlsoap.org/soap/encoding/\">"
		"<s:Body>"
		"<u:Act xmlns:u=\"" SERVICE_TYPE "\"></u:Act>"
		"</s:Body>"
		"</s:Envelope>";

	return post(ip, port, SERVICE_TYPE "#Act", body, resp, resp_size);
}

int main(void)
{
	char name[64];
	char resp[4096];
	const char *ip;
	unsigned short port;
	UpnpDevice_Handle handle = -1;
	UpnpClient_Handle client = -1;
	char url[128];
	DOMString value = NULL;
	int status;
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
	port = UpnpGetServerPort();
	rc = UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
		DEVICE_DESC,
		sizeof DEVICE_DESC - 1,
		1,
		device_callback,
		NULL,
		&handle);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpRegisterRootDevice2 failed (%d)\n", rc);
		UpnpFinish();
		return EXIT_FAILURE;
	}

	status = query(ip, port, "Value", resp, sizeof resp);
	err |= check("QueryStateVariable value", resp, status, 200, "return");
	status = query(ip, port, "Denied", resp, sizeof resp);
	err |= check("QueryStateVariable error",
		resp,
		status,
		500,
		"errorDescription");
	status = invoke(ip, port, resp, sizeof resp);
	err |= check("Action error", resp, status, 500, "errorDescription");

	snprintf(url, sizeof url, "http://%s:%u" CONTROL_URL_PATH, ip, port);
	if (UpnpRegisterClient(client_callback, NULL, &client) !=
		UPNP_E_SUCCESS) {
		fprintf(stderr, "UpnpRegisterClient failed\n");
		err = 1;
	} else {
		rc = UpnpGetServiceVarStatus(client, url, RAW_TEXT, &value);
		if (rc != UPNP_E_SUCCESS || !value ||
			strcmp(value, NAME_OK) != 0) {
			fprintf(stderr,
				"Variable name: expected %d and \"%s\", got "
				"%d and \"%s\"\n",
				UPNP_E_SUCCESS,
				NAME_OK,
				rc,
				value ? value : "(none)");
			err = 1;
		}
		ixmlFreeDOMString(value);
		UpnpUnRegisterClient(client);
	}

	UpnpUnRegisterRootDevice(handle);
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
