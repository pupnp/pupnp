// regression: issue #394
// http_RecvMessage() buffers the entire request body before checking
// g_maxContentLength, so a large POST body exhausts RAM before the 413
// rejection fires.
//
// Root cause: the Content-Length check in http_RecvMessage() only runs after
// parser_append() returns PARSE_SUCCESS (body fully buffered). But
// parser->content_length is populated from the Content-Length header as soon
// as entity parsing begins — well before the full body is received.
//
// Fix: add an early check in the PARSE_INCOMPLETE branch of http_RecvMessage()
// so that an oversized Content-Length is rejected immediately after the headers
// are parsed, without buffering any body bytes.

#include "upnp.h"
#include "gtest/gtest.h"
#include <climits>
#include <cstddef>
#include <cstring>
#include <string>
#include <thread>

extern "C" {
#include "httpparser.h"
#include "httpreadwrite.h"
#include "sock.h"
#include "statcodes.h"
#include "upnpapi.h"
}

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

// SOAP POST request advertising a 2 MB body — no body bytes follow.
static const char k_soap_hdr_2mb[] =
	"POST /upnp/control/service HTTP/1.1\r\n"
	"HOST: 192.168.1.1:49152\r\n"
	"Content-Type: text/xml; charset=\"utf-8\"\r\n"
	"Content-Length: 2097152\r\n"
	"SOAPAction: \"urn:schemas-upnp-org:service:AVTransport:1#Play\"\r\n"
	"\r\n";

class Issue394TestSuite : public ::testing::Test
{
protected:
	int sv[2]{-1, -1};
	size_t saved_limit_{};

	void SetUp() override
	{
		saved_limit_ = g_maxContentLength;
		g_maxContentLength = 1024; /* 1 KB limit */
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		g_maxContentLength = saved_limit_;
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}
};

// regression: issue #394
// When Content-Length exceeds g_maxContentLength the library must reject the
// request as soon as the header is parsed — without reading the body.
// The write end is closed immediately after the headers so that any attempt
// to buffer the body would hit EOF instead of blocking, making the
// distinction between "rejected early" and "waited for body then rejected"
// observable via the returned error code.
TEST_F(Issue394TestSuite, RejectsOversizedBodyBeforeBuffering)
{
	write(sv[1], k_soap_hdr_2mb, sizeof(k_soap_hdr_2mb) - 1);
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_ENTITY_TOO_LARGE);
}

// A body exactly at the limit must be accepted.
TEST_F(Issue394TestSuite, AcceptsBodyAtExactLimit)
{
	static const char hdr[] = "POST /upnp/control HTTP/1.1\r\n"
				  "HOST: 127.0.0.1:49152\r\n"
				  "Content-Type: text/xml\r\n"
				  "Content-Length: 1024\r\n"
				  "SOAPAction: \"urn:test#Action\"\r\n"
				  "\r\n";
	char body[1024];
	memset(body, 'X', sizeof(body));

	write(sv[1], hdr, sizeof(hdr) - 1);
	write(sv[1], body, sizeof(body));
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// regression: GHSA-gcj7-j9f7-q84c
// Transfer-Encoding: chunked bypasses g_maxContentLength: content_length is
// never set for chunked transfers, so the existing limit checks are skipped
// while the decoded entity accumulates past the configured maximum.
class GhsaGcj7TestSuite : public ::testing::Test
{
protected:
	int sv[2]{-1, -1};
	size_t saved_limit_{};

	void SetUp() override
	{
		saved_limit_ = g_maxContentLength;
		g_maxContentLength = 1024; /* 1 KB limit */
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		g_maxContentLength = saved_limit_;
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}
};

// A chunked response body larger than g_maxContentLength must be rejected.
TEST_F(GhsaGcj7TestSuite, ChunkedBodyExceedingLimitIsRejected)
{
	static const char hdr[] = "HTTP/1.1 200 OK\r\n"
				  "Transfer-Encoding: chunked\r\n"
				  "\r\n";

	char chunk_data[2048];
	memset(chunk_data, 'X', sizeof(chunk_data));

	write(sv[1], hdr, sizeof(hdr) - 1);
	write(sv[1], "800\r\n", 5); /* 0x800 = 2048 bytes */
	write(sv[1], chunk_data, sizeof(chunk_data));
	write(sv[1], "\r\n", 2);
	write(sv[1], "0\r\n\r\n", 5); /* terminator */
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_ENTITY_TOO_LARGE);
}

// A chunked response body exactly at the limit must be accepted.
TEST_F(GhsaGcj7TestSuite, ChunkedBodyAtExactLimitIsAccepted)
{
	static const char hdr[] = "HTTP/1.1 200 OK\r\n"
				  "Transfer-Encoding: chunked\r\n"
				  "\r\n";

	char chunk_data[1024];
	memset(chunk_data, 'X', sizeof(chunk_data));

	write(sv[1], hdr, sizeof(hdr) - 1);
	write(sv[1], "400\r\n", 5); /* 0x400 = 1024 bytes */
	write(sv[1], chunk_data, sizeof(chunk_data));
	write(sv[1], "\r\n", 2);
	write(sv[1], "0\r\n\r\n", 5); /* terminator */
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// regression: GHSA-g6c2-x4r9-352g
// raw_to_int() casts strtol() (long, 64-bit on LP64) to int (32-bit),
// silently truncating Content-Length values above INT_MAX.
// Content-Length: 4294967301 (2^32+5) is stored as content_length=5,
// causing the parser to accept a 5-byte body as if the declared length
// were valid.
class GhsaG6c2TestSuite : public ::testing::Test
{
protected:
	int sv[2]{-1, -1};
	size_t saved_limit_{};

	void SetUp() override
	{
		saved_limit_ = g_maxContentLength;
		g_maxContentLength = 1024; /* 1 KB limit */
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		g_maxContentLength = saved_limit_;
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}
};

// Content-Length: 4294967301 (2^32+5) must be rejected, not silently
// truncated to 5 and accepted with a 5-byte body.
TEST_F(GhsaG6c2TestSuite, TruncatedContentLengthIsRejected)
{
	/* 4294967301 = 2^32 + 5; (int) cast truncates to 5 */
	static const char hdr[] = "NOTIFY /upnp/event HTTP/1.1\r\n"
				  "Host: 127.0.0.1:49152\r\n"
				  "Content-Length: 4294967301\r\n"
				  "\r\n";

	write(sv[1], hdr, sizeof(hdr) - 1);
	write(sv[1], "HELLO", 5);
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_ENTITY_TOO_LARGE);
}

