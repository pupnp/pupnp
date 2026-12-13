/* HTTP listeners are optional independently of SSDP. The XML server below
 * belongs to the application, not pupnp. No external hosts are needed. */
#include "upnp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
	#include <arpa/inet.h>
	#include <errno.h>
	#include <ifaddrs.h>
	#include <net/if.h>
	#include <poll.h>
	#include <signal.h>
	#include <sys/socket.h>
	#include <sys/wait.h>
	#include <unistd.h>

	#ifndef MSG_NOSIGNAL
		#define MSG_NOSIGNAL 0
	#endif

	#define CHECK(expr) \
		do { \
			if (!(expr)) { \
				fprintf(stderr, \
					"FAIL line %d: %s\n", \
					__LINE__, \
					#expr); \
				goto cleanup; \
			} \
		} while (0)

static const char xml[] =
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device><deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>External BasicDevice</friendlyName>"
	"<manufacturer>Test</manufacturer><modelName>Test</modelName>"
	"<UDN>uuid:listener-lifecycle-test</UDN></device></root>";

static int event(Upnp_EventType type, void *data, void *cookie)
{
	(void)type;
	(void)data;
	(void)cookie;
	return 0;
}

/* SDK initialization needs an IPv4 interface, but the test never receives
 * multicast packets. All HTTP traffic stays on this host. */
static int find_interface(char *name, size_t name_size, struct in_addr *address)
{
	struct ifaddrs *interfaces, *iface;
	int found = 0;
	if (getifaddrs(&interfaces) != 0)
		return 0;
	for (iface = interfaces; iface; iface = iface->ifa_next) {
		if (!iface->ifa_addr || iface->ifa_addr->sa_family != AF_INET ||
			(iface->ifa_flags & IFF_LOOPBACK) ||
			!(iface->ifa_flags & IFF_MULTICAST) ||
			!(iface->ifa_flags & IFF_UP))
			continue;
		if (!found)
			snprintf(name, name_size, "%s", iface->ifa_name);
		if (strcmp(name, iface->ifa_name) != 0)
			continue;
		/* Match the SDK, which keeps the last IPv4 address of the
		 * selected interface when it has multiple addresses. */
		*address = ((struct sockaddr_in *)iface->ifa_addr)->sin_addr;
		found = 1;
	}
	freeifaddrs(interfaces);
	return found;
}

static int tcp_socket(
	struct in_addr address, unsigned short port, int listening)
{
	struct sockaddr_in addr;
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	if (listening) {
		int one = 1;
		setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	}
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr = address;
	addr.sin_port = htons(port);
	if ((listening ? bind(fd, (struct sockaddr *)&addr, sizeof(addr))
		       : connect(fd, (struct sockaddr *)&addr, sizeof(addr))) <
			0 ||
		(listening && listen(fd, 8) < 0)) {
		int saved_errno = errno;
		close(fd);
		errno = saved_errno;
		return -1;
	}
	return fd;
}

static unsigned short socket_port(int fd)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	if (getsockname(fd, (struct sockaddr *)&addr, &len))
		return 0;
	return ntohs(addr.sin_port);
}

static void serve_xml(int listener, pid_t parent)
{
	for (;;) {
		char request[4096], response[8192];
		struct pollfd pfd = {listener, POLLIN, 0};
		int fd;
		/* Do not leave a fixture behind if ASan aborts the parent. */
		if (getppid() != parent)
			_exit(0);
		if (poll(&pfd, 1, 100) <= 0)
			continue;
		fd = accept(listener, NULL, NULL);
		int len;
		if (fd < 0)
			_exit(1);
		if (recv(fd, request, sizeof(request), 0) > 0) {
			len = snprintf(response,
				sizeof(response),
				"HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\n"
				"Content-Length: %zu\r\nConnection: "
				"close\r\n\r\n%s",
				strlen(xml),
				xml);
			if (send(fd, response, (size_t)len, MSG_NOSIGNAL) !=
				len)
				_exit(1);
		}
		close(fd);
	}
}

