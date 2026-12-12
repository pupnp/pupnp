// NewRequestHandler() reads the IPv4 address to send SSDP messages from out
// of gIF_IPV4, but only when gIF_IPV4 is set; on an interface with no IPv4
// address it handed an uninitialized struct in_addr to
// setsockopt(IP_MULTICAST_IF) for every IPv4 destination. Devices registered
// with UpnpRegisterRootDevice() or UpnpRegisterRootDevice2() are always
// IPv4, so their advertisements went out from whatever address the stack
// held, if any, with a LOCATION that has no host. With no IPv4 address,
// nothing must be sent to an IPv4 destination.
//
// The executable is linked with -Wl,--wrap=setsockopt, so the setsockopt()
// calls in libupnp go through the wrapper below, which counts the
// IP_MULTICAST_IF ones made on the test thread.

#include "upnp.h"
#include "gtest/gtest.h"
#include <cstring>
#include <string>

extern "C" {
#include "upnpapi.h"

int __real_setsockopt(
	int fd, int level, int optname, const void *optval, socklen_t optlen);
int __wrap_setsockopt(
	int fd, int level, int optname, const void *optval, socklen_t optlen);
}

#include <netinet/in.h>
#include <sys/socket.h>

namespace
{

/* Only the test thread is watched, the stack's own threads are left alone. */
thread_local bool g_watch = false;
thread_local int g_ipv4_multicast_if = 0;

} // namespace

int __wrap_setsockopt(
	int fd, int level, int optname, const void *optval, socklen_t optlen)
{
	if (g_watch && level == IPPROTO_IP && optname == IP_MULTICAST_IF)
		g_ipv4_multicast_if++;

	return __real_setsockopt(fd, level, optname, optval, optlen);
}

namespace
{

int device_callback(Upnp_EventType, void *, void *) { return 0; }

const char kDeviceDesc[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>noipv4</friendlyName>"
	"<manufacturer>Test</manufacturer>"
	"<modelName>Test</modelName>"
	"<UDN>uuid:noipv4-0000-0000-0000-000000000000</UDN>"
	"</device>"
	"</root>";

class SsdpNoIpv4TestSuite : public ::testing::Test
{
protected:
	UpnpDevice_Handle handle = -1;
	char saved_ipv4[sizeof(gIF_IPV4)];

	void SetUp() override
	{
		if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
			GTEST_SKIP() << "UpnpInit2 failed (no network?)";
		ASSERT_EQ(UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
				  kDeviceDesc,
				  strlen(kDeviceDesc),
				  1,
				  device_callback,
				  nullptr,
				  &handle),
			UPNP_E_SUCCESS);
		/* As on an interface with no IPv4 address. */
		memcpy(saved_ipv4, gIF_IPV4, sizeof(gIF_IPV4));
		gIF_IPV4[0] = '\0';
	}

	void TearDown() override
	{
		memcpy(gIF_IPV4, saved_ipv4, sizeof(gIF_IPV4));
		if (handle != -1)
			UpnpUnRegisterRootDevice(handle);
		UpnpFinish();
	}
};

} // namespace

TEST_F(SsdpNoIpv4TestSuite, no_ipv4_advertisement_without_an_ipv4_address)
{
	g_ipv4_multicast_if = 0;
	g_watch = true;
	(void)UpnpSendAdvertisement(handle, 100);
	g_watch = false;

	EXPECT_EQ(g_ipv4_multicast_if, 0);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
