/*
 * Regression test: text that is not valid UTF-8.
 *
 * Parser_getChar() took every octet above 127 for a character of its own where
 * char is unsigned, as on ARM, so nothing checked the UTF-8 sequences there.
 *
 * Parser_UTF8ToInt() decoded sequences longer than needed, so where char is
 * signed C0 BC was read as '<', although searching the document for '<' does
 * not find it. It also decoded sequences of five and six octets, which UTF-8
 * does not have.
 */

#include "ixml.h"

#include <stdio.h>
#include <string.h>

#define CHECK(cond) \
	do { \
		if (!(cond)) { \
			printf("FAIL line %d: %s\n", __LINE__, #cond); \
			fflush(stdout); \
			return 1; \
		} \
	} while (0)

/* Parses xml and checks the return code. */
static int check_rc(const char *xml, int expected)
{
	IXML_Document *doc = NULL;

	CHECK(ixmlParseBufferEx(xml, &doc) == expected);
	ixmlDocument_free(doc);

	return 0;
}

/* Parses xml and compares the text of the root element to expected. */
static int check_text(const char *xml, const char *expected)
{
	IXML_Document *doc = NULL;
	IXML_Node *node;

	CHECK(ixmlParseBufferEx(xml, &doc) == IXML_SUCCESS);
	node = ixmlNode_getFirstChild((IXML_Node *)doc);
	node = ixmlNode_getFirstChild(node);
	CHECK(node);
	CHECK(!strcmp(ixmlNode_getNodeValue(node), expected));
	ixmlDocument_free(doc);

	return 0;
}

int main(void)
{
	size_t i;
	const char *invalid[] = {
		"<a>caf\xe9</a>",
		"<a>\xc3</a>",
		"<a>\xa9</a>",
		"<a b=\"\xff\"/>",
		/* A surrogate, and past the last character */
		"<a>\xed\xa0\x80</a>",
		"<a>\xf4\x90\x80\x80</a>",
		/* Longer than needed */
		"<a>\xc0\xbc</a>",
		"<a>\xc1\xbf</a>",
		"<a>\xe0\x80\xbc</a>",
		"<a>\xe0\x9f\xbf</a>",
		"<a>\xf0\x80\x80\xbc</a>",
		"<a>\xf0\x8f\xbf\xbd</a>",
		"<a b=\"\xc0\xa2\"/>",
		"<a>\xf8\x80\x80\x80\xbc</a>",
		"<a b=\"\xfc\x80\x80\x80\x80\xa2\"/>",
		"<\xc1\xa1/>",
	};
	/* The first and the last character of each length */
	const char *shortest[] = {
		"\x7f",
		"\xc2\x80",
		"\xdf\xbf",
		"\xe0\xa0\x80",
		"\xef\xbf\xbd",
		"\xf0\x90\x80\x80",
		"\xf4\x8f\xbf\xbf",
	};
	char xml[32];

	for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		if (check_rc(invalid[i], IXML_FAILED))
			return 1;
	}
	for (i = 0; i < sizeof(shortest) / sizeof(shortest[0]); i++) {
		sprintf(xml, "<a>%s</a>", shortest[i]);
		if (check_text(xml, shortest[i]))
			return 1;
	}

	/* The relaxed parser replaces each octet of an invalid sequence. */
	ixmlRelaxParser('?');
	if (check_text("<a>x\xc0\xbcy</a>", "x??y"))
		return 1;
	ixmlRelaxParser(0);

	return 0;
}
