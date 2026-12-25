/*
 * Regression test: the owner document of cloned nodes.
 *
 * ixmlNode_cloneNode() returns nodes without an owner document, and
 * ixmlNode_appendChild() set it on the inserted node only. The descendants of
 * an inserted clone could not be changed: ixmlElement_setAttribute() on them
 * returned IXML_INVALID_PARAMETER and ixmlNode_appendChild() to them returned
 * IXML_WRONG_DOCUMENT_ERR. The attributes of cloned and imported elements had
 * neither owner document nor owner element, and a cloned document did not own
 * its nodes.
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

static const char xml[] = "<root><a x=\"1\"><b y=\"2\"/></a><z/></root>";

/* Checks that a, its attribute x and its first child can be changed. */
static int check_usable(IXML_Document *doc, IXML_Node *a)
{
	IXML_Element *ea = (IXML_Element *)a;
	IXML_Node *b = ixmlNode_getFirstChild(a);
	IXML_Element *other;
	IXML_Attr *x;
	IXML_Attr *removed = NULL;

	CHECK(b);
	CHECK(ixmlNode_getOwnerDocument(a) == doc);
	CHECK(ixmlNode_getOwnerDocument(b) == doc);
	CHECK(ixmlElement_setAttribute((IXML_Element *)b, "new", "v") ==
		IXML_SUCCESS);
	other = ixmlDocument_createElement(doc, "other");
	CHECK(other);
	CHECK(ixmlNode_appendChild(b, (IXML_Node *)other) == IXML_SUCCESS);

	x = ixmlElement_getAttributeNode(ea, "x");
	CHECK(x);
	CHECK(ixmlNode_getOwnerDocument((IXML_Node *)x) == doc);
	/* An attribute in use must not end up in two elements. */
	CHECK(ixmlElement_setAttributeNode(other, x, NULL) ==
		IXML_INUSE_ATTRIBUTE_ERR);
	CHECK(ixmlElement_removeAttributeNode(ea, x, &removed) == IXML_SUCCESS);
	CHECK(removed == x);
	CHECK(ixmlElement_setAttributeNode(ea, x, NULL) == IXML_SUCCESS);
	CHECK(!strcmp(ixmlElement_getAttribute(ea, "x"), "1"));

	return 0;
}

static int test_insert(void)
{
	IXML_Document *doc = ixmlParseBuffer(xml);
	IXML_Node *root = ixmlNode_getFirstChild((IXML_Node *)doc);
	IXML_Node *a = ixmlNode_getFirstChild(root);
	IXML_Node *z = ixmlNode_getNextSibling(a);
	IXML_Node *clone;

	clone = ixmlNode_cloneNode(a, 1);
	CHECK(clone);
	CHECK(ixmlNode_appendChild(root, clone) == IXML_SUCCESS);
	CHECK(check_usable(doc, clone) == 0);

	clone = ixmlNode_cloneNode(a, 1);
	CHECK(clone);
	CHECK(ixmlNode_insertBefore(root, clone, a) == IXML_SUCCESS);
	CHECK(ixmlNode_getFirstChild(root) == clone);
	CHECK(check_usable(doc, clone) == 0);

	clone = ixmlNode_cloneNode(a, 1);
	CHECK(clone);
	CHECK(ixmlNode_replaceChild(root, clone, z, NULL) == IXML_SUCCESS);
	CHECK(check_usable(doc, clone) == 0);

	ixmlDocument_free(doc);

	return 0;
}

/* A clone may be inserted in another document than that of its source. */
static int test_other_document(void)
{
	IXML_Document *doc = ixmlParseBuffer(xml);
	IXML_Document *dst = ixmlParseBuffer("<dst/>");
	IXML_Node *a = ixmlNode_getFirstChild(
		ixmlNode_getFirstChild((IXML_Node *)doc));
	IXML_Node *root = ixmlNode_getFirstChild((IXML_Node *)dst);
	IXML_Node *clone = ixmlNode_cloneNode(a, 1);
	IXML_Node *imported = NULL;

	CHECK(clone);
	CHECK(ixmlNode_appendChild(root, clone) == IXML_SUCCESS);
	CHECK(check_usable(dst, clone) == 0);

	CHECK(ixmlDocument_importNode(dst, a, 1, &imported) == IXML_SUCCESS);
	CHECK(check_usable(dst, imported) == 0);
	CHECK(ixmlNode_appendChild(root, imported) == IXML_SUCCESS);

	/* The source is not touched. */
	CHECK(check_usable(doc, a) == 0);
	CHECK(ixmlNode_appendChild(root, a) == IXML_WRONG_DOCUMENT_ERR);

	ixmlDocument_free(doc);
	ixmlDocument_free(dst);

	return 0;
}

static int test_attribute(void)
{
	IXML_Document *doc = ixmlParseBuffer(xml);
	IXML_Node *a = ixmlNode_getFirstChild(
		ixmlNode_getFirstChild((IXML_Node *)doc));
	IXML_Element *z = (IXML_Element *)ixmlNode_getNextSibling(a);
	IXML_Attr *x = ixmlElement_getAttributeNode((IXML_Element *)a, "x");
	IXML_Node *clone = ixmlNode_cloneNode((IXML_Node *)x, 1);

	CHECK(clone);
	CHECK(ixmlElement_setAttributeNode(z, (IXML_Attr *)clone, NULL) ==
		IXML_SUCCESS);
	CHECK(ixmlNode_getOwnerDocument(clone) == doc);
	CHECK(!strcmp(ixmlElement_getAttribute(z, "x"), "1"));
	ixmlDocument_free(doc);

	return 0;
}

static int test_document(void)
{
	IXML_Document *doc = ixmlParseBuffer(xml);
	IXML_Document *copy =
		(IXML_Document *)ixmlNode_cloneNode((IXML_Node *)doc, 1);

	CHECK(copy);
	ixmlDocument_free(doc);
	CHECK(ixmlNode_getOwnerDocument((IXML_Node *)copy) == copy);
	CHECK(check_usable(copy,
		      ixmlNode_getFirstChild(
			      ixmlNode_getFirstChild((IXML_Node *)copy))) == 0);
	ixmlDocument_free(copy);

	return 0;
}

int main(void)
{
	int err = 0;

	err |= test_insert();
	err |= test_other_document();
	err |= test_attribute();
	err |= test_document();
	if (!err)
		puts("test_node_clone_owner: PASS");

	return err;
}
