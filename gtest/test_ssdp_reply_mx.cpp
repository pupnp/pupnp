// ssdp_handle_device_request() schedules one reply per registered device
// after a random delay in [0, window) seconds, the window being the MX of
// the M-SEARCH minus a fudge factor. It took that factor off the same
// variable inside the per-device loop, so each further device got a smaller
// window: with MX 5 the windows were 4, 3, 2 and 1 s, and the fourth device
// always replied at once. It also ignored the result of
// TimerThreadSchedule(), so a reply that could not be scheduled leaked.
//
// It also answered any source address (GHSA-wv22-4rqj-m9xr). The source of a
// datagram can be forged, and the replies are larger than the request, so a
// device that can be reached from outside could be used to flood a third
// party.
//
// The executable is linked with -Wl,--wrap=TimerThreadSchedule and
// --wrap=free: the first records the delays, or fails, on the test thread;
// the second records what the library frees there.

#include "upnp.h"
#include "gtest/gtest.h"
#include <cstring>
#include <set>
#include <string>
#include <vector>

extern "C" {
#include "TimerThread.h"
#include "httpparser.h"
#include "ssdplib.h"
#include "upnpapi.h"

int __real_TimerThreadSchedule(TimerThread *timer,
	time_t timeout,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id);
int __wrap_TimerThreadSchedule(TimerThread *timer,
	time_t timeout,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id);
void __real_free(void *ptr);
void __wrap_free(void *ptr);
}

#include <arpa/inet.h>
#include <netinet/in.h>

namespace
{

constexpr int kDevices = 4;

/* Only the test thread is watched, the stack's own threads are left alone. */
thread_local bool g_watch = false;
thread_local bool g_fail_schedule = false;
/* Seconds from now of each reply, in scheduling order. */
thread_local std::vector<time_t> g_delays;
/* Arguments of the replies that could not be scheduled, and what was
 * freed while watching. Multisets: a freed argument's address is often
 * handed out again for the next device. */
thread_local std::multiset<void *> g_unscheduled;
thread_local std::multiset<void *> g_freed;

} // namespace

int __wrap_TimerThreadSchedule(TimerThread *timer,
	time_t timeout,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id)
{
	if (g_watch) {
		g_delays.push_back(timeout);
		if (g_fail_schedule) {
			g_unscheduled.insert(job->arg);
			return EOUTOFMEM;
		}
	}

	return __real_TimerThreadSchedule(
		timer, timeout, type, job, duration, id);
}

void __wrap_free(void *ptr)
{
	if (g_watch && ptr)
		g_freed.insert(ptr);
	__real_free(ptr);
}

namespace
{

int device_callback(Upnp_EventType, void *, void *) { return 0; }

std::string DeviceDesc(int i)
{
	return "<?xml version=\"1.0\"?>"
	       "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	       "<specVersion><major>1</major><minor>0</minor></specVersion>"
	       "<device>"
	       "<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	       "<friendlyName>replymx</friendlyName>"
	       "<manufacturer>Test</manufacturer>"
	       "<modelName>Test</modelName>"
	       "<UDN>uuid:replymx-0000-0000-0000-00000000000" +
	       std::to_string(i) +
	       "</UDN>"
	       "</device>"
	       "</root>";
}

class SsdpReplyMxTestSuite : public ::testing::Test
{
protected:
	UpnpDevice_Handle handles[kDevices];

	void SetUp() override
	{
		for (auto &h : handles)
			h = -1;
		if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
			GTEST_SKIP() << "UpnpInit2 failed (no network?)";
		for (int i = 0; i < kDevices; i++) {
			std::string desc = DeviceDesc(i);
			ASSERT_EQ(UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
					  desc.c_str(),
					  desc.size(),
					  1,
					  device_callback,
					  nullptr,
					  &handles[i]),
				UPNP_E_SUCCESS);
		}
	}

	void TearDown() override
	{
		for (auto h : handles)
			if (h != -1)
				UpnpUnRegisterRootDevice(h);
		UpnpFinish();
	}

	/* Hands an M-SEARCH for every device to the device side, watching
	 * what it schedules and frees. */
	void Search(bool fail_schedule, const char *source = "127.0.0.1")
	{
		static const char req[] = "M-SEARCH * HTTP/1.1\r\n"
					  "HOST: 239.255.255.250:1900\r\n"
					  "MAN: \"ssdp:discover\"\r\n"
					  "MX: 5\r\n"
					  "ST: ssdp:all\r\n"
					  "\r\n";
		http_parser_t parser;
		parser_request_init(&parser);
		ASSERT_EQ(parser_append(&parser, req, sizeof(req) - 1),
			PARSE_SUCCESS);
		sockaddr_storage from{};
		auto *sin = reinterpret_cast<sockaddr_in *>(&from);
		sin->sin_family = AF_INET;
		ASSERT_EQ(inet_pton(AF_INET, source, &sin->sin_addr), 1);
		sin->sin_port = htons(1900);
		g_fail_schedule = fail_schedule;
		g_watch = true;
		ssdp_handle_device_request(&parser.msg, &from);
		g_watch = false;
		g_fail_schedule = false;
		httpmsg_destroy(&parser.msg);
	}
};

} // namespace

/* Every device gets the same window: over many searches the later devices
 * must also reply after a delay sometimes, not always at once. */
TEST_F(SsdpReplyMxTestSuite, every_device_gets_the_same_reply_window)
{
	time_t max_delay[kDevices] = {};

	for (int round = 0; round < 50; round++) {
		g_delays.clear();
		Search(false);
		ASSERT_EQ(g_delays.size(), (size_t)kDevices);
		for (int i = 0; i < kDevices; i++)
			if (g_delays[i] > max_delay[i])
				max_delay[i] = g_delays[i];
	}
	for (int i = 0; i < kDevices; i++) {
		EXPECT_GT(max_delay[i], 0) << "device " << i;
		EXPECT_LT(max_delay[i], 5) << "device " << i;
	}
}

