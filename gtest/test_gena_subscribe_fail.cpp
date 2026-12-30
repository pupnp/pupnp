// genaSubscribe() put the new subscription in the list of the client before it
// scheduled the renewal. When the renewal could not be scheduled it deleted
// the subscription, but left it in the list, and the next NOTIFY or
// UpnpUnRegisterClient() used freed memory.
//
// The executable is linked with -Wl,--wrap=TimerThreadSchedule, so the call in
// gena_ctrlpt.c goes through __wrap_TimerThreadSchedule() below, which fails
// once, as it does when it is out of memory. A fake publisher grants the
// subscription.

#include "upnp.h"
#include "gtest/gtest.h"
#include <atomic>
#include <string>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

extern "C" {
#include "TimerThread.h"
#include "upnpapi.h"

int __real_TimerThreadSchedule(TimerThread *timer,
	time_t time,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id);
int __wrap_TimerThreadSchedule(TimerThread *timer,
	time_t time,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id);
}

namespace
{

std::atomic<bool> g_fail_schedule{false};

} // namespace

int __wrap_TimerThreadSchedule(TimerThread *timer,
	time_t time,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id)
{
	if (g_fail_schedule.exchange(false))
		return EOUTOFMEM;

	return __real_TimerThreadSchedule(timer, time, type, job, duration, id);
}

namespace
{

int client_callback(Upnp_EventType, void *, void *) { return 0; }

// Answers every request (SUBSCRIBE, UNSUBSCRIBE) with 200 and a SID.
class FakePublisher
{
public:
	~FakePublisher()
	{
		stop_ = true;
		if (thread_.joinable())
			thread_.join();
		if (fd_ >= 0)
			close(fd_);
	}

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

	const char *Url() const { return url_.c_str(); }

private:
	void Run()
	{
		static const char resp[] = "HTTP/1.1 200 OK\r\n"
					   "SID: uuid:subscribe-fail-test\r\n"
					   "TIMEOUT: Second-1800\r\n"
					   "Content-Length: 0\r\n"
					   "\r\n";
		while (!stop_) {
			pollfd pfd{fd_, POLLIN, 0};
			if (poll(&pfd, 1, 100) <= 0)
				continue;
			int c = accept(fd_, nullptr, nullptr);
			if (c < 0)
				continue;
			// Read up to the end of the request headers.
			std::string req;
			char buf[1024];
			while (req.find("\r\n\r\n") == std::string::npos) {
				ssize_t n = recv(c, buf, sizeof(buf), 0);
				if (n <= 0)
					break;
				req.append(buf, static_cast<size_t>(n));
			}
			send(c, resp, sizeof(resp) - 1, 0);
			close(c);
		}
	}

	int fd_{-1};
	std::string url_;
	std::atomic<bool> stop_{false};
	std::thread thread_;
};

// Number of subscriptions of the client, or -1 if the handle is not valid.
int CountSubscriptions(UpnpClient_Handle handle)
{
	struct Handle_Info *info = nullptr;
	int count = -1;

	HandleReadLock(__FILE__, __LINE__);
	if (GetHandleInfo(handle, &info) == HND_CLIENT) {
		count = 0;
		for (GenlibClientSubscription *s = info->ClientSubList; s;
			s = GenlibClientSubscription_get_Next(s))
			++count;
	}
	HandleUnlock(__FILE__, __LINE__);

	return count;
}

} // namespace

TEST(GenaSubscribeFailTestSuite, failed_subscription_is_not_in_the_list)
{
	if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";

	FakePublisher publisher;
	ASSERT_TRUE(publisher.Start());
	UpnpClient_Handle handle = -1;
	ASSERT_EQ(UpnpRegisterClient(client_callback, nullptr, &handle),
		UPNP_E_SUCCESS);

	int timeout = 1800;
	Upnp_SID sid;
	g_fail_schedule = true;
	EXPECT_NE(UpnpSubscribe(handle, publisher.Url(), &timeout, sid),
		UPNP_E_SUCCESS);
	ASSERT_FALSE(g_fail_schedule);
	ASSERT_EQ(CountSubscriptions(handle), 0);

	// The client can still subscribe, and unregister with a subscription.
	timeout = 1800;
	EXPECT_EQ(UpnpSubscribe(handle, publisher.Url(), &timeout, sid),
		UPNP_E_SUCCESS);
	EXPECT_EQ(CountSubscriptions(handle), 1);
	EXPECT_EQ(UpnpUnRegisterClient(handle), UPNP_E_SUCCESS);
	UpnpFinish();
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
