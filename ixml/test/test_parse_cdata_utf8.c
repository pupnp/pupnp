/*
 * Regression test: characters outside ASCII in a CDATA section.
 *
 * Parser_processCDSect() checked the octets of the section one by one, as a
 * char. Where char is signed, it rejected every document with a non-ASCII
 * character in a CDATA section, and elsewhere it accepted any octet.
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

/* Parses xml and compares the CDATA section in the root element to expected. */
static int check_cdata(const char *xml, const char *expected)
{
	IXML_Document *doc = NULL;
	IXML_Node *node;

	CHECK(ixmlParseBufferEx(xml, &doc) == IXML_SUCCESS);
	node = ixmlNode_getFirstChild((IXML_Node *)doc);
	node = ixmlNode_getFirstChild(node);
	CHECK(node);
	CHECK(ixmlNode_getNodeType(node) == eCDATA_SECTION_NODE);
	CHECK(!strcmp(ixmlNode_getNodeValue(node), expected));
	ixmlDocument_free(doc);

	return 0;
}

static int check_error(const char *xml)
{
	IXML_Document *doc = NULL;

	CHECK(ixmlParseBufferEx(xml, &doc) != IXML_SUCCESS);
	CHECK(!doc);

	return 0;
}

int main(void)
{
	if (check_cdata("<a><![CDATA[caf\xc3\xa9 \xe6\xbc\xa2 "
			"\xf0\x9f\x98\x80]]></a>",
		    "caf\xc3\xa9 \xe6\xbc\xa2 \xf0\x9f\x98\x80"))
		return 1;
	/* References are not expanded in a CDATA section. */
	if (check_cdata(
		    "<a><![CDATA[<b>&amp;&#65;&x]]]></a>", "<b>&amp;&#65;&x]"))
		return 1;

	/* Not UTF-8, and a control character */
	if (check_error("<a><![CDATA[caf\xe9]]></a>"))
		return 1;
	if (check_error("<a><![CDATA[x\xc3]]></a>"))
		return 1;
	if (check_error("<a><![CDATA[x\x01]]></a>"))
		return 1;
	if (check_error("<a><![CDATA[caf\xc3\xa9</a>"))
		return 1;

	/* The relaxed parser replaces them, as it does in text. */
	ixmlRelaxParser('?');
	if (check_cdata("<a><![CDATA[caf\xe9 \x01 \xc3\xa9]]></a>",
		    "caf? ? \xc3\xa9"))
		return 1;
	ixmlRelaxParser(0);

	return 0;
}