/* A reply that cannot be scheduled must be freed. */
TEST_F(SsdpReplyMxTestSuite, unscheduled_reply_is_freed)
{
	g_delays.clear();
	g_unscheduled.clear();
	g_freed.clear();
	Search(true);

	ASSERT_EQ(g_unscheduled.size(), (size_t)kDevices);
	for (void *arg : g_unscheduled)
		EXPECT_GE(g_freed.count(arg), g_unscheduled.count(arg))
			<< "reply argument leaked";
}

/* Only a search from the local network may be answered. The networks are the
 * ones GENA accepts for the callback URL of a subscription, plus loopback and
 * link-local, which are never routed. */
TEST_F(SsdpReplyMxTestSuite, only_local_sources_are_answered)
{
	static const struct
	{
		const char *device;
		const char *source;
		bool answered;
	} tests[] = {
		/* A device on a private network. */
		{"192.168.1.10", "192.168.1.77", true},
		{"192.168.1.10", "192.168.2.77", true},
		{"192.168.1.10", "10.1.2.3", true},
		{"192.168.1.10", "172.16.0.1", true},
		{"192.168.1.10", "172.31.255.254", true},
		{"192.168.1.10", "127.0.0.1", true},
		{"192.168.1.10", "169.254.3.4", true},
		{"192.168.1.10", "203.0.113.5", false},
		{"192.168.1.10", "172.15.255.254", false},
		{"192.168.1.10", "172.32.0.1", false},
		{"192.168.1.10", "192.169.1.77", false},
		{"192.168.1.10", "11.1.2.3", false},
		/* A device with a public address. */
		{"198.51.100.10", "198.51.100.77", true},
		{"198.51.100.10", "198.51.101.77", false},
		{"198.51.100.10", "192.168.1.77", false},
	};
	const std::string ip = gIF_IPV4;
	const std::string netmask = gIF_IPV4_NETMASK;

	strcpy(gIF_IPV4_NETMASK, "255.255.255.0");
	for (const auto &t : tests) {
		strcpy(gIF_IPV4, t.device);
		g_delays.clear();
		/* Counted, but not scheduled: nothing may be sent. */
		Search(true, t.source);
		EXPECT_EQ(g_delays.size(), t.answered ? (size_t)kDevices : 0u)
			<< "device " << t.device << ", source " << t.source;
	}
	strcpy(gIF_IPV4, ip.c_str());
	strcpy(gIF_IPV4_NETMASK, netmask.c_str());
}

/* The same for IPv6, where the prefix of the interface must match. Unique local
 * addresses are not routed on the Internet, and are always answered. */
TEST(SsdpIsLocalSource, ipv6)
{
	static const struct
	{
		const char *device;
		unsigned prefix;
		const char *source;
		int local;
	} tests[] = {
		{"2001:db8:1:2::10", 64, "2001:db8:1:2::77", 1},
		{"2001:db8:1:2::10", 64, "2001:db8:1:3::77", 0},
		{"2001:db8:1:2::10", 64, "fe80::1", 1},
		{"2001:db8:1:2::10", 64, "::1", 1},
		{"fd00:1:2:3::10", 64, "fd00:1:2:3::77", 1},
		{"fd00:1:2:3::10", 64, "2001:db8:1:2::77", 0},
		/* Another network with unique local addresses. */
		{"fd00:1:2:3::10", 64, "fd00:9:8:7::77", 1},
		{"2001:db8:1:2::10", 64, "fd00:1:2:3::77", 1},
		{"2001:db8:1:2::10", 64, "fc00::77", 1},
		{"2001:db8:1:2::10", 64, "fe00::77", 0},
		/* A prefix that does not end at a byte. */
		{"2001:db8:0:10::10", 60, "2001:db8:0:1f::77", 1},
		{"2001:db8:0:10::10", 60, "2001:db8:0:20::77", 0},
		{"2001:db8:0:10::10", 57, "2001:db8:0:7f::77", 1},
		{"2001:db8:0:10::10", 57, "2001:db8:0:80::77", 0},
		{"2001:db8::10", 127, "2001:db8::11", 1},
		{"2001:db8::10", 127, "2001:db8::12", 0},
		{"2001:db8::10", 128, "2001:db8::10", 1},
		{"2001:db8::10", 128, "2001:db8::11", 0},
		{"2001:db8::10", 3, "3fff::77", 1},
		{"2001:db8::10", 3, "4000::77", 0},
		/* The interface has only a link-local address. */
		{"", 0, "2001:db8:1:2::77", 0},
		{"", 0, "fe80::1", 1},
		{"", 0, "fd00:1:2:3::77", 1},
	};
	const std::string ip = gIF_IPV6_ULA_GUA;
	const unsigned prefix = gIF_IPV6_ULA_GUA_PREFIX_LENGTH;

	for (const auto &t : tests) {
		sockaddr_storage from{};
		auto *sin6 = reinterpret_cast<sockaddr_in6 *>(&from);

		sin6->sin6_family = AF_INET6;
		ASSERT_EQ(inet_pton(AF_INET6, t.source, &sin6->sin6_addr), 1);
		strcpy(gIF_IPV6_ULA_GUA, t.device);
		gIF_IPV6_ULA_GUA_PREFIX_LENGTH = t.prefix;
		EXPECT_EQ(ssdp_is_local_source(&from), t.local)
			<< "device " << t.device << ", source " << t.source;
	}
	strcpy(gIF_IPV6_ULA_GUA, ip.c_str());
	gIF_IPV6_ULA_GUA_PREFIX_LENGTH = prefix;
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
