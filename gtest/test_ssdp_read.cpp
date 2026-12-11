// readFromSSDPSocket() returned -1 on any recvfrom() error, and ssdp_read()
// closes the socket for good when it does. The control point search sockets
// are non-blocking, so a datagram the kernel drops after poll() reported it
// (a bad UDP checksum on Linux) gives EAGAIN, and a signal gives EINTR: either
// closed the socket and the control point stopped getting search responses.

#include "gtest/gtest.h"

extern "C" {
#include "config.h"
#include "ssdplib.h"
}

#include <cstring>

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

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
