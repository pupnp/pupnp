// regression: config_description_doc() in upnp/src/urlconfig/urlconfig.c
// appends the URLBase element it creates to the description document before
// it creates the text node holding the URL. That append leaves IXML_SUCCESS
// in err_code, which is UPNP_E_SUCCESS, so when
// ixmlDocument_createTextNode() fails the jump to error_handler returns
// success with *root_path_str never set. configure_urlbase() then passes a
// NULL root path to calc_alias(), which asserts on it in a debug build and
// calls strlen(NULL) in a release build.
//
// The executable is linked with -Wl,--wrap=ixmlDocument_createTextNode, so
// the call in urlconfig.c goes through the wrapper below, which fails it once
// when armed. The parser builds its text nodes with
// ixmlDocument_createTextNodeEx(), so parsing the description is unaffected.

#include "upnp.h"
#include "gtest/gtest.h"
#include <cstring>
#include <ctime>

extern "C" {
#include "urlconfig.h"

IXML_Node *__real_ixmlDocument_createTextNode(
	IXML_Document *doc, const char *data);
IXML_Node *__wrap_ixmlDocument_createTextNode(
	IXML_Document *doc, const char *data);
}

#include <netinet/in.h>
#include <sys/socket.h>

namespace
{

bool fail_text_node = false;

} // namespace

IXML_Node *__wrap_ixmlDocument_createTextNode(
	IXML_Document *doc, const char *data)
{
	if (fail_text_node) {
		fail_text_node = false;
		return nullptr;
	}

	return __real_ixmlDocument_createTextNode(doc, data);
}

namespace
{

/* A description document without a URLBase element, so that
 * config_description_doc() takes the branch that creates one. */
const char *kDesc = "<root><device><UDN>uuid:x</UDN></device></root>";

} // namespace

TEST(UrlConfigOomTestSuite, urlbase_text_node_failure_is_not_success)
{
	IXML_Document *doc = nullptr;
	struct sockaddr_in addr;
	char docURL[LINE_SIZE];
	int ret;
	bool text_node_failed;

	ASSERT_EQ(ixmlParseBufferEx(kDesc, &doc), IXML_SUCCESS);
	ASSERT_NE(doc, nullptr);

	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons(49152);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

	fail_text_node = true;
	ret = configure_urlbase(doc,
		reinterpret_cast<struct sockaddr *>(&addr),
		"description.xml",
		time(nullptr),
		docURL);
	text_node_failed = !fail_text_node;
	fail_text_node = false;

	ASSERT_TRUE(text_node_failed);
	EXPECT_NE(ret, UPNP_E_SUCCESS);
	/* What GetDescDocumentAndURL() does when configure_urlbase()
	 * reports a failure. */
	ixmlDocument_free(doc);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);

	return RUN_ALL_TESTS();
}
