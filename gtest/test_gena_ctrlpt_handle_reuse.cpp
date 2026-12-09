// A subscription must stay with the control point client that made it, also
// when that client is unregistered and a new client gets the same handle
// number while the subscription is being made or renewed.
//
// The asynchronous calls carry the generation of the client so that their
// completion callback is not made to a new client on the same handle. But
// genaSubscribe() checked only that the handle was still a client after the
// SUBSCRIBE returned, so it linked the subscription into the new client's
// list (which then got the publisher's events and kept renewing it), and the
// auto-renewal job kept only the handle number, so a failed renewal of the
// old client's subscription was reported to the new client. An
// UpnpSubscribeAsync() job still waiting in the queue when its client was
// unregistered took the new client's generation when it started.
//
// A fake publisher answers a new SUBSCRIBE slowly, grants 15 s (the minimum,
// so the auto-renewal runs 5 s later) and refuses renewals, after a delay.

#include "UpnpEvent.h"
#include "upnp.h"
#include "gtest/gtest.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{

#define TEST_SID "uuid:gena-ctrlpt-handle-reuse-test"

// The stack is started as in the other tests; UPNP_TEST_IFNAME and
// UPNP_TEST_PORT select another interface or port.
int InitStack()
{
	const char *ifname = getenv("UPNP_TEST_IFNAME");
	const char *port = getenv("UPNP_TEST_PORT");

	return UpnpInit2(
		ifname, port ? static_cast<unsigned short>(atoi(port)) : 0);
}

// Answers a new SUBSCRIBE after subscribe_delay_ms with TEST_SID and
// Second-15, a renewal after renew_delay_ms with 412, an UNSUBSCRIBE at
// once. Each connection is served by its own thread.
class FakePublisher
{
public:
	FakePublisher(int subscribe_delay_ms, int renew_delay_ms)
	    : subscribe_delay_ms_(subscribe_delay_ms),
	      renew_delay_ms_(renew_delay_ms)
	{
	}
	~FakePublisher() { Stop(); }

	bool Start()
	{
		sockaddr_in addr{};
		socklen_t len = sizeof(addr);

		fd_ = socket(AF_INET, SOCK_STREAM, 0);
		if (fd_ < 0)
			return false;
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		if (bind(fd_,
			    reinterpret_cast<sockaddr *>(&addr),
			    sizeof(addr)) != 0 ||
			listen(fd_, 4) != 0 ||
			getsockname(fd_,
				reinterpret_cast<sockaddr *>(&addr),
				&len) != 0)
			return false;
		url_ = "http://127.0.0.1:" +
		       std::to_string(ntohs(addr.sin_port)) + "/event";
		thread_ = std::thread(&FakePublisher::Run, this);
		return true;
	}

	void Stop()
	{
		stop_ = true;
		if (thread_.joinable())
			thread_.join();
		for (auto &t : conns_)
			if (t.joinable())
				t.join();
		conns_.clear();
		if (fd_ >= 0)
			close(fd_);
		fd_ = -1;
	}

	const char *Url() const { return url_.c_str(); }
	bool Subscribed() const { return subscribed_; }
	bool RenewalSeen() const { return renewal_seen_; }

private:
	void Run()
	{
		while (!stop_) {
			pollfd pfd{fd_, POLLIN, 0};
			if (poll(&pfd, 1, 100) <= 0)
				continue;
			int c = accept(fd_, nullptr, nullptr);
			if (c < 0)
				continue;
			conns_.emplace_back(&FakePublisher::Serve, this, c);
		}
	}

	void Serve(int c)
	{
		static const char granted[] = "HTTP/1.1 200 OK\r\n"
					      "SID: " TEST_SID "\r\n"
					      "TIMEOUT: Second-15\r\n"
					      "Content-Length: 0\r\n"
					      "\r\n";
		static const char refused[] =
			"HTTP/1.1 412 Precondition Failed\r\n"
			"Content-Length: 0\r\n"
			"\r\n";
		static const char ok[] = "HTTP/1.1 200 OK\r\n"
					 "Content-Length: 0\r\n"
					 "\r\n";
		// Read up to the end of the request headers.
		std::string req;
		char buf[1024];
		while (req.find("\r\n\r\n") == std::string::npos) {
			ssize_t n = recv(c, buf, sizeof(buf), 0);
			if (n <= 0)
				break;
			req.append(buf, static_cast<size_t>(n));
		}
		const char *resp = ok;
		if (req.compare(0, 9, "SUBSCRIBE") == 0) {
			if (req.find("\r\nSID:") == std::string::npos) {
				std::this_thread::sleep_for(
					std::chrono::milliseconds(
						subscribe_delay_ms_));
				subscribed_ = true;
				resp = granted;
			} else {
				renewal_seen_ = true;
				std::this_thread::sleep_for(
					std::chrono::milliseconds(
						renew_delay_ms_));
				resp = refused;
			}
		}
		send(c, resp, strlen(resp), 0);
		close(c);
	}

