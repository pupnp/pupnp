/* Regression test for GHSA-25cx-xv8x-j247.
 *
 * ixmlNode_cloneNodeTreeRecursive() in ixml/src/node.c recurses on firstChild
 * and nextSibling without a depth limit.  A deeply nested document triggers a
 * stack overflow when ixmlNode_cloneNode() is called with deep=1.  The fix
 * must replace the recursion with an iterative traversal. The call under test
 * runs on a small stack (small_stack.h), where 100 000 levels overflow any
 * recursive version. */

#include "ixml.h"
#include "small_stack.h"

#include <stdlib.h>
#include <string.h>

#define NESTING_DEPTH 100000

static void *clone(void *doc)
{
	/* Deep clone recurses into ixmlNode_cloneNodeTreeRecursive for each
	 * level of the element tree. */
	IXML_Node *copy = ixmlNode_cloneNode(doc, 1);
	ixmlDocument_free((IXML_Document *)copy);
	return NULL;
}

int main(void);

int main(void)
{
	size_t len = (size_t)3 * NESTING_DEPTH + (size_t)4 * NESTING_DEPTH;
	char *buf = malloc(len + 1);
	if (!buf)
		return 1;
	char *p = buf;
	for (int i = 0; i < NESTING_DEPTH; i++) {
		memcpy(p, "<a>", 3);
		p += 3;
	}
	for (int i = 0; i < NESTING_DEPTH; i++) {
		memcpy(p, "</a>", 4);
		p += 4;
	}
	*p = '\0';

	IXML_Document *doc = NULL;
	int rc = ixmlParseBufferEx(buf, &doc);
	free(buf);
	if (rc != IXML_SUCCESS || !doc)
		return 1;

	rc = run_on_small_stack(clone, doc);

	ixmlDocument_free(doc);
	return rc != 0;
}
