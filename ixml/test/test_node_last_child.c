/*
 * Regression test: ixmlNode_getLastChild() of a node without children.
 *
 * It returned the node itself instead of the documented NULL, so a loop
 * descending through the last children never ended.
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

int main(void)
{
	IXML_Document *doc = ixmlParseBuffer("<root><a/><b>text</b></root>");
	IXML_Node *root;
	IXML_Node *a;
	IXML_Node *b;
	IXML_Node *text;

	CHECK(doc);
	root = ixmlNode_getLastChild((IXML_Node *)doc);
	CHECK(root && !strcmp(ixmlNode_getNodeName(root), "root"));
	a = ixmlNode_getFirstChild(root);
	b = ixmlNode_getLastChild(root);
	CHECK(b && !strcmp(ixmlNode_getNodeName(b), "b"));
	text = ixmlNode_getLastChild(b);
	CHECK(text && text == ixmlNode_getFirstChild(b));

	CHECK(!ixmlNode_getLastChild(a));
	CHECK(!ixmlNode_getLastChild(text));
	CHECK(!ixmlNode_getLastChild(NULL));

	ixmlDocument_free(doc);
	puts("test_node_last_child: PASS");

	return 0;
}