int main(void)
{
	int result = EXIT_FAILURE, initialized = 0, registered = 0;
	int external = -1, probe = -1;
	pid_t child = -1, parent = getpid();
	unsigned short reserved;
	struct in_addr address, loopback;
	char url[256];
	char name[IF_NAMESIZE + 1];
	UpnpDevice_Handle device;
	#ifdef UPNP_HAVE_CLIENT
	UpnpClient_Handle client;
		#ifdef UPNP_HAVE_GENA
	Upnp_SID sid;
	int timeout = 60;
		#endif
	#endif
	#ifdef UPNP_HAVE_WEBSERVER
	unsigned short port;
	#endif

	if (!find_interface(name, sizeof(name), &address)) {
		puts("SKIP: no suitable IPv4 interface is up");
		return 77;
	}
	memset(&loopback, 0, sizeof(loopback));
	loopback.s_addr = htonl(INADDR_LOOPBACK);
	signal(SIGPIPE, SIG_IGN);
	alarm(30);
	CHECK(UpnpInit3(name, 0, ~UPNP_INIT_NO_WEB_SERVER) ==
		UPNP_E_INVALID_PARAM);
	CHECK(!UpnpIsWebserverEnabled());
	external = tcp_socket(loopback, 0, 1);
	if (external < 0)
		perror("external XML server");
	CHECK(external >= 0);
	snprintf(url,
		sizeof(url),
		"http://127.0.0.1:%u/device.xml",
		socket_port(external));
	child = fork();
	CHECK(child >= 0);
	if (!child)
		serve_xml(external, parent);
	close(external);
	external = -1;
	probe = tcp_socket(address, 0, 1);
	CHECK(probe >= 0);
	reserved = socket_port(probe);
	close(probe);
	probe = -1;
	CHECK(UpnpInit3(name, reserved, UPNP_INIT_NO_WEB_SERVER) ==
		UPNP_E_SUCCESS);
	initialized = 1;
	CHECK(UpnpInit2(name, 0) == UPNP_E_INIT);
	CHECK(!UpnpIsWebserverEnabled());
	CHECK(!UpnpGetServerPort() && !UpnpGetServerPort6() &&
		!UpnpGetServerUlaGuaPort6());
	CHECK(UpnpEnableWebserver(1) == UPNP_E_NO_WEB_SERVER);
	CHECK(UpnpEnableWebserver(0) == UPNP_E_NO_WEB_SERVER);
	CHECK(UpnpSetWebServerRootDir(".") == UPNP_E_NO_WEB_SERVER);
	CHECK(UpnpSetWebServerCorsString("*") == UPNP_E_NO_WEB_SERVER);
	CHECK(UpnpAddVirtualDir("/vdir", NULL, NULL) == UPNP_E_NO_WEB_SERVER);
	/* Neither initialization nor a rejected activation bound the port. */
	probe = tcp_socket(address, reserved, 1);
	CHECK(probe >= 0);
	close(probe);
	probe = -1;
	probe = tcp_socket(address, reserved, 0);
	CHECK(probe < 0 && errno == ECONNREFUSED);
	CHECK(UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
		      xml,
		      strlen(xml),
		      1,
		      event,
		      NULL,
		      &device) == UPNP_E_NO_WEB_SERVER);
	CHECK(UpnpRegisterRootDevice2(
		      UPNPREG_URL_DESC, url, 0, 1, event, NULL, &device) ==
		UPNP_E_NO_WEB_SERVER);
	CHECK(UpnpRegisterRootDevice3(url, event, NULL, &device, AF_INET) ==
		UPNP_E_SUCCESS);
	registered = 1;
	/* Sending SSDP is supported; receiving our own multicast is not
	 * required. */
	CHECK(UpnpSendAdvertisement(device, 1800) == UPNP_E_SUCCESS);
	CHECK(!UpnpGetServerPort() && !UpnpGetServerPort6() &&
		!UpnpGetServerUlaGuaPort6());
	#ifdef UPNP_HAVE_CLIENT
	CHECK(UpnpRegisterClient(event, NULL, &client) == UPNP_E_SUCCESS);
		#ifdef UPNP_HAVE_GENA
	CHECK(UpnpSubscribe(client, url, &timeout, sid) ==
		UPNP_E_NO_WEB_SERVER);
	CHECK(UpnpSubscribeAsync(client, url, 60, event, NULL) ==
		UPNP_E_NO_WEB_SERVER);
		#endif
	CHECK(UpnpUnRegisterClient(client) == UPNP_E_SUCCESS);
	#endif
	CHECK(UpnpUnRegisterRootDevice(device) == UPNP_E_SUCCESS);
	registered = 0;
	CHECK(UpnpFinish() == UPNP_E_SUCCESS);
	initialized = 0;
	CHECK(!UpnpGetServerPort());
	CHECK(UpnpInit3("no-such-pupnp-interface", 0, 0) ==
		UPNP_E_INVALID_INTERFACE);
	CHECK(UpnpInit2(name, 0) == UPNP_E_SUCCESS);
	initialized = 1;
	#ifdef UPNP_HAVE_WEBSERVER
	port = UpnpGetServerPort();
	CHECK(port != 0 && UpnpIsWebserverEnabled());
	CHECK(UpnpEnableWebserver(0) == UPNP_E_SUCCESS);
	CHECK(!UpnpIsWebserverEnabled());
	CHECK(UpnpGetServerPort() == port);
	probe = tcp_socket(address, port, 0);
	CHECK(probe >= 0);
	close(probe);
	probe = -1;
		#if defined(UPNP_HAVE_CLIENT) && defined(UPNP_HAVE_GENA)
	CHECK(UpnpRegisterClient(event, NULL, &client) == UPNP_E_SUCCESS);
	/* The XML fixture is not a GENA publisher: reaching it must produce
	 * BAD_RESPONSE, rather than rejecting a subscription locally. */
	CHECK(UpnpSubscribe(client, url, &timeout, sid) == UPNP_E_BAD_RESPONSE);
	CHECK(UpnpUnRegisterClient(client) == UPNP_E_SUCCESS);
		#endif
	CHECK(UpnpEnableWebserver(1) == UPNP_E_SUCCESS);
	CHECK(UpnpIsWebserverEnabled() && UpnpGetServerPort() == port);
	#endif
	CHECK(UpnpFinish() == UPNP_E_SUCCESS);
	initialized = 0;
	CHECK(UpnpInit3(name, 0, UPNP_INIT_DEFAULT) == UPNP_E_SUCCESS);
	initialized = 1;
	#ifdef UPNP_HAVE_WEBSERVER
	CHECK(UpnpGetServerPort() != 0 && UpnpIsWebserverEnabled());
	CHECK(UpnpAddVirtualDir("/vdir", NULL, NULL) == UPNP_E_SUCCESS);
	#endif
	result = EXIT_SUCCESS;
cleanup:
	if (probe >= 0)
		close(probe);
	if (registered)
		UpnpUnRegisterRootDevice(device);
	if (initialized)
		UpnpFinish();
	if (external >= 0)
		close(external);
	if (child > 0) {
		kill(child, SIGTERM);
		waitpid(child, NULL, 0);
	}
	return result;
}
#else
int main(void)
{
	puts("SKIP: POSIX socket fixture");
	return 77;
}
#endif
