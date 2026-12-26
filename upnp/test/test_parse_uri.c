#define UPNP_DEBUG_C

#include "ithread.h"
#include "upnp.h"
#include "upnpdebug.h"
#include "uri.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* parse_hostport() in uri.c uses this global for IPv6 scope IDs. */
unsigned gIF_INDEX = (unsigned)-1;
ithread_rwlock_t GlobalHndRWLock;

void UpnpPrintf(Upnp_LogLevel DLevel,
	Dbg_Module Module,
	const char *DbgFileName,
	int DbgLineNo,
	const char *FmtStr,
	...)
{
	(void)DLevel;
	(void)Module;
	(void)DbgFileName;
	(void)DbgLineNo;
	(void)FmtStr;
}

struct test_case
{
	const char *uri;
	int expected;
	int line;
};

#define TEST_INVALID_PORT(URI_VALUE) \
	{.uri = URI_VALUE, .expected = UPNP_E_INVALID_URL, .line = __LINE__}

static int run_test(const struct test_case *tc)
{
	uri_type parsed;
	int ret = parse_uri(tc->uri, strlen(tc->uri), &parsed);

	if (ret == tc->expected) {
		return 0;
	}

	printf("%s:%d parse_uri('%s') returned %d, expected %d\n",
		__FILE__,
		tc->line,
		tc->uri,
		ret,
		tc->expected);
	return 1;
}

/*
 * Regression test for OSS-Fuzz issue 531780528: parse_uri()/parse_hostport()
 * used to call getaddrinfo() synchronously whenever a URI's host was not a
 * literal IP address. Since parse_uri() runs on untrusted text (e.g. an
 * incoming HTTP request line), this let a remote peer block a worker thread
 * on DNS resolution -- a denial-of-service reachable without authentication
 * (CWE-400). It also explains the OSS-Fuzz report itself: libFuzzer aborts
 * (SIGABRT) on a per-run timeout, and the reported "crash" frames were
 * simply wherever execution was stuck when the watchdog fired.
 *
 * parse_uri() must never resolve a hostname: hostport.IPaddress must stay
 * unresolved (AF_UNSPEC) immediately after parsing, and the parsed port
 * must still be recorded separately for later use by resolve_hostport().
 */
static int check_no_eager_resolution(void)
{
	uri_type url;
	const char *s = "http://localhost:1234/path";

	if (parse_uri(s, strlen(s), &url) != HTTP_SUCCESS) {
		printf("%s:%d parse_uri('%s') failed to parse a valid URL\n",
			__FILE__,
			__LINE__,
			s);
		return 1;
	}
	if (url.hostport.IPaddress.ss_family != (sa_family_t)AF_UNSPEC) {
		printf("%s:%d parse_uri('%s') resolved the hostname eagerly "
		       "(ss_family = %d, expected AF_UNSPEC) -- DNS "
		       "resolution must be deferred to resolve_hostport()\n",
			__FILE__,
			__LINE__,
			s,
			(int)url.hostport.IPaddress.ss_family);
		return 1;
	}
	if (url.hostport.port != 1234) {
		printf("%s:%d parse_uri('%s') hostport.port = %d, expected "
		       "1234\n",
			__FILE__,
			__LINE__,
			s,
			(int)url.hostport.port);
		return 1;
	}

	return 0;
}

/* A literal IP address is resolved directly (inet_pton, no DNS) during
 * parse_uri() itself, so resolve_hostport() must be a fast no-op on it. */
