// The values given to UpnpAcceptSubscription() and UpnpNotify() are the text
// of the state variables, so an event must carry them escaped.
//
// GeneratePropertySet() wrote them into the property set as they were. A value
// with '&' or '<' made the event malformed, and the control point never got
// it; a value with markup reached the control point as elements.
//
// The library is the device and the control point here: the values must come
// back from the event unchanged.

#include "UpnpEvent.h"
#include "UpnpSubscriptionRequest.h"
#include "ixml.h"
#include "upnp.h"
#include "gtest/gtest.h"
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace
{

#define TEST_UDN "uuid:e5ca9e00-0000-4000-8000-000000000001"
#define TEST_SERVICE_ID "urn:upnp-org:serviceId:Escape"

const char desc[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>event escape</friendlyName>"
	"<UDN>" TEST_UDN "</UDN>"
	"<serviceList><service>"
	"<serviceType>urn:schemas-upnp-org:service:Escape:1</serviceType>"
	"<serviceId>" TEST_SERVICE_ID "</serviceId>"
	"<SCPDURL>/scpd.xml</SCPDURL>"
	"<controlURL>/control/escape</controlURL>"
	"<eventSubURL>/event/escape</eventSubURL>"
	"</service></serviceList>"
	"</device></root>";

const char *names[] = {"Text", "Markup", "Entity"};
// The last one is not an escaped '&': the value is these five characters.
const char *special[] = {"a&b<c>d\"e'f", "<b>bold</b>", "&amp;"};
const char *plain[] = {"1", "2", "3"};

UpnpDevice_Handle g_device{-1};
const char **g_initial{nullptr};

std::mutex g_m;
std::condition_variable g_cv;
// The values of each event received.
std::vector<std::vector<std::string>> g_events;

int device_callback(Upnp_EventType type, void *event, void *)
{
	if (type == UPNP_EVENT_SUBSCRIPTION_REQUEST) {
		auto *r = static_cast<const UpnpSubscriptionRequest *>(event);
		UpnpAcceptSubscription(g_device,
			UpnpSubscriptionRequest_get_UDN_cstr(r),
			UpnpSubscriptionRequest_get_ServiceId_cstr(r),
			names,
			g_initial,
			3,
			UpnpSubscriptionRequest_get_SID_cstr(r));
	}
	return 0;
}

// The text of the element, or a note that it does not hold just text.
std::string value_of(IXML_Document *doc, const char *name)
{
	IXML_NodeList *list = ixmlDocument_getElementsByTagName(doc, name);
	IXML_Node *text = ixmlNode_getFirstChild(ixmlNodeList_item(list, 0));
	std::string value = "(not a single text node)";

	if (text && ixmlNode_getNodeType(text) == eTEXT_NODE &&
		!ixmlNode_getNextSibling(text))
		value = ixmlNode_getNodeValue(text);
	ixmlNodeList_free(list);
	return value;
}

int client_callback(Upnp_EventType type, void *event, void *)
{
	if (type == UPNP_EVENT_RECEIVED) {
		IXML_Document *doc = UpnpEvent_get_ChangedVariables(
			static_cast<const UpnpEvent *>(event));
		std::vector<std::string> values;

		for (const char *name : names)
			values.push_back(value_of(doc, name));
		std::lock_guard<std::mutex> lk(g_m);
		g_events.push_back(values);
		g_cv.notify_all();
	}
	return 0;
}

bool wait_events(size_t count)
{
	std::unique_lock<std::mutex> lk(g_m);
	return g_cv.wait_for(lk, std::chrono::seconds(5), [count] {
		return g_events.size() >= count;
	});
}

class GenaEventEscape : public ::testing::Test
{
protected:
	// The stack is started as in the other tests; UPNP_TEST_IFNAME and
	// UPNP_TEST_PORT select another interface or port.
	void SetUp() override
	{
		const char *ifname = getenv("UPNP_TEST_IFNAME");
		const char *port = getenv("UPNP_TEST_PORT");

		g_events.clear();
		ASSERT_EQ(UpnpInit2(ifname,
				  port ? static_cast<unsigned short>(atoi(port))
				       : 0),
			UPNP_E_SUCCESS);
		ASSERT_EQ(UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
				  desc,
				  strlen(desc),
				  1,
				  device_callback,
				  nullptr,
				  &g_device),
			UPNP_E_SUCCESS);
		ASSERT_EQ(
			UpnpRegisterClient(client_callback, nullptr, &client_),
			UPNP_E_SUCCESS);
	}
	void TearDown() override { UpnpFinish(); }

	void Subscribe(const char **initial)
	{
		std::string url = std::string("http://") +
				  UpnpGetServerIpAddress() + ":" +
				  std::to_string(UpnpGetServerPort()) +
				  "/event/escape";
		int timeout = 1800;
		Upnp_SID sid;

		g_initial = initial;
		ASSERT_EQ(UpnpSubscribe(client_, url.c_str(), &timeout, sid),
			UPNP_E_SUCCESS);
	}

	UpnpClient_Handle client_{-1};
};

const std::vector<std::string> expected(special, special + 3);

} // namespace

TEST_F(GenaEventEscape, initial_event_keeps_the_values)
{
	Subscribe(special);
	ASSERT_TRUE(wait_events(1)) << "the initial event did not arrive";
	EXPECT_EQ(g_events[0], expected);
}

TEST_F(GenaEventEscape, notified_event_keeps_the_values)
{
	Subscribe(plain);
	ASSERT_TRUE(wait_events(1)) << "the initial event did not arrive";
	ASSERT_EQ(
		UpnpNotify(
			g_device, TEST_UDN, TEST_SERVICE_ID, names, special, 3),
		UPNP_E_SUCCESS);
	ASSERT_TRUE(wait_events(2)) << "the notified event did not arrive";
	EXPECT_EQ(g_events[1], expected);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
