/* Regression test for GHSA-25cx-xv8x-j247.
 *
 * ixmlPrintDomTreeRecursive() in ixml/src/ixml.c recurses on firstChild and
 * nextSibling without a depth limit.  A deeply nested document triggers a
 * stack overflow when serialised via ixmlPrintDocument() or ixmlPrintNode().
 * The fix must replace the recursion with an iterative traversal. The call
 * under test runs on a small stack (small_stack.h), where 100 000 levels
 * overflow any recursive version. */

#include "ixml.h"
#include "small_stack.h"

#include <stdlib.h>
#include <string.h>

#define NESTING_DEPTH 100000

static void *print(void *doc)
{
	/* ixmlPrintDocument calls ixmlPrintDomTree -> ixmlPrintDomTreeRecursive
	 */
	DOMString s = ixmlPrintDocument(doc);
	ixmlFreeDOMString(s);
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

	rc = run_on_small_stack(print, doc);

	ixmlDocument_free(doc);
	return rc != 0;
}