// A request with a legitimate small Content-Length must still be accepted.
TEST_F(GhsaG6c2TestSuite, ValidSmallContentLengthIsAccepted)
{
	static const char hdr[] = "NOTIFY /upnp/event HTTP/1.1\r\n"
				  "Host: 127.0.0.1:49152\r\n"
				  "Content-Length: 5\r\n"
				  "\r\n";

	write(sv[1], hdr, sizeof(hdr) - 1);
	write(sv[1], "HELLO", 5);
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// regression: GHSA-hg5x-73vf-vfm2
// Two related bugs in chunked Transfer-Encoding parsing:
//
// 1. A hex chunk-size token is parsed by match_int() into a 64-bit `long`
//    (via strtol) but only checked for `num < 0`, then narrowed to `int`
//    with `*value = (int)num;` — silently wrapping values above INT_MAX
//    instead of rejecting them. Worse, the call site
//    (parser_parse_chunky_entity, "%x%L%c") passes `&parser->chunk_size`,
//    which is `size_t`, into a vararg slot read back as `int *`
//    (httpparser.c's match(), case 'x'/'d') — a type-confused write that
//    only ever touches the low 4 bytes of the 8-byte field. A declared
//    chunk size of "100000000" (2^32) wraps to 0 and is misread as the
//    chunked-entity terminator, letting an attacker-declared multi-
//    gigabyte chunk be silently accepted as an empty, already-complete
//    entity.
//
// 2. Even with a syntactically valid (in-range) chunk size, the declared
//    size is never compared against g_maxContentLength before the parser
//    buffers the chunk's bytes: parser->msg.entity.length is only
//    incremented in parser_parse_chunky_body() once the *entire* declared
//    chunk has already been received into parser->msg.msg (see
//    httpparser.c:1693), so the existing g_maxContentLength check in
//    http_RecvMessage() (which reads entity.length) never fires while a
//    single oversized chunk is still streaming in.
class GhsaHg5xTestSuite : public ::testing::Test
{
protected:
	int sv[2]{-1, -1};
	size_t saved_limit_{};

	void SetUp() override
	{
		saved_limit_ = g_maxContentLength;
		g_maxContentLength = 1024; /* 1 KB limit */
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		g_maxContentLength = saved_limit_;
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}
};

// A chunk-size line declaring 2^32 ("100000000") must not be silently
// truncated to 0 and treated as an already-complete, empty entity.
TEST_F(GhsaHg5xTestSuite, OverflowingChunkSizeIsRejected)
{
	static const char hdr[] = "HTTP/1.1 200 OK\r\n"
				  "Transfer-Encoding: chunked\r\n"
				  "\r\n";

	write(sv[1], hdr, sizeof(hdr) - 1);
	/* 0x100000000 = 2^32; (int) truncation wraps this to 0, which is
	 * the chunked-entity terminator, followed by an empty trailer
	 * header block. */
	write(sv[1], "100000000\r\n", 11);
	write(sv[1], "\r\n", 2);
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_NE(ret, UPNP_E_SUCCESS);
}

// A single declared chunk larger than g_maxContentLength must be rejected
// as soon as its buffered bytes exceed the limit, without waiting for the
// full declared chunk size to be received.
TEST_F(GhsaHg5xTestSuite, OversizedSingleChunkIsRejectedBeforeBuffering)
{
	static const char hdr[] = "HTTP/1.1 200 OK\r\n"
				  "Transfer-Encoding: chunked\r\n"
				  "\r\n";

	char chunk_data[2048];
	memset(chunk_data, 'X', sizeof(chunk_data));

	write(sv[1], hdr, sizeof(hdr) - 1);
	/* Declare an 8 KB chunk (0x2000), but only ever send 2 KB of it —
	 * more than g_maxContentLength (1 KB), but less than the declared
	 * chunk size, so the chunk never completes and entity.length is
	 * never updated. */
	write(sv[1], "2000\r\n", 6);
	write(sv[1], chunk_data, sizeof(chunk_data));
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_ENTITY_TOO_LARGE);
}