	int subscribe_delay_ms_;
	int renew_delay_ms_;
	int fd_{-1};
	std::string url_;
	std::atomic<bool> stop_{false};
	std::atomic<bool> subscribed_{false};
	std::atomic<bool> renewal_seen_{false};
	std::thread thread_;
	std::vector<std::thread> conns_;
};

// Sends a NOTIFY for TEST_SID to the control point; returns the status.
int SendNotify()
{
	static const char body[] =
		"<?xml version=\"1.0\"?>\r\n"
		"<e:propertyset xmlns:e=\"urn:schemas-upnp-org:event-1-0\">"
		"<e:property><Status>1</Status></e:property>"
		"</e:propertyset>\r\n";
	std::string req = std::string("NOTIFY / HTTP/1.1\r\n"
				      "HOST: ") +
			  UpnpGetServerIpAddress() + ":" +
			  std::to_string(UpnpGetServerPort()) +
			  "\r\n"
			  "CONTENT-TYPE: text/xml\r\n"
			  "CONTENT-LENGTH: " +
			  std::to_string(sizeof(body) - 1) +
			  "\r\n"
			  "NT: upnp:event\r\n"
			  "NTS: upnp:propchange\r\n"
			  "SEQ: 1\r\n"
			  "SID: " TEST_SID "\r\n"
			  "\r\n" +
			  body;
	sockaddr_in addr{};
	char reply[256] = "";
	int status = -1;

	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	addr.sin_family = AF_INET;
	addr.sin_port = htons(UpnpGetServerPort());
	if (inet_pton(AF_INET, UpnpGetServerIpAddress(), &addr.sin_addr) == 1 &&
		connect(fd,
			reinterpret_cast<sockaddr *>(&addr),
			sizeof(addr)) == 0 &&
		send(fd, req.data(), req.size(), 0) ==
			static_cast<ssize_t>(req.size()) &&
		recv(fd, reply, sizeof(reply) - 1, 0) > 0)
		sscanf(reply, "HTTP/%*d.%*d %d", &status);
	close(fd);
	return status;
}

std::mutex g_m;
int g_new_client_events{0};
int g_new_client_renewal_failures{0};

int old_client_callback(Upnp_EventType, void *, void *) { return 0; }

int new_client_callback(Upnp_EventType type, void *, void *)
{
	std::lock_guard<std::mutex> lk(g_m);
	if (type == UPNP_EVENT_RECEIVED)
		++g_new_client_events;
	else if (type == UPNP_EVENT_AUTORENEWAL_FAILED)
		++g_new_client_renewal_failures;
	return 0;
}

void ResetCallbackState()
{
	std::lock_guard<std::mutex> lk(g_m);
	g_new_client_events = 0;
	g_new_client_renewal_failures = 0;
}

} // namespace