static int check_literal_ip_is_noop(void)
{
	uri_type url;
	const char *s = "http://192.0.2.1:80/path";
	struct sockaddr_in *sai4;

	if (parse_uri(s, strlen(s), &url) != HTTP_SUCCESS) {
		printf("%s:%d parse_uri('%s') failed to parse a valid URL\n",
			__FILE__,
			__LINE__,
			s);
		return 1;
	}
	if (url.hostport.IPaddress.ss_family != (sa_family_t)AF_INET) {
		printf("%s:%d parse_uri('%s') literal IP should already be "
		       "resolved (ss_family = %d)\n",
			__FILE__,
			__LINE__,
			s,
			(int)url.hostport.IPaddress.ss_family);
		return 1;
	}
	if (resolve_hostport(&url.hostport) != HTTP_SUCCESS) {
		printf("%s:%d resolve_hostport() failed on a literal IP\n",
			__FILE__,
			__LINE__);
		return 1;
	}
	sai4 = (struct sockaddr_in *)&url.hostport.IPaddress;
	if (ntohl(sai4->sin_addr.s_addr) != 0xC0000201u /* 192.0.2.1 */) {
		printf("%s:%d resolved address does not match literal IP\n",
			__FILE__,
			__LINE__);
		return 1;
	}

	return 0;
}

/* resolve_hostport() must actually perform the deferred DNS resolution when
 * called explicitly, and must apply the parsed port. */
static int check_resolve_hostport_localhost(void)
{
	uri_type url;
	const char *s = "http://localhost:4321/path";
	struct sockaddr_in *sai4;
	struct sockaddr_in6 *sai6;

	if (parse_uri(s, strlen(s), &url) != HTTP_SUCCESS) {
		printf("%s:%d parse_uri('%s') failed to parse a valid URL\n",
			__FILE__,
			__LINE__,
			s);
		return 1;
	}
	if (resolve_hostport(&url.hostport) != HTTP_SUCCESS) {
		printf("%s:%d resolve_hostport() failed to resolve "
		       "localhost\n",
			__FILE__,
			__LINE__);
		return 1;
	}
	if (url.hostport.IPaddress.ss_family == (sa_family_t)AF_INET) {
		sai4 = (struct sockaddr_in *)&url.hostport.IPaddress;
		if (ntohs(sai4->sin_port) != 4321) {
			printf("%s:%d resolved port = %d, expected 4321\n",
				__FILE__,
				__LINE__,
				(int)ntohs(sai4->sin_port));
			return 1;
		}
	} else if (url.hostport.IPaddress.ss_family == (sa_family_t)AF_INET6) {
		sai6 = (struct sockaddr_in6 *)&url.hostport.IPaddress;
		if (ntohs(sai6->sin6_port) != 4321) {
			printf("%s:%d resolved port = %d, expected 4321\n",
				__FILE__,
				__LINE__,
				(int)ntohs(sai6->sin6_port));
			return 1;
		}
	} else {
		printf("%s:%d unexpected ss_family %d after resolving "
		       "localhost\n",
			__FILE__,
			__LINE__,
			(int)url.hostport.IPaddress.ss_family);
		return 1;
	}

	return 0;
}

/*
 * Regression test for PR #641: is_mark() and is_reserved() used
 * strchr(SET, in), which matches the terminating NUL, so parse_uric() treated
 * '\0' as a URI character and scanned past the end of the string whenever
 * the caller's length overshot it. create_url_list() did exactly that with
 * an unterminated GENA Callback header ("<http://host/path" with no '>'),
 * causing a heap over-read (CWE-125).
 *
 * The length passed here covers the NUL plus one non-uric byte, so the
 * buffer is never overrun; the path must stop at the NUL ("/a", size 2).
 */
static int check_nul_terminates_uri(void)
{
	uri_type url;
	static const char s[] = "http://192.0.2.1/a\0 ";

	if (parse_uri(s, sizeof(s) - 1, &url) != HTTP_SUCCESS) {
		printf("%s:%d parse_uri('%s') failed to parse a valid URL\n",
			__FILE__,
			__LINE__,
			s);
		return 1;
	}
	if (url.pathquery.size != 2) {
		printf("%s:%d parse_uri('%s') pathquery.size = %d, expected 2 "
		       "-- the NUL terminator must not be a URI character\n",
			__FILE__,
			__LINE__,
			s,
			(int)url.pathquery.size);
		return 1;
	}

	return 0;
}

/*
 * parse_hostport() copied the host and port from the string up to its NUL,
 * without regard to the length parse_uri() was given. A URL that is a part
 * of a larger buffer then took its port, or the ']' of its IPv6 address,
 * from the bytes that follow it, and the hostport token came out longer
 * than the URL; with a buffer that is not NUL terminated the copy read past
 * its end (CWE-125). The bytes after the length must not be looked at.
 */