// A chunk size within range and under the limit must still be accepted.
TEST_F(GhsaHg5xTestSuite, ValidChunkSizeIsAccepted)
{
	static const char hdr[] = "HTTP/1.1 200 OK\r\n"
				  "Transfer-Encoding: chunked\r\n"
				  "\r\n";

	char chunk_data[512];
	memset(chunk_data, 'X', sizeof(chunk_data));

	write(sv[1], hdr, sizeof(hdr) - 1);
	write(sv[1], "200\r\n", 5); /* 0x200 = 512 bytes */
	write(sv[1], chunk_data, sizeof(chunk_data));
	write(sv[1], "\r\n", 2);
	write(sv[1], "0\r\n\r\n", 5); /* terminator */
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// regression: GHSA-f86h-hm8r-cqxr
// The HTTP header block was accepted with no size limit at all:
// g_maxContentLength constrains only the entity, so a single unauthenticated
// request could carry an unbounded number of headers, or one unbounded header
// value, and drive memory and CPU exhaustion before any handler ran. Header
// insertion also scans the existing list for a duplicate name, so cost was
// quadratic in header count.
//
// Fixed by bounding the header block in parser_append(), gated on the parser
// still reading the request/response line or the header fields.
class GhsaF86hTestSuite : public ::testing::Test
{
protected:
	int sv[2]{-1, -1};
	size_t saved_header_limit_{};
	size_t saved_content_limit_{};

	void SetUp() override
	{
		saved_header_limit_ = g_maxHeaderSize;
		saved_content_limit_ = g_maxContentLength;
		g_maxHeaderSize = 1024; /* 1 KB header block */
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		g_maxHeaderSize = saved_header_limit_;
		g_maxContentLength = saved_content_limit_;
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}
};

// Many small headers whose combined size exceeds the limit must be rejected.
// Before the fix this was accepted, and the per-header duplicate scan made the
// cost quadratic in the number of headers.
TEST_F(GhsaF86hTestSuite, RejectsHeaderBlockExceedingLimitByCount)
{
	std::string req = "GET /desc.xml HTTP/1.1\r\n"
			  "HOST: 127.0.0.1:49152\r\n";
	/* ~14 bytes each, comfortably past the 1 KB limit */
	for (int i = 0; i < 200; i++)
		req += "X-Pad-" + std::to_string(i) + ": v\r\n";
	req += "\r\n";
	ASSERT_GT(req.size(), g_maxHeaderSize);

	write(sv[1], req.data(), req.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_HEADER_FIELDS_TOO_LARGE);
}

// A single header line longer than the limit must be rejected while it is
// still arriving. This is the case a per-header counter inside the
// parser_parse_headers() loop cannot catch: until the line terminates, match()
// returns PARSE_INCOMPLETE and the loop body never runs, so the limit has to be
// enforced in parser_append(). The terminating CRLF is deliberately never
// sent — rejection must happen on size alone, not at end of message.
TEST_F(GhsaF86hTestSuite, RejectsSingleOversizedHeaderLine)
{
	std::string req = "GET /desc.xml HTTP/1.1\r\n"
			  "HOST: 127.0.0.1:49152\r\n"
			  "X-Big: ";
	req.append(4096, 'A'); /* no CRLF, no end of headers */

	write(sv[1], req.data(), req.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_HEADER_FIELDS_TOO_LARGE);
}

// The same parser handles responses, so a control point talking to a malicious
// server must be protected too.
TEST_F(GhsaF86hTestSuite, RejectsOversizedHeaderBlockOnResponse)
{
	std::string resp = "HTTP/1.1 200 OK\r\n";
	for (int i = 0; i < 200; i++)
		resp += "X-Pad-" + std::to_string(i) + ": v\r\n";
	resp += "\r\n";
	ASSERT_GT(resp.size(), g_maxHeaderSize);

	write(sv[1], resp.data(), resp.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_HEADER_FIELDS_TOO_LARGE);
}

// A header block under the limit must still be accepted.
TEST_F(GhsaF86hTestSuite, AcceptsHeaderBlockUnderLimit)
{
	static const char req[] = "GET /desc.xml HTTP/1.1\r\n"
				  "HOST: 127.0.0.1:49152\r\n"
				  "USER-AGENT: test/1.0\r\n"
				  "\r\n";

	write(sv[1], req, sizeof(req) - 1);
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// A header block under the limit must be accepted even when the body arrives
// in the same read. The check runs on every append while the headers are still
// incomplete, so it must not count entity bytes read past the end of the
// header block. Here the 1400-byte header block is not complete after the
// first 1 KB read; the second read (2 KB) brings in the rest of the headers
// plus body, taking the buffer well past the 1500-byte limit.
TEST_F(GhsaF86hTestSuite, AcceptsHeaderBlockUnderLimitFollowedByBody)
{
	g_maxHeaderSize = 1500;
	g_maxContentLength = 65536;

	std::string req = "POST /control HTTP/1.1\r\n"
			  "HOST: 127.0.0.1:49152\r\n"
			  "CONTENT-LENGTH: 2000\r\n"
			  "X-Pad: ";
	req.append(1400 - req.size() - 4, 'A');
	req += "\r\n\r\n";
	ASSERT_EQ(req.size(), 1400u);
	req.append(2000, 'B');

	write(sv[1], req.data(), req.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
	EXPECT_NE(http_err, HTTP_REQ_HEADER_FIELDS_TOO_LARGE);
}

// The default limit must be generous enough for real UPnP traffic: a SUBSCRIBE
// with a long multi-URL CALLBACK header is the worst realistic case.
TEST_F(GhsaF86hTestSuite, AcceptsTypicalUpnpRequestAtDefaultLimit)
{
	g_maxHeaderSize = DEFAULT_MAX_HEADER_SIZE;

	std::string req = "SUBSCRIBE /upnp/event/service HTTP/1.1\r\n"
			  "HOST: 192.168.1.1:49152\r\n"
			  "USER-AGENT: OS/1.0 UPnP/2.0 product/1.0\r\n"
			  "CALLBACK: ";
	for (int i = 0; i < 20; i++)
		req += "<http://192.168.1.100:8080/event/callback/" +
		       std::to_string(i) + "> ";
	req += "\r\n"
	       "NT: upnp:event\r\n"
	       "TIMEOUT: Second-1800\r\n"
	       "\r\n";
	ASSERT_LT(req.size(), g_maxHeaderSize);

	write(sv[1], req.data(), req.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// The header limit must not leak into the entity. A chunked body larger than
// g_maxHeaderSize is entity data, not header data, and is governed by
// g_maxContentLength — the check is gated on parser position precisely so that
// chunked trailer headers, parsed at POS_ENTITY, are not caught by it.
TEST_F(GhsaF86hTestSuite, DoesNotApplyHeaderLimitToEntity)
{
	g_maxContentLength = 65536; /* well above the body below */

	static const char hdr[] = "HTTP/1.1 200 OK\r\n"
				  "Transfer-Encoding: chunked\r\n"
				  "\r\n";
	char chunk_data[4096]; /* 4x the 1 KB header limit */
	memset(chunk_data, 'X', sizeof(chunk_data));

	write(sv[1], hdr, sizeof(hdr) - 1);
	write(sv[1], "1000\r\n", 6); /* 0x1000 = 4096 bytes */
	write(sv[1], chunk_data, sizeof(chunk_data));
	write(sv[1], "\r\n", 2);
	write(sv[1], "0\r\n\r\n", 5); /* terminator */
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// Setting the limit to 0 disables the check, matching UpnpSetMaxContentLength.
TEST_F(GhsaF86hTestSuite, ZeroLimitDisablesTheCheck)
{
	g_maxHeaderSize = 0;

	std::string req = "GET /desc.xml HTTP/1.1\r\n"
			  "HOST: 127.0.0.1:49152\r\n";
	for (int i = 0; i < 200; i++)
		req += "X-Pad-" + std::to_string(i) + ": v\r\n";
	req += "\r\n";

	write(sv[1], req.data(), req.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
}

// 431 must render a reason phrase: the 4xx table previously stopped at 417,
// so reaching index 31 required extending it.
TEST_F(GhsaF86hTestSuite, StatusCode431HasReasonPhrase)
{
	const char *text = http_get_code_text(HTTP_REQ_HEADER_FIELDS_TOO_LARGE);

	ASSERT_NE(text, nullptr);
	EXPECT_STREQ(text, "Request Header Fields Too Large");
}

// regression: GHSA-q4rx-xfwj-m2gp
// The streaming HTTP GET client (UpnpOpenHttpGet() and friends) reads the
// response line and headers in ReadResponseLineAndHeaders(), which appended to
// the message buffer directly instead of going through parser_append(), so the
// GHSA-f86h header-block limit never applied. A malicious server streaming
// header lines without the terminating blank line grew the client's memory
// without bound, and the timeout never fired while data kept arriving.
//
// The server writes the whole oversized response and keeps the connection
// open. The fixed client stops reading once the limit is exceeded, leaving the
// rest unread in its socket; the unfixed client drains everything and then
// times out.
class GhsaQ4rxTestSuite : public ::testing::Test
{
protected:
	int listen_fd_{-1};
	int server_fd_{-1};
	void *handle_{};
	size_t saved_header_limit_{};

	void SetUp() override
	{
		saved_header_limit_ = g_maxHeaderSize;
		g_maxHeaderSize = 1024; /* 1 KB header block */

		listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
		ASSERT_GE(listen_fd_, 0);
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		ASSERT_EQ(bind(listen_fd_,
				  reinterpret_cast<sockaddr *>(&addr),
				  sizeof(addr)),
			0);
		ASSERT_EQ(listen(listen_fd_, 1), 0);
		socklen_t len = sizeof(addr);
		ASSERT_EQ(getsockname(listen_fd_,
				  reinterpret_cast<sockaddr *>(&addr),
				  &len),
			0);

		std::string url = "http://127.0.0.1:" +
				  std::to_string(ntohs(addr.sin_port)) + "/x";
		ASSERT_EQ(http_OpenHttpConnection(url.c_str(), &handle_, 5),
			UPNP_E_SUCCESS);
		server_fd_ = accept(listen_fd_, nullptr, nullptr);
		ASSERT_GE(server_fd_, 0);
		/* Sends the GET and initializes the response parser. */
		ASSERT_EQ(http_MakeHttpRequest(UPNP_HTTPMETHOD_GET,
				  url.c_str(),
				  handle_,
				  nullptr,
				  nullptr,
				  0,
				  5),
			UPNP_E_SUCCESS);
	}

	void TearDown() override
	{
		g_maxHeaderSize = saved_header_limit_;
		if (handle_)
			http_CloseHttpConnection(handle_);
		if (server_fd_ >= 0)
			close(server_fd_);
		if (listen_fd_ >= 0)
			close(listen_fd_);
	}

	// The connection handle is private to httpreadwrite.c, but its first
	// member is the SOCKINFO, so the handle pointer converts to it.
	int ClientSocket() const
	{
		return static_cast<SOCKINFO *>(handle_)->socket;
	}

	int Unread() const
	{
		int n = 0;
		ioctl(ClientSocket(), FIONREAD, &n);
		return n;
	}

	// Send the response and wait until all of it sits in the client's
	// receive buffer, so the unread count afterwards is exact.
	void Send(const std::string &resp)
	{
		ASSERT_EQ(write(server_fd_, resp.data(), resp.size()),
			(ssize_t)resp.size());
		for (int i = 0; i < 500 && Unread() < (int)resp.size(); i++)
			usleep(1000);
		ASSERT_EQ(Unread(), (int)resp.size());
	}
};

// Endless header lines after a valid status line must be rejected once the
// header block exceeds the limit (second read loop).
TEST_F(GhsaQ4rxTestSuite, RejectsOversizedResponseHeaderBlock)
{
	std::string resp = "HTTP/1.1 200 OK\r\n";
	while (resp.size() < 16 * 1024)
		resp += "A: b\r\n"; /* never terminated by a blank line */
	Send(resp);

	int ret = http_GetHttpResponse(
		handle_, nullptr, nullptr, nullptr, nullptr, 1);

	EXPECT_EQ(ret, UPNP_E_BAD_RESPONSE);
	EXPECT_GT(Unread(), 0);
}

// A status line that never ends must be rejected once it exceeds the limit
// (first read loop).
TEST_F(GhsaQ4rxTestSuite, RejectsOversizedResponseLine)
{
	std::string resp = "HTTP/1.1 200 ";
	resp.append(16 * 1024, 'A'); /* no CRLF */
	Send(resp);

	int ret = http_GetHttpResponse(
		handle_, nullptr, nullptr, nullptr, nullptr, 1);

	EXPECT_EQ(ret, UPNP_E_BAD_RESPONSE);
	EXPECT_GT(Unread(), 0);
}

// A normal response under the limit must still be accepted.
TEST_F(GhsaQ4rxTestSuite, AcceptsResponseUnderLimit)
{
	Send("HTTP/1.1 200 OK\r\n"
	     "Content-Type: text/xml\r\n"
	     "Content-Length: 0\r\n"
	     "\r\n");

	int status = 0;
	int ret = http_GetHttpResponse(
		handle_, nullptr, nullptr, nullptr, &status, 1);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
	EXPECT_EQ(status, HTTP_OK);
}

// http_OpenHttpGetEx() freed its connection handle on a bad response without
// closing the socket or destroying the response buffer, leaking a file
// descriptor on every failed call. The server here sends a malformed status
// line and then waits for the client to close its end; before the fix the
// client socket stayed open and the wait timed out.
TEST(OpenHttpGetExTestSuite, ClosesSocketOnBadResponse)
{
	int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
	ASSERT_GE(listen_fd, 0);
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	ASSERT_EQ(bind(listen_fd,
			  reinterpret_cast<sockaddr *>(&addr),
			  sizeof(addr)),
		0);
	ASSERT_EQ(listen(listen_fd, 1), 0);
	socklen_t len = sizeof(addr);
	ASSERT_EQ(getsockname(
			  listen_fd, reinterpret_cast<sockaddr *>(&addr), &len),
		0);

	bool peer_closed = false;
	std::thread server([listen_fd, &peer_closed] {
		int fd = accept(listen_fd, nullptr, nullptr);
		if (fd < 0)
			return;
		char buf[1024];
		(void)read(fd, buf, sizeof(buf)); /* the GET request */
		static const char resp[] = "garbage\r\n\r\n";
		(void)write(fd, resp, sizeof(resp) - 1);
		/* Wait for EOF: the client must close its socket. */
		pollfd pfd{fd, POLLIN, 0};
		while (poll(&pfd, 1, 2000) > 0) {
			if (read(fd, buf, sizeof(buf)) <= 0) {
				peer_closed = true;
				break;
			}
		}
		close(fd);
	});

	std::string url =
		"http://127.0.0.1:" + std::to_string(ntohs(addr.sin_port)) +
		"/x";
	void *handle = nullptr;
	char *content_type = nullptr;
	int content_length = 0;
	int status = 0;
	int ret = http_OpenHttpGetEx(url.c_str(),
		&handle,
		&content_type,
		&content_length,
		&status,
		0,
		0,
		5);
	server.join();
	close(listen_fd);

	EXPECT_EQ(ret, UPNP_E_BAD_RESPONSE);
	EXPECT_EQ(handle, nullptr);
	EXPECT_TRUE(peer_closed);
}

// A Content-Length that is not a number was stored as content_length
// 4294967295 (raw_to_int() returns -1 for it) instead of failing the message.
// A request got 413 from the g_maxContentLength check, or waited for 4 GB
// without it, and a response reached the application of the streaming API
// with a content length of -1. RFC 9112 6.3 makes an invalid Content-Length
// an unrecoverable error: the request now fails with 400 and the response
// with UPNP_E_BAD_RESPONSE. A value of digits only that is too large keeps
// its 413 (see GhsaG6c2TestSuite).
class InvalidContentLengthTestSuite
    : public ::testing::TestWithParam<const char *>
{
protected:
	int sv[2]{-1, -1};

	void SetUp() override
	{
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}
};

TEST_P(InvalidContentLengthTestSuite, RequestIsRejectedWithBadRequest)
{
	std::string msg = "NOTIFY /upnp/event HTTP/1.1\r\n"
			  "Host: 127.0.0.1:49152\r\n"
			  "Content-Length: " +
			  std::string(GetParam()) +
			  "\r\n"
			  "\r\n"
			  "HELLO";

	ASSERT_EQ(write(sv[1], msg.data(), msg.size()),
		static_cast<ssize_t>(msg.size()));
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_BAD_HTTPMSG);
	EXPECT_EQ(http_err, HTTP_BAD_REQUEST);
}

TEST_P(InvalidContentLengthTestSuite, StreamingResponseIsRejected)
{
	int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
	ASSERT_GE(listen_fd, 0);
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	ASSERT_EQ(bind(listen_fd,
			  reinterpret_cast<sockaddr *>(&addr),
			  sizeof(addr)),
		0);
	ASSERT_EQ(listen(listen_fd, 1), 0);
	socklen_t len = sizeof(addr);
	ASSERT_EQ(getsockname(
			  listen_fd, reinterpret_cast<sockaddr *>(&addr), &len),
		0);

	std::string resp = "HTTP/1.1 200 OK\r\n"
			   "Content-Type: text/plain\r\n"
			   "Content-Length: " +
			   std::string(GetParam()) +
			   "\r\n"
			   "\r\n"
			   "HELLO";
	std::thread server([listen_fd, &resp] {
		int fd = accept(listen_fd, nullptr, nullptr);
		if (fd < 0)
			return;
		char buf[1024];
		(void)read(fd, buf, sizeof(buf)); /* the GET request */
		(void)write(fd, resp.data(), resp.size());
		/* Wait for the client to close its socket. */
		pollfd pfd{fd, POLLIN, 0};
		while (poll(&pfd, 1, 2000) > 0) {
			if (read(fd, buf, sizeof(buf)) <= 0)
				break;
		}
		close(fd);
	});

	std::string url =
		"http://127.0.0.1:" + std::to_string(ntohs(addr.sin_port)) +
		"/x";
	void *handle = nullptr;
	char *content_type = nullptr;
	int content_length = 0;
	int status = 0;
	int ret = http_OpenHttpGetEx(url.c_str(),
		&handle,
		&content_type,
		&content_length,
		&status,
		0,
		0,
		5);
	if (handle)
		http_CloseHttpConnection(handle);
	server.join();
	close(listen_fd);

	EXPECT_EQ(ret, UPNP_E_BAD_RESPONSE)
		<< "content length reported: " << content_length;
	EXPECT_EQ(handle, nullptr);
}

INSTANTIATE_TEST_SUITE_P(Values,
	InvalidContentLengthTestSuite,
	::testing::Values("abc", "", "-1", "5x", "+5", "-0", "\v5"));

// content_length was an unsigned int filled from an int, so a length above
// INT_MAX became 4294967295: UpnpHttpGetProgress() reported that as the total,
// and a complete download of 2 GiB or more ended in UPNP_E_BAD_HTTPMSG. The
// limit of UpnpSetMaxContentLength() is a size_t but was compared as an
// unsigned int, so a limit of 4 GiB refused every body.
class LargeContentLengthTestSuite : public ::testing::Test
{
protected:
	size_t saved_limit_{};
	int sv[2]{-1, -1};

	void SetUp() override
	{
		if (sizeof(size_t) <= sizeof(unsigned int))
			GTEST_SKIP() << "size_t is not larger than int";
		saved_limit_ = g_maxContentLength;
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		if (sv[0] < 0)
			return;
		g_maxContentLength = saved_limit_;
		close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}

	// Receives a NOTIFY with the given framing header and body.
	int recvNotify(const std::string &header_and_body, int *http_err)
	{
		std::string msg = "NOTIFY /upnp/event HTTP/1.1\r\n"
				  "Host: 127.0.0.1:49152\r\n" +
				  header_and_body;
		EXPECT_EQ(write(sv[1], msg.data(), msg.size()),
			static_cast<ssize_t>(msg.size()));
		close(sv[1]);
		sv[1] = -1;

		SOCKINFO info{};
		info.socket = sv[0];
		http_parser_t parser{};
		int timeout = 5;
		int ret = http_RecvMessage(&info,
			&parser,
			HTTPMETHOD_UNKNOWN,
			&timeout,
			http_err);
		httpmsg_destroy(&parser.msg);

		return ret;
	}
};

TEST_F(LargeContentLengthTestSuite, StreamingResponseReportsItsLength)
{
	int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
	ASSERT_GE(listen_fd, 0);
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	ASSERT_EQ(bind(listen_fd,
			  reinterpret_cast<sockaddr *>(&addr),
			  sizeof(addr)),
		0);
	ASSERT_EQ(listen(listen_fd, 1), 0);
	socklen_t len = sizeof(addr);
	ASSERT_EQ(getsockname(
			  listen_fd, reinterpret_cast<sockaddr *>(&addr), &len),
		0);

	std::thread server([listen_fd] {
		int fd = accept(listen_fd, nullptr, nullptr);
		if (fd < 0)
			return;
		char buf[1024];
		(void)read(fd, buf, sizeof(buf)); /* the GET request */
		static const char resp[] = "HTTP/1.1 200 OK\r\n"
					   "Content-Type: text/plain\r\n"
					   "Content-Length: 5000000000\r\n"
					   "\r\n"
					   "HELLO";
		(void)write(fd, resp, sizeof(resp) - 1);
		/* Wait for the client to close its socket. */
		pollfd pfd{fd, POLLIN, 0};
		while (poll(&pfd, 1, 2000) > 0) {
			if (read(fd, buf, sizeof(buf)) <= 0)
				break;
		}
		close(fd);
	});

	std::string url =
		"http://127.0.0.1:" + std::to_string(ntohs(addr.sin_port)) +
		"/x";
	void *handle = nullptr;
	char *content_type = nullptr;
	int content_length = 0;
	int status = 0;
	size_t received = 0;
	size_t total = 0;
	int ret = http_OpenHttpGetEx(url.c_str(),
		&handle,
		&content_type,
		&content_length,
		&status,
		0,
		0,
		5);
	if (handle) {
		http_HttpGetProgress(handle, &received, &total);
		http_CloseHttpConnection(handle);
	}
	server.join();
	close(listen_fd);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
	EXPECT_EQ(std::to_string(total), "5000000000");
	/* It does not fit in the int. */
	EXPECT_EQ(content_length, -1);
}

TEST_F(LargeContentLengthTestSuite, LimitOf4GiBAcceptsASmallBody)
{
	int http_err = 0;
	g_maxContentLength = static_cast<size_t>(UINT_MAX) + 1;

	EXPECT_EQ(recvNotify("Content-Length: 5\r\n\r\nHELLO", &http_err),
		UPNP_E_SUCCESS)
		<< "HTTP error " << http_err;
}

TEST_F(LargeContentLengthTestSuite, LimitOf4GiBAcceptsASmallChunk)
{
	int http_err = 0;
	g_maxContentLength = static_cast<size_t>(UINT_MAX) + 1;

	EXPECT_EQ(recvNotify("Transfer-Encoding: chunked\r\n\r\n"
			     "5\r\nHELLO\r\n0\r\n\r\n",
			  &http_err),
		UPNP_E_SUCCESS)
		<< "HTTP error " << http_err;
}

TEST_F(LargeContentLengthTestSuite, LengthAboveALimitOf4GiBIsRejected)
{
	int http_err = 0;
	g_maxContentLength = static_cast<size_t>(UINT_MAX) + 1;

	EXPECT_EQ(recvNotify("Content-Length: 4294967297\r\n\r\nHELLO",
			  &http_err),
		UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_ENTITY_TOO_LARGE);
}

// A chunk size was read with strtol() in base 16, which also takes a sign and
// a "0x" prefix. RFC 9112 7.1 allows hex digits only, and a recipient that
// stops at the first character that is not one reads "0x5" as the last chunk
// and the chunk data as the next message.
class ChunkSizeTestSuite : public ::testing::TestWithParam<const char *>
{
protected:
	int sv[2]{-1, -1};

	void SetUp() override
	{
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}

	// Sends the start line and the chunked body given by the parameter to
	// http_RecvMessage(), and leaves the decoded body in entity.
	int recvChunked(const char *start_line, int *http_err)
	{
		std::string msg = std::string(start_line) +
				  "\r\n"
				  "Host: 127.0.0.1:49152\r\n"
				  "Transfer-Encoding: chunked\r\n"
				  "\r\n" +
				  GetParam();

		EXPECT_EQ(write(sv[1], msg.data(), msg.size()),
			static_cast<ssize_t>(msg.size()));
		close(sv[1]);
		sv[1] = -1;

		SOCKINFO info{};
		info.socket = sv[0];

		http_parser_t parser{};
		int timeout = 5;
		http_method_t request_method = start_line[0] == 'H'
						       ? HTTPMETHOD_GET
						       : HTTPMETHOD_UNKNOWN;
		int ret = http_RecvMessage(
			&info, &parser, request_method, &timeout, http_err);

		if (ret == UPNP_E_SUCCESS)
			entity.assign(parser.msg.entity.buf,
				parser.msg.entity.length);
		httpmsg_destroy(&parser.msg);

		return ret;
	}

	std::string entity;
};

using InvalidChunkSizeTestSuite = ChunkSizeTestSuite;

TEST_P(InvalidChunkSizeTestSuite, RequestIsRejectedWithBadRequest)
{
	int http_err = 0;

	EXPECT_EQ(recvChunked("NOTIFY /upnp/event HTTP/1.1", &http_err),
		UPNP_E_BAD_HTTPMSG);
	EXPECT_EQ(http_err, HTTP_BAD_REQUEST);
}

TEST_P(InvalidChunkSizeTestSuite, ResponseIsRejected)
{
	int http_err = 0;

	EXPECT_EQ(
		recvChunked("HTTP/1.1 200 OK", &http_err), UPNP_E_BAD_HTTPMSG);
}

INSTANTIATE_TEST_SUITE_P(Bodies,
	InvalidChunkSizeTestSuite,
	::testing::Values("0x5\r\nHELLO\r\n0\r\n\r\n",
		"0X5\r\nHELLO\r\n0\r\n\r\n",
		"+5\r\nHELLO\r\n0\r\n\r\n",
		"5\r\nHELLO\r\n0x0\r\n\r\n",
		"5\r\nHELLO\r\n+0\r\n\r\n",
		"5\r\nHELLO\r\n-0\r\n\r\n",
		"5x\r\nHELLO\r\n0\r\n\r\n"));

using ValidChunkSizeTestSuite = ChunkSizeTestSuite;

TEST_P(ValidChunkSizeTestSuite, IsAccepted)
{
	int http_err = 0;

	EXPECT_EQ(recvChunked("NOTIFY /upnp/event HTTP/1.1", &http_err),
		UPNP_E_SUCCESS);
	EXPECT_EQ(entity, "HELLO WORLD");
}

INSTANTIATE_TEST_SUITE_P(Bodies,
	ValidChunkSizeTestSuite,
	::testing::Values("b\r\nHELLO WORLD\r\n0\r\n\r\n",
		"B\r\nHELLO WORLD\r\n0\r\n\r\n",
		"000b\r\nHELLO WORLD\r\n000\r\n\r\n",
		"b;name=value\r\nHELLO WORLD\r\n0;last\r\n\r\n",
		"5\r\nHELLO\r\n6\r\n WORLD\r\n0\r\n\r\n"));

// regression: GHSA-v5wv-qg6r-f87r
// Chunked framing escaped both size limits. Trailer headers are parsed at
// POS_ENTITY, so the g_maxHeaderSize check skipped them, and g_maxContentLength
// only counts chunk data, so trailer bytes were never charged. A chunk-size
// line that is never terminated kept match() at PARSE_INCOMPLETE, so the
// GHSA-hg5x single-chunk check never ran either. In both cases every received
// byte stayed buffered, growing memory without bound.
//
// Fixed by bounding the trailer block and the chunk-size line by
// g_maxHeaderSize inside the chunked parser, which also covers callers that
// parse the entity without going through parser_append().
using GhsaV5wvTestSuite = GhsaF86hTestSuite;

static const char k_chunked_resp_hdr[] = "HTTP/1.1 200 OK\r\n"
					 "Transfer-Encoding: chunked\r\n"
					 "\r\n"
					 "5\r\nhello\r\n";

// Endless trailer lines after the last chunk must be rejected once the trailer
// block exceeds the limit. The blank line that ends the trailers is never sent.
TEST_F(GhsaV5wvTestSuite, RejectsOversizedTrailerBlock)
{
	std::string resp = k_chunked_resp_hdr;
	resp += "0\r\n";
	for (int i = 0; i < 200; i++)
		resp += "X-Trailer-" + std::to_string(i) + ": v\r\n";
	ASSERT_GT(resp.size(), g_maxHeaderSize);

	write(sv[1], resp.data(), resp.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_HEADER_FIELDS_TOO_LARGE);
}

// A chunk-size line that never ends (here through an endless chunk extension)
// must be rejected once it exceeds the limit.
TEST_F(GhsaV5wvTestSuite, RejectsUnterminatedChunkSizeLine)
{
	std::string resp = k_chunked_resp_hdr;
	resp += "5;ext=";
	resp.append(4096, 'a'); /* no CRLF */

	write(sv[1], resp.data(), resp.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	httpmsg_destroy(&parser.msg);

	EXPECT_EQ(ret, UPNP_E_OUTOF_BOUNDS);
	EXPECT_EQ(http_err, HTTP_REQ_HEADER_FIELDS_TOO_LARGE);
}

// Trailers under the limit must still be accepted.
TEST_F(GhsaV5wvTestSuite, AcceptsTrailersUnderLimit)
{
	std::string resp = k_chunked_resp_hdr;
	resp += "0\r\n"
		"X-Checksum: abc\r\n"
		"X-Other: def\r\n"
		"\r\n";

	write(sv[1], resp.data(), resp.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_GET, &timeout, &http_err);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
	EXPECT_EQ(parser.msg.entity.length, 5u);

	httpmsg_destroy(&parser.msg);
}

// The streaming body reader parses the entity without parser_append(), so the
// limit must be enforced inside the chunked parser for it to be covered too.
using GhsaV5wvStreamTestSuite = GhsaQ4rxTestSuite;

TEST_F(GhsaV5wvStreamTestSuite, RejectsOversizedTrailerBlockWhenStreaming)
{
	/* The status line and headers are read 2 KB at a time, and the
	 * header check counts the whole buffer, so the limit must exceed one
	 * read for the headers to get through. */
	g_maxHeaderSize = 4096;

	std::string resp = k_chunked_resp_hdr;
	resp += "0\r\n";
	while (resp.size() < 16 * 1024)
		resp += "A: b\r\n"; /* never terminated by a blank line */
	Send(resp);

	ASSERT_EQ(http_GetHttpResponse(
			  handle_, nullptr, nullptr, nullptr, nullptr, 1),
		UPNP_E_SUCCESS);
	char buf[64];
	size_t size = sizeof(buf);
	int ret = http_ReadHttpResponse(handle_, buf, &size, 1);

	EXPECT_EQ(ret, UPNP_E_BAD_RESPONSE);
	EXPECT_GT(Unread(), 0);
}

// The content type given out by http_GetHttpResponse() points into the value
// of the Content-Type header and must stay valid until the handle is closed. A
// trailer field with the same name was appended to that value, so the buffer
// was reallocated and freed while the body was read.
TEST_F(GhsaV5wvStreamTestSuite, TrailerDoesNotChangeContentType)
{
	g_maxHeaderSize = 4096;

	std::string resp = "HTTP/1.1 200 OK\r\n"
			   "Content-Type: text/xml\r\n"
			   "Transfer-Encoding: chunked\r\n"
			   "\r\n"
			   "5\r\nhello\r\n"
			   "0\r\n"
			   "Content-Type: ";
	resp.append(2000, 'a');
	resp += "\r\n\r\n";
	Send(resp);

	char *content_type = nullptr;
	ASSERT_EQ(http_GetHttpResponse(
			  handle_, nullptr, &content_type, nullptr, nullptr, 1),
		UPNP_E_SUCCESS);
	ASSERT_NE(content_type, nullptr);
	char buf[64];
	size_t size;
	int ret;
	do {
		size = sizeof(buf);
		ret = http_ReadHttpResponse(handle_, buf, &size, 1);
	} while (ret == UPNP_E_SUCCESS && size > 0);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
	EXPECT_STREQ(content_type, "text/xml");
}

// A chunked trailer field with a new name was added to the headers, and a
// SOAPACTION field also made the request a SOAP call, so a chunked NOTIFY was
// dispatched to the SOAP handler. Trailer fields must not be treated as header
// fields (RFC 9110, 6.5.1); nothing in the stack uses them.
TEST_F(GhsaV5wvTestSuite, TrailerFieldsAreNotAddedToTheHeaders)
{
	std::string req = "NOTIFY /event HTTP/1.1\r\n"
			  "Transfer-Encoding: chunked\r\n"
			  "\r\n"
			  "5\r\nhello\r\n"
			  "0\r\n"
			  "SOAPACTION: \"urn:x#y\"\r\n"
			  "X-Trailer: v\r\n"
			  "\r\n";

	write(sv[1], req.data(), req.size());
	close(sv[1]);
	sv[1] = -1;

	SOCKINFO info{};
	info.socket = sv[0];

	http_parser_t parser{};
	int timeout = 5;
	int http_err = 0;
	int ret = http_RecvMessage(
		&info, &parser, HTTPMETHOD_UNKNOWN, &timeout, &http_err);

	EXPECT_EQ(ret, UPNP_E_SUCCESS);
	EXPECT_EQ(parser.msg.method, HTTPMETHOD_NOTIFY);
	EXPECT_EQ(httpmsg_find_hdr(&parser.msg, HDR_SOAPACTION, nullptr),
		nullptr);
	EXPECT_EQ(httpmsg_find_hdr_str(&parser.msg, "X-Trailer"), nullptr);
	EXPECT_EQ(std::string(parser.msg.entity.buf, parser.msg.entity.length),
		"hello");

	httpmsg_destroy(&parser.msg);
}

// The Host header of a client request was copied from the raw URL string, up
// to the first '/' after "//", while the connection used the parsed host and
// port. Anything after the port, CR and LF included, went into the request.
// Such URLs come from devices: the LOCATION header of an SSDP message or the
// URLs of a description document.
class HostHeaderTestSuite : public ::testing::Test
{
protected:
	int listen_fd_{-1};
	sockaddr_in addr_{};
	std::string request_;
	std::thread server_;

	void SetUp() override
	{
		listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
		ASSERT_GE(listen_fd_, 0);
		addr_.sin_family = AF_INET;
		addr_.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		ASSERT_EQ(bind(listen_fd_,
				  reinterpret_cast<sockaddr *>(&addr_),
				  sizeof(addr_)),
			0);
		ASSERT_EQ(listen(listen_fd_, 1), 0);
		socklen_t len = sizeof(addr_);
		ASSERT_EQ(getsockname(listen_fd_,
				  reinterpret_cast<sockaddr *>(&addr_),
				  &len),
			0);
		server_ = std::thread([this] {
			int fd = accept(listen_fd_, nullptr, nullptr);
			if (fd < 0)
				return;
			char buf[1024];
			pollfd pfd{fd, POLLIN, 0};
			while (request_.find("\r\n\r\n") == std::string::npos &&
				poll(&pfd, 1, 2000) > 0) {
				ssize_t n = read(fd, buf, sizeof(buf));
				if (n <= 0)
					break;
				request_.append(buf, (size_t)n);
			}
			static const char resp[] = "HTTP/1.1 404 Not Found\r\n"
						   "Content-Length: 0\r\n"
						   "\r\n";
			(void)write(fd, resp, sizeof(resp) - 1);
			close(fd);
		});
	}

	void TearDown() override
	{
		if (server_.joinable())
			server_.join();
		if (listen_fd_ >= 0)
			close(listen_fd_);
	}

	std::string HostPort()
	{
		return "127.0.0.1:" + std::to_string(ntohs(addr_.sin_port));
	}

	std::string Url()
	{
		return "http://" + HostPort() + "\r\nX-Injected: 1\r\n/x";
	}

	void ExpectHostHeader()
	{
		server_.join();
		EXPECT_NE(request_.find("\r\nHost: " + HostPort() + "\r\n"),
			std::string::npos)
			<< request_;
		EXPECT_EQ(request_.find("X-Injected"), std::string::npos)
			<< request_;
	}
};

TEST_F(HostHeaderTestSuite, DownloadUsesParsedHost)
{
	char *doc = nullptr;
	size_t doc_length = 0;
	(void)http_Download(Url().c_str(), 5, &doc, &doc_length, nullptr);
	free(doc);
	ExpectHostHeader();
}

TEST_F(HostHeaderTestSuite, OpenHttpGetExUsesParsedHost)
{
	void *handle = nullptr;
	char *content_type = nullptr;
	int content_length = 0;
	int status = 0;
	int ret = http_OpenHttpGetEx(Url().c_str(),
		&handle,
		&content_type,
		&content_length,
		&status,
		0,
		0,
		5);
	if (ret == UPNP_E_SUCCESS)
		http_CloseHttpConnection(handle);
	ExpectHostHeader();
}

TEST_F(HostHeaderTestSuite, MakeHttpRequestUsesParsedHost)
{
	void *handle = nullptr;
	ASSERT_EQ(http_OpenHttpConnection(Url().c_str(), &handle, 5),
		UPNP_E_SUCCESS);
	(void)http_MakeHttpRequest(UPNP_HTTPMETHOD_GET,
		Url().c_str(),
		handle,
		nullptr,
		nullptr,
		0,
		5);
	http_CloseHttpConnection(handle);
	ExpectHostHeader();
}

// UpnpOpenHttpPost() passed the address of the caller's handle variable to
// http_MakeHttpRequest() instead of the handle, and http_MakeHttpRequest()
// did not store contentLength in the handle, so http_WriteHttpRequest() and
// http_EndHttpRequest() decided on chunked framing from uninitialised memory.
class HttpPostTestSuite : public ::testing::Test
{
protected:
	int listen_fd_{-1};
	sockaddr_in addr_{};
	std::string request_;
	std::thread server_;

	void SetUp() override
	{
		listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
		ASSERT_GE(listen_fd_, 0);
		addr_.sin_family = AF_INET;
		addr_.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		ASSERT_EQ(bind(listen_fd_,
				  reinterpret_cast<sockaddr *>(&addr_),
				  sizeof(addr_)),
			0);
		ASSERT_EQ(listen(listen_fd_, 1), 0);
		socklen_t len = sizeof(addr_);
		ASSERT_EQ(getsockname(listen_fd_,
				  reinterpret_cast<sockaddr *>(&addr_),
				  &len),
			0);
		server_ = std::thread([this] {
			int fd = accept(listen_fd_, nullptr, nullptr);
			if (fd < 0)
				return;
			char buf[1024];
			pollfd pfd{fd, POLLIN, 0};
			// Read until the peer stops sending; the client waits
			// for the response, so a short idle timeout ends it.
			while (poll(&pfd, 1, 500) > 0) {
				ssize_t n = read(fd, buf, sizeof(buf));
				if (n <= 0)
					break;
				request_.append(buf, (size_t)n);
			}
			static const char resp[] = "HTTP/1.1 200 OK\r\n"
						   "Content-Length: 0\r\n"
						   "\r\n";
			(void)write(fd, resp, sizeof(resp) - 1);
			close(fd);
		});
	}

	void TearDown() override
	{
		if (server_.joinable())
			server_.join();
		if (listen_fd_ >= 0)
			close(listen_fd_);
	}

	std::string Url()
	{
		return "http://127.0.0.1:" +
		       std::to_string(ntohs(addr_.sin_port)) + "/x";
	}
};

TEST_F(HttpPostTestSuite, OpenHttpPostSendsTheBody)
{
	void *handle = nullptr;
	char body[] = "hello";
	size_t size = 5;
	int status = 0;
	ASSERT_EQ(UpnpOpenHttpPost(Url().c_str(), &handle, "text/plain", 5, 5),
		UPNP_E_SUCCESS);
	EXPECT_EQ(UpnpWriteHttpPost(handle, body, &size, 5), UPNP_E_SUCCESS);
	EXPECT_EQ(size, 5u);
	EXPECT_EQ(UpnpCloseHttpPost(handle, &status, 5), UPNP_E_SUCCESS);
	server_.join();
	EXPECT_EQ(status, 200);
	EXPECT_EQ(request_.rfind("POST /x HTTP/1.1\r\n", 0), 0u) << request_;
	EXPECT_NE(request_.find("\r\nContent-Length: 5\r\n"), std::string::npos)
		<< request_;
	ASSERT_GE(request_.size(), 9u) << request_;
	EXPECT_EQ(request_.substr(request_.size() - 9), "\r\n\r\nhello")
		<< request_;
}

TEST_F(HttpPostTestSuite, MakeHttpRequestFramesChunkedBody)
{
	void *handle = nullptr;
	char body[] = "hello";
	size_t size = 5;
	ASSERT_EQ(UpnpOpenHttpConnection(Url().c_str(), &handle, 5),
		UPNP_E_SUCCESS);
	EXPECT_EQ(UpnpMakeHttpRequest(UPNP_HTTPMETHOD_POST,
			  Url().c_str(),
			  handle,
			  nullptr,
			  "text/plain",
			  UPNP_USING_CHUNKED,
			  5),
		UPNP_E_SUCCESS);
	EXPECT_EQ(UpnpWriteHttpRequest(handle, body, &size, 5), UPNP_E_SUCCESS);
	// The bytes of body written, as without chunking, not the 10 bytes
	// of "5\r\nhello\r\n" that went out.
	EXPECT_EQ(size, 5u);
	EXPECT_EQ(UpnpEndHttpRequest(handle, 5), UPNP_E_SUCCESS);
	server_.join();
	UpnpCloseHttpConnection(handle);
	EXPECT_NE(request_.find("\r\n\r\n5\r\nhello\r\n0\r\n\r\n"),
		std::string::npos)
		<< request_;
}

// A failed UpnpOpenHttpConnection() or UpnpOpenHttpPost() returned a handle:
// http_OpenHttpConnection() did not free it when the connection failed, and
// UpnpOpenHttpPost() left the connection open when the request could not be
// made, so a caller that does not close a handle after an error leaked it.
// Returns a loopback TCP socket bound to an ephemeral port, and its address.
static int BindLoopback(sockaddr_in &addr)
{
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	addr = sockaddr_in{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	socklen_t len = sizeof(addr);
	if (bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 ||
		getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &len) !=
			0) {
		close(fd);
		return -1;
	}
	return fd;
}

static std::string LoopbackUrl(const sockaddr_in &addr)
{
	return "http://127.0.0.1:" + std::to_string(ntohs(addr.sin_port)) +
	       "/x";
}

TEST(HttpOpenFailureTest, OpenHttpConnectionFailureReturnsNoHandle)
{
	sockaddr_in addr;
	int fd = BindLoopback(addr);
	ASSERT_GE(fd, 0);
	// Nothing listens on the port once the socket is closed.
	close(fd);
	void *handle = nullptr;
	EXPECT_EQ(UpnpOpenHttpConnection(LoopbackUrl(addr).c_str(), &handle, 5),
		UPNP_E_SOCKET_CONNECT);
	EXPECT_EQ(handle, nullptr);
	if (handle)
		UpnpCloseHttpConnection(handle);
}

TEST(HttpOpenFailureTest, OpenHttpPostFailureReturnsNoHandle)
{
	sockaddr_in addr;
	int fd = BindLoopback(addr);
	ASSERT_GE(fd, 0);
	// The connection completes in the backlog; no accept() is needed.
	ASSERT_EQ(listen(fd, 1), 0);
	void *handle = nullptr;
	// -100 is not a valid content length, so the request cannot be made.
	EXPECT_EQ(UpnpOpenHttpPost(LoopbackUrl(addr).c_str(),
			  &handle,
			  "text/plain",
			  -100,
			  5),
		UPNP_E_INVALID_PARAM);
	EXPECT_EQ(handle, nullptr);
	if (handle)
		UpnpCloseHttpConnection(handle);
	close(fd);
}

// A header field value with a NUL or a bare CR is invalid (RFC 9110, 5.5) and
// must be rejected. The parser kept them in the value, so code that reads the
// value as a C string saw a different value than the length said, and a bare
// CR is a line end for some peers.
class HeaderValueCtrlTestSuite : public ::testing::Test
{
protected:
	int sv[2]{-1, -1};

	void SetUp() override
	{
		ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	}

	void TearDown() override
	{
		if (sv[0] >= 0)
			close(sv[0]);
		if (sv[1] >= 0)
			close(sv[1]);
	}

	// Parses msg as a request (HTTPMETHOD_UNKNOWN) or as the response to
	// a GET (HTTPMETHOD_GET).
	int Recv(const std::string &msg, http_method_t method, int *http_err)
	{
		EXPECT_EQ(write(sv[1], msg.data(), msg.size()),
			(ssize_t)msg.size());
		close(sv[1]);
		sv[1] = -1;

		SOCKINFO info{};
		info.socket = sv[0];
		http_parser_t parser{};
		int timeout = 5;
		*http_err = 0;
		int ret = http_RecvMessage(
			&info, &parser, method, &timeout, http_err);
		httpmsg_destroy(&parser.msg);
		return ret;
	}
};

static const char k_req_nul[] = "GET / HTTP/1.1\r\n"
				"HOST: 127.0.0.1:49152\r\n"
				"X-Value: a\0b\r\n"
				"\r\n";

TEST_F(HeaderValueCtrlTestSuite, RejectsNulInRequestHeaderValue)
{
	int http_err;
	std::string req(k_req_nul, sizeof(k_req_nul) - 1);
	EXPECT_EQ(Recv(req, HTTPMETHOD_UNKNOWN, &http_err), UPNP_E_BAD_HTTPMSG);
	EXPECT_EQ(http_err, HTTP_BAD_REQUEST);
}

TEST_F(HeaderValueCtrlTestSuite, RejectsBareCrInRequestHeaderValue)
{
	int http_err;
	EXPECT_EQ(Recv("GET / HTTP/1.1\r\n"
		       "HOST: 127.0.0.1:49152\r\n"
		       "X-Value: a\rb\r\n"
		       "\r\n",
			  HTTPMETHOD_UNKNOWN,
			  &http_err),
		UPNP_E_BAD_HTTPMSG);
	EXPECT_EQ(http_err, HTTP_BAD_REQUEST);
}

static const char k_resp_nul[] = "HTTP/1.1 200 OK\r\n"
				 "Content-Type: text/xml\0evil\r\n"
				 "Content-Length: 0\r\n"
				 "\r\n";

TEST_F(HeaderValueCtrlTestSuite, RejectsNulInResponseHeaderValue)
{
	int http_err;
	std::string resp(k_resp_nul, sizeof(k_resp_nul) - 1);
	EXPECT_EQ(Recv(resp, HTTPMETHOD_GET, &http_err), UPNP_E_BAD_HTTPMSG);
}

TEST_F(HeaderValueCtrlTestSuite, RejectsBareCrInResponseHeaderValue)
{
	int http_err;
	EXPECT_EQ(Recv("HTTP/1.1 200 OK\r\n"
		       "Content-Type: text/xml\rX-Evil: 1\r\n"
		       "Content-Length: 0\r\n"
		       "\r\n",
			  HTTPMETHOD_GET,
			  &http_err),
		UPNP_E_BAD_HTTPMSG);
}

// Other control characters such as TAB inside a value stay accepted.
TEST_F(HeaderValueCtrlTestSuite, AcceptsTabInHeaderValue)
{
	int http_err;
	EXPECT_EQ(Recv("GET / HTTP/1.1\r\n"
		       "HOST: 127.0.0.1:49152\r\n"
		       "X-Value: a\tb\r\n"
		       "\r\n",
			  HTTPMETHOD_UNKNOWN,
			  &http_err),
		UPNP_E_SUCCESS);
}

// A folded value (obs-fold, CRLF followed by whitespace) is still accepted:
// its CRLF is a line end, not a bare CR.
TEST_F(HeaderValueCtrlTestSuite, AcceptsFoldedHeaderValue)
{
	int http_err;
	EXPECT_EQ(Recv("GET / HTTP/1.1\r\n"
		       "HOST: 127.0.0.1:49152\r\n"
		       "X-Value: a\r\n"
		       " b\r\n"
		       "\r\n",
			  HTTPMETHOD_UNKNOWN,
			  &http_err),
		UPNP_E_SUCCESS);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
