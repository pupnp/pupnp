// readFromSSDPSocket() returned -1 on any recvfrom() error, and ssdp_read()
// closes the socket for good when it does. The control point search sockets
// are non-blocking, so a datagram the kernel drops after poll() reported it
// (a bad UDP checksum on Linux) gives EAGAIN, and a signal gives EINTR: either
// closed the socket and the control point stopped getting search responses.

#include "upnp.h"
#include "gtest/gtest.h"

extern "C" {
#include "config.h"
#include "ssdplib.h"
}

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

TEST(SsdpReadTestSuite, empty_nonblocking_socket_is_not_an_error)
{
	int sock = socket(AF_INET, SOCK_DGRAM, 0);
	ASSERT_GE(sock, 0);
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	ASSERT_EQ(bind(sock, (struct sockaddr *)&addr, sizeof(addr)), 0);
	ASSERT_EQ(fcntl(sock, F_SETFL, fcntl(sock, F_GETFL) | O_NONBLOCK), 0);

	// Nothing to read: recvfrom() fails with EAGAIN.
	EXPECT_EQ(readFromSSDPSocket(sock), 0);

	close(sock);
}

namespace
{

std::mutex g_alive_m;
std::condition_variable g_alive_cv;
bool g_alive{false};

int alive_callback(Upnp_EventType type, void *event, void *)
{
	// Other devices may be on the network too.
	if (type == UPNP_DISCOVERY_ADVERTISEMENT_ALIVE &&
		strcmp(UpnpDiscovery_get_DeviceID_cstr(
			       static_cast<UpnpDiscovery *>(event)),
			"uuid:space-before-colon") == 0) {
		std::lock_guard<std::mutex> lk(g_alive_m);
		g_alive = true;
		g_alive_cv.notify_all();
	}
	return 0;
}

} // namespace

// An HTTP request with whitespace before the colon of a header field is
// refused, since it can be framed in two ways. An SSDP message cannot: it ends
// with its datagram, and is still read.
TEST(SsdpReadTestSuite, space_before_colon_is_accepted)
{
	static const char alive[] = "NOTIFY * HTTP/1.1\r\n"
				    "HOST : 239.255.255.250:1900\r\n"
				    "CACHE-CONTROL : max-age=1800\r\n"
				    "LOCATION : http://127.0.0.1:1/desc.xml\r\n"
				    "NT : upnp:rootdevice\r\n"
				    "NTS : ssdp:alive\r\n"
				    "SERVER : test/1.0 UPnP/1.0\r\n"
				    "USN : uuid:space-before-colon"
				    "::upnp:rootdevice\r\n"
				    "\r\n";

	if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";
	UpnpClient_Handle handle = -1;
	ASSERT_EQ(UpnpRegisterClient(alive_callback, nullptr, &handle),
		UPNP_E_SUCCESS);

	int sock = socket(AF_INET, SOCK_DGRAM, 0);
	ASSERT_GE(sock, 0);
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	ASSERT_EQ(bind(sock, (struct sockaddr *)&addr, sizeof(addr)), 0);
	ASSERT_EQ(getsockname(sock, (struct sockaddr *)&addr, &len), 0);
	ASSERT_EQ(sendto(sock,
			  alive,
			  sizeof(alive) - 1,
			  0,
			  (struct sockaddr *)&addr,
			  sizeof(addr)),
		(ssize_t)(sizeof(alive) - 1));

	EXPECT_EQ(readFromSSDPSocket(sock), 0);
	{
		std::unique_lock<std::mutex> lk(g_alive_m);
		EXPECT_TRUE(g_alive_cv.wait_for(
			lk, std::chrono::seconds(10), [] { return g_alive; }));
	}

	close(sock);
	UpnpUnRegisterClient(handle);
	UpnpFinish();
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
