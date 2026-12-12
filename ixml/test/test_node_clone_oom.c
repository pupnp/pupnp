/*
 * Regression test: deep clone of an element running out of memory while it
 * copies a descendant.
 *
 * ixmlNode_cloneNodeTree() stored the result of cloning the children without
 * checking it, so when that failed it returned the element without its
 * children as if the clone had succeeded.
 *
 * The test replaces strdup() to make the copy of one element name fail, so it
 * is built only where a definition in the executable is the one the library
 * calls.
 */

#include "ixml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAIL_NAME "fail"

#define CHECK(cond) \
	do { \
		if (!(cond)) { \
			printf("FAIL line %d: %s\n", __LINE__, #cond); \
			fflush(stdout); \
			return 1; \
		} \
	} while (0)

/* Copies of FAIL_NAME counted so far, and which one fails (0: none). */
static int fail_name_copies;
static int fail_name_copy;

char *strdup(const char *s)
{
	size_t size = strlen(s) + 1;
	char *copy;

	if (!strcmp(s, FAIL_NAME) && ++fail_name_copies == fail_name_copy) {
		return NULL;
	}
	copy = malloc(size);
	if (copy) {
		memcpy(copy, s, size);
	}

	return copy;
}

static void fail_copy(int n)
{
	fail_name_copies = 0;
	fail_name_copy = n;
}

/* Deep-clones the root element of xml with the first copy of FAIL_NAME
 * failing: the clone must fail as a whole. */
static int check_clone_oom(const char *xml)
{
	IXML_Document *doc;
	IXML_Node *root;
	IXML_Node *clone;

	CHECK(ixmlParseBufferEx(xml, &doc) == IXML_SUCCESS);
	root = ixmlNode_getFirstChild((IXML_Node *)doc);
	CHECK(root != NULL);
	fail_copy(1);
	clone = ixmlNode_cloneNode(root, 1);
	CHECK(fail_name_copies >= 1);
	fail_copy(0);
	if (clone) {
		ixmlNode_free(clone);
	}
	ixmlDocument_free(doc);
	CHECK(clone == NULL);

	return 0;
}

/* Without a failure the same trees clone completely. */
static int check_clone_ok(const char *xml, const char *last)
{
	IXML_Document *doc;
	IXML_Node *clone;
	IXML_Node *child;

	CHECK(ixmlParseBufferEx(xml, &doc) == IXML_SUCCESS);
	clone = ixmlNode_cloneNode(ixmlNode_getFirstChild((IXML_Node *)doc), 1);
	ixmlDocument_free(doc);
	CHECK(clone != NULL);
	child = ixmlNode_getFirstChild(clone);
	while (child && ixmlNode_getFirstChild(child) &&
		ixmlNode_getNodeType(ixmlNode_getFirstChild(child)) ==
			eELEMENT_NODE) {
		child = ixmlNode_getFirstChild(child);
	}
	while (child && ixmlNode_getNextSibling(child)) {
		child = ixmlNode_getNextSibling(child);
	}
	CHECK(child != NULL);
	CHECK(!strcmp(ixmlNode_getNodeName(child), last));
	ixmlNode_free(clone);

	return 0;
}

int main(void)
{
	/* The failing child is a later sibling of the root's first child. */
	static const char siblings[] = "<root><a/><b/><fail/></root>";
	/* The failing node is deeper in the tree. */
	static const char nested[] = "<root><x><a/><b/><fail/></x></root>";

	if (check_clone_ok(siblings, FAIL_NAME) ||
		check_clone_ok(nested, FAIL_NAME) ||
		check_clone_oom(siblings) || check_clone_oom(nested)) {
		return 1;
	}
	printf("PASS\n");

	return 0;
}
