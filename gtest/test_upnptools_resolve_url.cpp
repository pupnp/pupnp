// UpnpResolveURL() writes into a buffer of the caller that, as documented,
// holds the base URL and the relative URL combined: strlen(BaseURL) +
// strlen(RelURL) + 1 bytes. A base URL without a path ("http://host:port")
// gets a '/' before a relative path, so the absolute URL was one byte longer
// than that and strcpy() wrote its terminating NUL past the buffer. In a
// control point both URLs come from the device description.
//
// The buffer here has one guard byte after the documented size.

#include "upnp.h"
#include "upnptools.h"
#include "gtest/gtest.h"

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if UPNP_HAVE_TOOLS

namespace
{

const char kGuard = 'Z';

// Calls UpnpResolveURL() with a buffer of the documented size and a guard
// byte after it; returns the result code and the resolved URL.
int ResolveIntoDocumentedBuffer(
	const char *base, const char *rel, std::string &out, bool &guard_ok)
{
	size_t size = strlen(base) + strlen(rel) + 1;
	std::vector<char> buf(size + 1, kGuard);

	int rc = UpnpResolveURL(base, rel, buf.data());
	guard_ok = buf[size] == kGuard;
	if (rc == UPNP_E_SUCCESS)
		out.assign(buf.data());
	return rc;
}

} // namespace

TEST(UpnpResolveURL, does_not_write_past_the_documented_buffer)
{
	std::string out;
	bool guard_ok = false;

	// No path in the base URL: the result needs one byte more.
	int rc = ResolveIntoDocumentedBuffer(
		"http://127.0.0.1:47302", "x", out, guard_ok);
	EXPECT_TRUE(guard_ok) << "byte after the buffer was overwritten";
	EXPECT_EQ(rc, UPNP_E_BUFFER_TOO_SMALL);
}

TEST(UpnpResolveURL, resolves_into_the_documented_buffer)
{
	std::string out;
	bool guard_ok = false;

	EXPECT_EQ(ResolveIntoDocumentedBuffer(
			  "http://127.0.0.1:47302/dir/", "x", out, guard_ok),
		UPNP_E_SUCCESS);
	EXPECT_TRUE(guard_ok);
	EXPECT_EQ(out, "http://127.0.0.1:47302/dir/x");

	EXPECT_EQ(ResolveIntoDocumentedBuffer(
			  "http://127.0.0.1:47302/dir/", "/y", out, guard_ok),
		UPNP_E_SUCCESS);
	EXPECT_TRUE(guard_ok);
	EXPECT_EQ(out, "http://127.0.0.1:47302/y");
}

TEST(UpnpResolveURL2, resolves_a_base_url_without_path)
{
	char *abs = nullptr;

	ASSERT_EQ(UpnpResolveURL2("http://127.0.0.1:47302", "x", &abs),
		UPNP_E_SUCCESS);
	EXPECT_STREQ(abs, "http://127.0.0.1:47302/x");
	free(abs);
}

#endif /* UPNP_HAVE_TOOLS */

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