TEST(GenaCtrlptHandleReuse, subscribe_in_flight_stays_with_old_client)
{
	if (InitStack() != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";

	FakePublisher publisher(1000, 0);
	ASSERT_TRUE(publisher.Start());
	ResetCallbackState();
	UpnpClient_Handle handle = -1;
	ASSERT_EQ(UpnpRegisterClient(old_client_callback, nullptr, &handle),
		UPNP_E_SUCCESS);
	ASSERT_EQ(UpnpSubscribeAsync(handle,
			  publisher.Url(),
			  1800,
			  old_client_callback,
			  nullptr),
		UPNP_E_SUCCESS);
	// The SUBSCRIBE waits for the publisher now.
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	ASSERT_EQ(UpnpUnRegisterClient(handle), UPNP_E_SUCCESS);
	UpnpClient_Handle new_handle = -1;
	ASSERT_EQ(UpnpRegisterClient(new_client_callback, nullptr, &new_handle),
		UPNP_E_SUCCESS);
	ASSERT_EQ(new_handle, handle) << "the handle was not reused";

	for (int i = 0; i < 50 && !publisher.Subscribed(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	ASSERT_TRUE(publisher.Subscribed());
	std::this_thread::sleep_for(std::chrono::milliseconds(300));

	EXPECT_EQ(SendNotify(), 412);
	int events;
	{
		std::lock_guard<std::mutex> lk(g_m);
		events = g_new_client_events;
	}
	EXPECT_EQ(events, 0);
	UpnpUnRegisterClient(new_handle);
	UpnpFinish();
}

TEST(GenaCtrlptHandleReuse, renewal_in_flight_not_reported_to_new_client)
{
	if (InitStack() != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";

	FakePublisher publisher(0, 1500);
	ASSERT_TRUE(publisher.Start());
	ResetCallbackState();
	UpnpClient_Handle handle = -1;
	ASSERT_EQ(UpnpRegisterClient(old_client_callback, nullptr, &handle),
		UPNP_E_SUCCESS);
	int timeout = 15;
	Upnp_SID sid;
	ASSERT_EQ(UpnpSubscribe(handle, publisher.Url(), &timeout, sid),
		UPNP_E_SUCCESS);
	// The auto-renewal runs 5 s after a 15 s grant.
	for (int i = 0; i < 100 && !publisher.RenewalSeen(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	ASSERT_TRUE(publisher.RenewalSeen());
	ASSERT_EQ(UpnpUnRegisterClient(handle), UPNP_E_SUCCESS);
	UpnpClient_Handle new_handle = -1;
	ASSERT_EQ(UpnpRegisterClient(new_client_callback, nullptr, &new_handle),
		UPNP_E_SUCCESS);
	ASSERT_EQ(new_handle, handle) << "the handle was not reused";

	// The publisher refuses the renewal 1.5 s after it came in.
	std::this_thread::sleep_for(std::chrono::milliseconds(2500));
	int failures;
	{
		std::lock_guard<std::mutex> lk(g_m);
		failures = g_new_client_renewal_failures;
	}
	EXPECT_EQ(failures, 0);
	UpnpUnRegisterClient(new_handle);
	UpnpFinish();
}

// An UpnpSubscribeAsync() job that is still queued when its client is
// unregistered must not subscribe for the next client on the same handle:
// genaSubscribe() must check the generation of the caller, not take the one
// it finds when the job starts. Slow SUBSCRIBEs keep every worker of the
// send thread pool busy (they also run one at a time, under the subscribe
// lock) so that the job waits in the queue.
TEST(GenaCtrlptHandleReuse, queued_subscribe_stays_with_old_client)
{
	if (InitStack() != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";

	FakePublisher slow(300, 0);
	FakePublisher publisher(0, 0);
	ASSERT_TRUE(slow.Start());
	ASSERT_TRUE(publisher.Start());
	ResetCallbackState();
	UpnpClient_Handle handle = -1;
	ASSERT_EQ(UpnpRegisterClient(old_client_callback, nullptr, &handle),
		UPNP_E_SUCCESS);
	for (int i = 0; i < 20; ++i)
		ASSERT_EQ(UpnpSubscribeAsync(handle,
				  slow.Url(),
				  1800,
				  old_client_callback,
				  nullptr),
			UPNP_E_SUCCESS);
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	ASSERT_EQ(UpnpSubscribeAsync(handle,
			  publisher.Url(),
			  1800,
			  old_client_callback,
			  nullptr),
		UPNP_E_SUCCESS);
	// The job is queued behind the slow SUBSCRIBEs now.
	ASSERT_EQ(UpnpUnRegisterClient(handle), UPNP_E_SUCCESS);
	UpnpClient_Handle new_handle = -1;
	ASSERT_EQ(UpnpRegisterClient(new_client_callback, nullptr, &new_handle),
		UPNP_E_SUCCESS);
	ASSERT_EQ(new_handle, handle) << "the handle was not reused";

	// 20 slow SUBSCRIBEs of 0.3 s, one at a time, then the queued job.
	std::this_thread::sleep_for(std::chrono::milliseconds(8000));
	EXPECT_FALSE(publisher.Subscribed());
	EXPECT_EQ(SendNotify(), 412);
	int events;
	{
		std::lock_guard<std::mutex> lk(g_m);
		events = g_new_client_events;
	}
	EXPECT_EQ(events, 0);
	UpnpUnRegisterClient(new_handle);
	UpnpFinish();
	slow.Stop();
	publisher.Stop();
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
