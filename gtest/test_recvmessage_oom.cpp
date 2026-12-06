// regression: PR #710
// http_RecvMessage() allocated its read buffer before it initialized the
// parser it was handed, so a failed malloc() returned UPNP_E_OUTOF_MEMORY
// with that parser untouched. Its callers keep the parser on their stack and
// call httpmsg_destroy() on it when the call fails: handle_request() in
// miniserver.c and notify_send_and_recv() in gena_device.c, which then freed
// pointers read from uninitialized memory.
//
// The executable is linked with -Wl,--wrap=malloc, so the malloc() calls in
// libupnp go through __wrap_malloc() below, which fails the 1024 byte read
// buffer once. The parser is filled with garbage first, as an uninitialized
// stack parser would be, and must come back initialized.

#include "upnp.h"
#include "gtest/gtest.h"
#include <cstddef>
#include <cstring>

extern "C" {
#include "httpparser.h"
#include "httpreadwrite.h"
#include "sock.h"
#include "statcodes.h"

void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size);
}

namespace
{

/* Size of the read buffer http_RecvMessage() allocates first. */
constexpr size_t kReadBufferSize = 1024;

bool fail_read_buffer = false;

} // namespace

void *__wrap_malloc(size_t size)
{
	if (fail_read_buffer && size == kReadBufferSize) {
		fail_read_buffer = false;
		return nullptr;
	}

	return __real_malloc(size);
}

namespace
{

/* Calls http_RecvMessage() with a garbage parser and a failing read
 * buffer, and checks that the parser comes back initialized. */
void recv_with_failed_buffer(http_method_t request_method)
{
	SOCKINFO info;
	http_parser_t parser;
	int timeout = 1;
	int http_error_code = 0;

	memset(&info, 0, sizeof info);
	memset(&parser, 0xA5, sizeof parser);
	fail_read_buffer = true;
	int ret = http_RecvMessage(
		&info, &parser, request_method, &timeout, &http_error_code);
	bool buffer_failed = !fail_read_buffer;
	fail_read_buffer = false;

	ASSERT_TRUE(buffer_failed);
	EXPECT_EQ(ret, UPNP_E_OUTOF_MEMORY);
	ASSERT_EQ(parser.msg.initialized, 1);
	EXPECT_EQ(parser.msg.msg.buf, nullptr);
	EXPECT_EQ(parser.msg.status_msg.buf, nullptr);
	EXPECT_EQ(parser.msg.url_buf, nullptr);
	/* What the callers do on error; only safe on an initialized parser. */
	httpmsg_destroy(&parser.msg);
}

} // namespace

TEST(HttpRecvMessageOomTestSuite, request_parser_initialized_on_oom)
{
	recv_with_failed_buffer((http_method_t)HTTPMETHOD_UNKNOWN);
}

TEST(HttpRecvMessageOomTestSuite, response_parser_initialized_on_oom)
{
	recv_with_failed_buffer(HTTPMETHOD_NOTIFY);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
