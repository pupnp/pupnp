// regression: GHSA-74cf-x2mr-g9vm
// UpnpGetServiceVarStatusAsync() must not leak the value of the state
// variable.
//
// UpnpThreadDistribution() got the value from SoapGetServiceVarStatus() in a
// newly allocated string and passed it to
// UpnpStateVarComplete_set_CurrentVal(), which stores a copy. The string itself
// was never freed, so every call leaked the value sent by the device, whose
// size the device chooses.
//
// A fake control URL answers QueryStateVariable with a large value. The test
// compares the heap in use before and after a number of calls; under
// LeakSanitizer the lost strings are also reported.
//
// Based on the test in the report by Travis Baldwin (w116tjb).

#include "UpnpStateVarComplete.h"
#include "upnp.h"
#include "gtest/gtest.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#if defined(__has_feature)
	#if __has_feature(address_sanitizer)
		#define TEST_HAVE_ASAN 1
	#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
	#define TEST_HAVE_ASAN 1
#endif

#if defined(TEST_HAVE_ASAN)
// Declared here: <sanitizer/allocator_interface.h> ships with clang only, but
// the GCC and clang ASan runtimes both export the function.
extern "C" size_t __sanitizer_get_current_allocated_bytes(void);
#elif defined(__APPLE__)
	#include <malloc/malloc.h>
#elif defined(__GLIBC__)
	#include <malloc.h>
#endif

namespace
{

constexpr size_t kValueSize = 20000;
constexpr int kCalls = 20;

// Bytes of heap in use, or 0 if the platform has no way to tell.
size_t HeapInUse()
{
#if defined(TEST_HAVE_ASAN)
	return __sanitizer_get_current_allocated_bytes();
#elif defined(__APPLE__)
	malloc_statistics_t st;
	malloc_zone_statistics(nullptr, &st);
	return st.size_in_use;
#elif defined(__GLIBC__) && \
	(__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
	return mallinfo2().uordblks;
#else
	return 0;
#endif
}

// Answers every request with a QueryStateVariable response carrying a value
// of kValueSize bytes.
class FakeDevice
{
public:
	~FakeDevice() { Stop(); }

	bool Start()
	{
		sockaddr_in addr{};
		socklen_t len = sizeof(addr);
		std::string body =
			"<?xml version=\"1.0\"?>"
			"<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/"
			"soap/envelope/\"><s:Body>"
			"<u:QueryStateVariableResponse xmlns:u=\"urn:schemas-"
			"upnp-org:control-1-0\"><return>" +
			std::string(kValueSize, 'A') +
			"</return></u:QueryStateVariableResponse>"
			"</s:Body></s:Envelope>";

		resp_ = "HTTP/1.1 200 OK\r\n"
			"Content-Type: text/xml; charset=\"utf-8\"\r\n"
			"Content-Length: " +
			std::to_string(body.size()) + "\r\n\r\n" + body;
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
		       std::to_string(ntohs(addr.sin_port)) + "/control";
		thread_ = std::thread(&FakeDevice::Run, this);
		return true;
	}

	void Stop()
	{
		stop_ = true;
		if (thread_.joinable())
			thread_.join();
		if (fd_ >= 0)
			close(fd_);
		fd_ = -1;
	}

	const char *Url() const { return url_.c_str(); }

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
			// Read up to the end of the SOAP body.
			std::string req;
			char buf[1024];
			while (req.find("Envelope>") == std::string::npos) {
				ssize_t n = recv(c, buf, sizeof(buf), 0);
				if (n <= 0)
					break;
				req.append(buf, static_cast<size_t>(n));
			}
			send(c, resp_.data(), resp_.size(), 0);
			close(c);
		}
	}

	int fd_{-1};
	std::string url_;
	std::string resp_;
	std::atomic<bool> stop_{false};
	std::thread thread_;
};

std::mutex g_m;
std::condition_variable g_cv;
int g_calls{0};
size_t g_value_len{0};

int client_callback(Upnp_EventType type, void *event, void *)
{
	if (type != UPNP_CONTROL_GET_VAR_COMPLETE)
		return 0;
	const char *val = UpnpStateVarComplete_get_CurrentVal(
		static_cast<const UpnpStateVarComplete *>(event));
	std::lock_guard<std::mutex> lk(g_m);
	g_value_len = val ? strlen(val) : 0;
	++g_calls;
	g_cv.notify_all();
	return 0;
}

// Makes one asynchronous call and waits for its completion callback.
bool GetVarAsync(UpnpClient_Handle handle, const char *url)
{
	int calls;
	{
		std::lock_guard<std::mutex> lk(g_m);
		calls = g_calls;
	}
	if (UpnpGetServiceVarStatusAsync(
		    handle, url, "Status", client_callback, nullptr) !=
		UPNP_E_SUCCESS)
		return false;
	std::unique_lock<std::mutex> lk(g_m);
	return g_cv.wait_for(lk, std::chrono::seconds(10), [calls] {
		return g_calls > calls;
	});
}

} // namespace

TEST(CtrlptGetVarAsync, does_not_leak_the_value)
{
	if (HeapInUse() == 0)
		GTEST_SKIP() << "no heap statistics on this platform";
	if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";

	FakeDevice device;
	ASSERT_TRUE(device.Start());
	UpnpClient_Handle handle = -1;
	ASSERT_EQ(UpnpRegisterClient(client_callback, nullptr, &handle),
		UPNP_E_SUCCESS);

	// The first call allocates state that stays.
	ASSERT_TRUE(GetVarAsync(handle, device.Url()));
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	size_t before = HeapInUse();
	for (int i = 0; i < kCalls; ++i)
		ASSERT_TRUE(GetVarAsync(handle, device.Url()));
	// Let the jobs finish after their callback.
	std::this_thread::sleep_for(std::chrono::milliseconds(300));
	size_t after = HeapInUse();

	{
		std::lock_guard<std::mutex> lk(g_m);
		EXPECT_EQ(g_value_len, kValueSize);
	}
	long growth = static_cast<long>(after) - static_cast<long>(before);
	EXPECT_LT(growth, static_cast<long>(kCalls * kValueSize / 2))
		<< "heap grew by " << growth << " bytes in " << kCalls
		<< " calls";

	UpnpUnRegisterClient(handle);
	UpnpFinish();
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
