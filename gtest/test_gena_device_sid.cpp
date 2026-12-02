// regression: GHSA-q58m-892c-pppg (handled as hardening)
// The subscription ID (SID) that a device hands out is the only thing a
// subscriber needs to renew or cancel the subscription, and the device does
// not tie it to the subscriber's address. The SIDs were version 1 UUIDs with
// a clock sequence and node that never change, so every subscriber learned
// them from its own SID and only the time of another subscriber's SUBSCRIBE,
// in microseconds, remained to be guessed. A LAN peer could then cancel the
// subscriptions of other control points.
//
// The test subscribes a few times and checks that the SIDs are random
// (version 4) UUIDs that share nothing but the version and variant.
//
// Based on the test in the report by Travis Baldwin (w116tjb).

#include "upnp.h"
#include "gtest/gtest.h"
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace
{

#define EVENT_PATH "/event/sid"

const char device_desc[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>sid</friendlyName>"
	"<manufacturer>Test</manufacturer>"
	"<modelName>Test</modelName>"
	"<UDN>uuid:sidtest0-0000-0000-0000-000000000000</UDN>"
	"<serviceList><service>"
	"<serviceType>urn:schemas-upnp-org:service:Basic:1</serviceType>"
	"<serviceId>urn:upnp-org:serviceId:Basic</serviceId>"
	"<SCPDURL>/scpd.xml</SCPDURL>"
	"<controlURL>/control/sid</controlURL>"
	"<eventSubURL>" EVENT_PATH "</eventSubURL>"
	"</service></serviceList>"
	"</device>"
	"</root>";

int device_callback(Upnp_EventType, void *, void *) { return 0; }

// Sends a SUBSCRIBE to the device; returns the SID of the reply or "".
std::string Subscribe()
{
	std::string host = std::string(UpnpGetServerIpAddress()) + ":" +
			   std::to_string(UpnpGetServerPort());
	// The device callback does not accept the subscription with initial
	// values, so no NOTIFY is sent to the callback URL.
	std::string req = "SUBSCRIBE " EVENT_PATH " HTTP/1.1\r\n"
			  "HOST: " +
			  host +
			  "\r\n"
			  "CALLBACK: <http://" +
			  std::string(UpnpGetServerIpAddress()) +
			  ":9/>\r\n"
			  "NT: upnp:event\r\n"
			  "TIMEOUT: Second-1800\r\n"
			  "CONTENT-LENGTH: 0\r\n"
			  "\r\n";
	sockaddr_in addr{};
	timeval tv{};
	std::string reply;
	char buf[1024];

	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return "";
	tv.tv_sec = 10;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(UpnpGetServerPort());
	if (inet_pton(AF_INET, UpnpGetServerIpAddress(), &addr.sin_addr) == 1 &&
		connect(fd,
			reinterpret_cast<sockaddr *>(&addr),
			sizeof(addr)) == 0 &&
		send(fd, req.data(), req.size(), 0) ==
			static_cast<ssize_t>(req.size())) {
		while (reply.find("\r\n\r\n") == std::string::npos) {
			ssize_t n = recv(fd, buf, sizeof(buf), 0);
			if (n <= 0)
				break;
			reply.append(buf, static_cast<size_t>(n));
		}
	}
	close(fd);

	size_t pos = reply.find("\r\nSID:");
	if (pos == std::string::npos)
		return "";
	pos += 6;
	while (pos < reply.size() && reply[pos] == ' ')
		++pos;
	return reply.substr(pos, reply.find("\r\n", pos) - pos);
}

} // namespace

TEST(GenaDeviceSid, sids_are_random_uuids)
{
	if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";

	UpnpDevice_Handle handle = -1;
	ASSERT_EQ(UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
			  device_desc,
			  strlen(device_desc),
			  1,
			  device_callback,
			  nullptr,
			  &handle),
		UPNP_E_SUCCESS);

	std::vector<std::string> sids;
	for (int i = 0; i < 4; ++i) {
		std::string sid = Subscribe();
		// "uuid:xxxxxxxx-xxxx-Vxxx-Yxxx-xxxxxxxxxxxx"
		ASSERT_EQ(sid.size(), 41u) << "SID \"" << sid << "\"";
		sids.push_back(sid);
	}

	std::set<std::string> clock_seq_and_node;
	for (const auto &sid : sids) {
		EXPECT_EQ(sid[19], '4') << sid << " is not a random UUID";
		EXPECT_NE(std::string("89ab").find(sid[24]), std::string::npos)
			<< sid;
		clock_seq_and_node.insert(sid.substr(25));
	}
	// Version 1 UUIDs of one process share clock sequence and node.
	EXPECT_EQ(clock_seq_and_node.size(), sids.size());

	UpnpUnRegisterRootDevice(handle);
	UpnpFinish();
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
