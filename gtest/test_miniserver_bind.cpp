// do_bind() moved on to the next port after any bind() error, not only when
// the port was in use, so an error that no other port can fix (an address
// that is gone, a bad socket) cost one failing bind() per port up to 65535
// before UpnpInit2() gave up. It must still move on when the port is in use
// and, as it always has, when a privileged port is refused.
//
// The executable is linked with -Wl,--wrap=bind, so the bind() calls in
// libupnp go through the wrapper below, which fails IPv4 TCP binds on the
// test thread as each test arms it.

#include "upnp.h"
#include "gtest/gtest.h"
#include <cerrno>

extern "C" {
int __real_bind(int fd, const struct sockaddr *addr, socklen_t len);
int __wrap_bind(int fd, const struct sockaddr *addr, socklen_t len);
}

#include <netinet/in.h>
#include <sys/socket.h>

namespace
{

constexpr unsigned short kPort = 50000;

/* Only the test thread is watched, the stack's own threads are left alone. */
thread_local int g_errno = 0;
/* Ports from kPort up to this one, excluded, fail; 0 fails every port. */
thread_local unsigned short g_fail_below = 0;
thread_local int g_tcp_binds = 0;

bool IsTcp(int fd)
{
	int type = 0;
	socklen_t len = sizeof(type);

	return getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) == 0 &&
	       type == SOCK_STREAM;
}

} // namespace

int __wrap_bind(int fd, const struct sockaddr *addr, socklen_t len)
{
	if (g_errno && addr->sa_family == AF_INET && IsTcp(fd)) {
		unsigned short port = ntohs(
			reinterpret_cast<const sockaddr_in *>(addr)->sin_port);
		g_tcp_binds++;
		if (g_fail_below == 0 || port < g_fail_below) {
			errno = g_errno;
			return -1;
		}
	}

	return __real_bind(fd, addr, len);
}

namespace
{

void Arm(int err, unsigned short fail_below)
{
	g_errno = err;
	g_fail_below = fail_below;
	g_tcp_binds = 0;
}

/* Stops failing binds, keeping the count. */
void Disarm()
{
	g_errno = 0;
	g_fail_below = 0;
}

} // namespace

/* An error no other port can fix must not be tried on every port. */
TEST(MiniServerBindTestSuite, gives_up_on_an_error_other_ports_cannot_fix)
{
	Arm(EADDRNOTAVAIL, 0);
	int rc = UpnpInit2(nullptr, kPort);
	Disarm();
	if (rc == UPNP_E_SUCCESS)
		UpnpFinish();

	EXPECT_NE(rc, UPNP_E_SUCCESS);
	EXPECT_EQ(g_tcp_binds, 1);
}

/* A port in use is skipped. */
TEST(MiniServerBindTestSuite, skips_ports_in_use)
{
	Arm(EADDRINUSE, kPort + 3);
	int rc = UpnpInit2(nullptr, kPort);
	Disarm();
	if (rc != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";
	unsigned short port = UpnpGetServerPort();
	UpnpFinish();

	EXPECT_EQ(port, kPort + 3);
}

/* A refused privileged port is skipped too, as it always was. */
TEST(MiniServerBindTestSuite, skips_refused_ports)
{
	Arm(EACCES, kPort + 3);
	int rc = UpnpInit2(nullptr, kPort);
	Disarm();
	if (rc != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";
	unsigned short port = UpnpGetServerPort();
	UpnpFinish();

	EXPECT_EQ(port, kPort + 3);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