static int check_length_bounds_hostport(void)
{
	uri_type url;
	/* The length ends after "8080": the '9' is not part of the URL. */
	static const char port[] = "http://192.0.2.1:80809/";
	static const char port_url[] = "http://192.0.2.1:8080";
	/* The length ends before the ']'. */
	static const char ipv6[] = "http://[2001:db8::1]/";
	static const char ipv6_url[] = "http://[2001:db8::1";
	int ret;

	ret = parse_uri(port, strlen(port_url), &url);
	if (ret != HTTP_SUCCESS || url.hostport.port != 8080 ||
		url.hostport.text.size != strlen("192.0.2.1:8080")) {
		printf("%s:%d parse_uri('%s', %d) returned %d, port %d, "
		       "hostport size %d -- expected port 8080 and size 14, "
		       "the length must bound the host and port\n",
			__FILE__,
			__LINE__,
			port,
			(int)strlen(port_url),
			ret,
			(int)url.hostport.port,
			(int)url.hostport.text.size);
		return 1;
	}
	ret = parse_uri(ipv6, strlen(ipv6_url), &url);
	if (ret != UPNP_E_INVALID_URL) {
		printf("%s:%d parse_uri('%s', %d) returned %d, expected %d "
		       "-- the ']' is past the length\n",
			__FILE__,
			__LINE__,
			ipv6,
			(int)strlen(ipv6_url),
			ret,
			UPNP_E_INVALID_URL);
		return 1;
	}

	return 0;
}

/*
 * parse_hostport() works on a copy of 255 characters, and took what fits for
 * the whole host and port. A longer one lost the end of its port, or all of
 * it, and the library connected to another port than the one in the URL
 * (GHSA-r59f-p25m-x9jx). Leading zeros make a port as long as needed.
 *
 * A host and port of up to 255 characters must work, also in front of a long
 * path; a longer one must be refused.
 */
static int check_long_hostport(void)
{
	static const struct
	{
		const char *host;
		const char *port;
		/* Length of the host and port, filled with zeros. */
		int size;
		int expected;
	} tests[] = {
		{"192.0.2.1:", "8080", 254, HTTP_SUCCESS},
		{"192.0.2.1:", "8080", 255, HTTP_SUCCESS},
		{"192.0.2.1:", "8080", 256, UPNP_E_INVALID_URL},
		{"192.0.2.1:", "8080", 257, UPNP_E_INVALID_URL},
		{"192.0.2.1:", "8080", 258, UPNP_E_INVALID_URL},
		{"192.0.2.1:", "8080", 400, UPNP_E_INVALID_URL},
		{"[2001:db8::1]:", "8080", 255, HTTP_SUCCESS},
		{"[2001:db8::1]:", "8080", 256, UPNP_E_INVALID_URL},
		/* A host name of zeros. The ':' is the last character of the
		 * copy, or the first one after it. */
		{"h", ":8080", 255, HTTP_SUCCESS},
		{"h", ":8080", 259, UPNP_E_INVALID_URL},
		{"h", ":8080", 260, UPNP_E_INVALID_URL},
		{"h", ":8080", 261, UPNP_E_INVALID_URL},
		/* No port. */
		{"h", "", 255, HTTP_SUCCESS},
		{"h", "", 256, UPNP_E_INVALID_URL},
	};
	char s[1024];
	uri_type url;
	int failures = 0;
	int i;

	for (i = 0; i < (int)(sizeof(tests) / sizeof(tests[0])); i++) {
		int zeros = tests[i].size - (int)strlen(tests[i].host) -
			    (int)strlen(tests[i].port);
		int port = tests[i].port[0] ? 8080 : 80;
		int ret;

		/* The path makes the URL longer than the copy. */
		snprintf(s,
			sizeof s,
			"http://%s%0*d%s/%0300d",
			tests[i].host,
			zeros,
			0,
			tests[i].port,
			0);
		ret = parse_uri(s, strlen(s), &url);
		if (ret != tests[i].expected ||
			(ret == HTTP_SUCCESS &&
				(url.hostport.port != port ||
					url.hostport.text.size !=
						(size_t)tests[i].size ||
					url.pathquery.size != 301))) {
			printf("%s:%d parse_uri() of a host and port of %d "
			       "characters (%s...%s) returned %d, expected %d",
				__FILE__,
				__LINE__,
				tests[i].size,
				tests[i].host,
				tests[i].port,
				ret,
				tests[i].expected);
			if (ret == HTTP_SUCCESS)
				printf("; port %d, size %d",
					(int)url.hostport.port,
					(int)url.hostport.text.size);
			printf("\n");
			failures++;
		}
	}

	return failures;
}

