// process_request() did not check UpnpFileInfo_new(), so when it failed the
// web server dereferenced NULL while handling the request, and again in its
// error handler, taking the whole process down. It must answer 500 instead.
//
// The executable is linked with -Wl,--wrap=UpnpFileInfo_new, so the call in
// webserver.c goes through the wrapper below, which fails it once when armed.

#include "upnp.h"
#include "gtest/gtest.h"
#include <atomic>
#include <string>

extern "C" {
UpnpFileInfo *__real_UpnpFileInfo_new(void);
UpnpFileInfo *__wrap_UpnpFileInfo_new(void);
}

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{

/* The request is handled on a miniserver thread. */
std::atomic<bool> g_fail{false};

} // namespace

UpnpFileInfo *__wrap_UpnpFileInfo_new(void)
{
	if (g_fail.exchange(false))
		return nullptr;

	return __real_UpnpFileInfo_new();
}

namespace
{

/* Sends a GET to the web server and returns what it answers. The Host header
 * must name the server, or the request is dropped before it is handled. */
std::string Get(const char *path)
{
	std::string response;
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return response;
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(UpnpGetServerPort());
	inet_pton(AF_INET, UpnpGetServerIpAddress(), &addr.sin_addr);
	if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) ==
		0) {
		std::string req = std::string("GET ") + path +
				  " HTTP/1.1\r\n"
				  "Host: " +
				  UpnpGetServerIpAddress() + ":" +
				  std::to_string(UpnpGetServerPort()) +
				  "\r\n"
				  "Connection: close\r\n"
				  "\r\n";
		(void)write(fd, req.data(), req.size());
		char buf[1024];
		pollfd pfd{fd, POLLIN, 0};
		while (poll(&pfd, 1, 5000) > 0) {
			ssize_t n = read(fd, buf, sizeof(buf));
			if (n <= 0)
				break;
			response.append(buf, (size_t)n);
		}
	}
	close(fd);
	return response;
}

} // namespace

TEST(WebServerFileInfoOomTestSuite, failed_file_info_answers_500)
{
	if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
		GTEST_SKIP() << "UpnpInit2 failed (no network?)";
	ASSERT_EQ(UpnpSetWebServerRootDir("/tmp"), UPNP_E_SUCCESS);

	g_fail = true;
	std::string response = Get("/index.html");
	bool failed = !g_fail.exchange(false);
	UpnpFinish();

	ASSERT_TRUE(failed) << "UpnpFileInfo_new() was not called";
	EXPECT_EQ(response.rfind("HTTP/1.1 500 ", 0), 0u) << response;
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
