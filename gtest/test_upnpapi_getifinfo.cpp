// UpnpGetIfInfo(NULL) must prefer an interface with link.
//
// It took the first interface that was up and not a loopback, also one that
// has no carrier (a bridge without ports, an unplugged network card). Nothing
// sent on it arrives, so discovery failed although the next interface was
// fine.
//
// getifaddrs() is replaced through the --wrap option of the linker, so that
// the tests do not depend on the interfaces of the host.

#include "gtest/gtest.h"

extern "C" {
#include "upnpapi.h"
}

#include <arpa/inet.h>
#include <deque>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

namespace
{

constexpr unsigned int NO_LINK = IFF_UP | IFF_BROADCAST | IFF_MULTICAST;
constexpr unsigned int LINK = NO_LINK | IFF_RUNNING;

struct Entry
{
	ifaddrs ifa{};
	sockaddr_storage addr{};
	sockaddr_storage mask{};
};

// A deque keeps the addresses of its elements when it grows.
std::deque<Entry> g_entries;

// Adds an entry with an IPv4 or IPv6 address, or with an address of another
// family if ip is null: getifaddrs() lists the link-layer address too.
void add(const char *name, unsigned int flags, const char *ip)
{
	g_entries.emplace_back();
	Entry &e = g_entries.back();
	auto *v4 = reinterpret_cast<sockaddr_in *>(&e.addr);
	auto *v6 = reinterpret_cast<sockaddr_in6 *>(&e.addr);

	if (ip == nullptr)
		e.addr.ss_family = AF_PACKET;
	else if (inet_pton(AF_INET, ip, &v4->sin_addr) == 1)
		e.addr.ss_family = AF_INET;
	else if (inet_pton(AF_INET6, ip, &v6->sin6_addr) == 1)
		e.addr.ss_family = AF_INET6;
	e.mask.ss_family = e.addr.ss_family;
	e.ifa.ifa_name = const_cast<char *>(name);
	e.ifa.ifa_flags = flags;
	e.ifa.ifa_addr = reinterpret_cast<sockaddr *>(&e.addr);
	e.ifa.ifa_netmask = reinterpret_cast<sockaddr *>(&e.mask);
	if (g_entries.size() > 1)
		g_entries[g_entries.size() - 2].ifa.ifa_next = &e.ifa;
}

class UpnpGetIfInfoLink : public ::testing::Test
{
protected:
	void SetUp() override
	{
		g_entries.clear();
		gIF_NAME[0] = '\0';
		gIF_IPV4[0] = '\0';
		add("lo", IFF_UP | IFF_LOOPBACK | IFF_RUNNING, "127.0.0.1");
	}
};

} // namespace

extern "C" int __wrap_getifaddrs(ifaddrs **ifap)
{
	*ifap = &g_entries.front().ifa;
	return 0;
}

extern "C" void __wrap_freeifaddrs(ifaddrs *) {}

TEST_F(UpnpGetIfInfoLink, interface_with_link_is_preferred)
{
	// A port of the bridge br0: it has link, but no IP address.
	add("eth0", LINK, nullptr);
	add("br1", NO_LINK, "10.10.10.20");
	add("br0", LINK, "192.168.0.4");

	ASSERT_EQ(UpnpGetIfInfo(nullptr), UPNP_E_SUCCESS);
	EXPECT_STREQ(gIF_NAME, "br0");
	EXPECT_STREQ(gIF_IPV4, "192.168.0.4");
}

TEST_F(UpnpGetIfInfoLink, first_interface_is_used_when_none_has_link)
{
	// A device may start before its network is up.
	add("eth0", NO_LINK, "192.168.0.4");
	add("eth1", NO_LINK, "192.168.1.4");

	ASSERT_EQ(UpnpGetIfInfo(nullptr), UPNP_E_SUCCESS);
	EXPECT_STREQ(gIF_NAME, "eth0");
	EXPECT_STREQ(gIF_IPV4, "192.168.0.4");
}

TEST_F(UpnpGetIfInfoLink, link_without_ipv4_address_is_not_preferred)
{
	// The host side of a container: it always has link, but only an IPv6
	// link-local address.
	add("eth0", NO_LINK, "192.168.0.4");
	add("veth0", LINK, "fe80::1");

	ASSERT_EQ(UpnpGetIfInfo(nullptr), UPNP_E_SUCCESS);
	EXPECT_STREQ(gIF_NAME, "eth0");
	EXPECT_STREQ(gIF_IPV4, "192.168.0.4");
}

TEST_F(UpnpGetIfInfoLink, named_interface_is_used_without_link)
{
	add("br1", NO_LINK, "10.10.10.20");
	add("br0", LINK, "192.168.0.4");

	ASSERT_EQ(UpnpGetIfInfo("br1"), UPNP_E_SUCCESS);
	EXPECT_STREQ(gIF_NAME, "br1");
	EXPECT_STREQ(gIF_IPV4, "10.10.10.20");
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