/*
 * Regression test for PR #666: bytes from 0x80 to 0xFF in each part of a
 * URL reach the <ctype.h> calls of uri.c, which test_parse_uri_impl.c wraps
 * to count arguments outside the unsigned char range. The parse result does
 * not matter here, only that no call received a negative value.
 */
extern int ctype_bad_args;

static int check_high_bytes_ctype(void)
{
	static const char *const urls[] = {
		"\xe9"
		"ttp://192.0.2.1/", /* parse_scheme(): isalpha */
		"h\xe9"
		"tp://192.0.2.1/", /* parse_scheme(): isalnum */
		"http://h\xe9"
		"st/",			   /* parse_hostport(): isalnum */
		"http://192.0.2.\xe9/",	   /* parse_hostport(): isdigit */
		"http://192.0.2.1:8\xe9/", /* parse_hostport(): port */
		"http://192.0.2.1/%\xe9"
		"0",			     /* is_escaped(): isxdigit */
		"http://192.0.2.1/%0\xe9",   /* is_escaped(): isxdigit */
		"http://192.0.2.1/\x80\xe9", /* is_unreserved(): isalnum */
	};
	uri_type url;
	int i;
	int failures = 0;

	for (i = 0; i < (int)(sizeof(urls) / sizeof(urls[0])); i++) {
		ctype_bad_args = 0;
		(void)parse_uri(urls[i], strlen(urls[i]), &url);
		if (ctype_bad_args != 0) {
			printf("%s:%d parse_uri(urls[%d]) passed %d negative "
			       "char(s) to <ctype.h> -- cast to unsigned "
			       "char\n",
				__FILE__,
				__LINE__,
				i,
				ctype_bad_args);
			failures++;
		}
	}

	return failures;
}

int main(void)
{
	int i;
	int failures = 0;
	static const struct test_case tests[] = {
		TEST_INVALID_PORT("http://127.0.0.1:65536/"),
		TEST_INVALID_PORT("http://127.0.0.1:65537/"),
		TEST_INVALID_PORT("http://127.0.0.1:131073/"),
		TEST_INVALID_PORT("http://127.0.0.1:-1/"),
		TEST_INVALID_PORT("http://127.0.0.1:-65535/"),
	};

#ifdef _WIN32
	/* resolve_hostport() calls getaddrinfo(), which requires Winsock to
	 * be initialized. This test builds uri.c directly rather than going
	 * through UpnpInit2() (which normally does this), so it must do so
	 * itself. */
	WORD wVersionRequested = MAKEWORD(2, 2);
	WSADATA wsaData;
	if (WSAStartup(wVersionRequested, &wsaData) != 0) {
		printf("%s:%d WSAStartup failed\n", __FILE__, __LINE__);
		return EXIT_FAILURE;
	}
#endif

	for (i = 0; i < (int)(sizeof(tests) / sizeof(tests[0])); i++) {
		failures += run_test(&tests[i]);
	}

	failures += check_no_eager_resolution();
	failures += check_literal_ip_is_noop();
	failures += check_resolve_hostport_localhost();
	failures += check_nul_terminates_uri();
	failures += check_length_bounds_hostport();
	failures += check_long_hostport();
	failures += check_high_bytes_ctype();

#ifdef _WIN32
	WSACleanup();
#endif

	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
