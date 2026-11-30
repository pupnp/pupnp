/* Shared helpers for the GHSA-qp25-6m74-phgm regression tests.
 *
 * The bug is unbounded recursion over a deeply nested document. A Release
 * build survives 1 000 000 levels on an 8 MiB stack, so the tests run the
 * call under test on a small stack (small_stack.h), where 100 000 levels
 * overflow any recursive version. */

#ifndef POC_GHSA_QP25_H
#define POC_GHSA_QP25_H

#include "ixml.h"
#include "small_stack.h"

#include <stdlib.h>
#include <string.h>

#define QP25_NESTING_DEPTH 100000

/* Parse QP25_NESTING_DEPTH nested <a> elements, with leaf (may be "") as the
 * content of the innermost one. */
static IXML_Document *qp25_nested_document(const char *leaf)
{
	size_t leaf_len = strlen(leaf);
	size_t len = (size_t)7 * QP25_NESTING_DEPTH + leaf_len;
	char *buf = malloc(len + 1);
	char *p = buf;
	IXML_Document *doc = NULL;
	int i;

	if (!buf)
		return NULL;
	for (i = 0; i < QP25_NESTING_DEPTH; i++) {
		memcpy(p, "<a>", 3);
		p += 3;
	}
	memcpy(p, leaf, leaf_len);
	p += leaf_len;
	for (i = 0; i < QP25_NESTING_DEPTH; i++) {
		memcpy(p, "</a>", 4);
		p += 4;
	}
	*p = '\0';
	if (ixmlParseBufferEx(buf, &doc) != IXML_SUCCESS)
		doc = NULL;
	free(buf);
	return doc;
}

#endif /* POC_GHSA_QP25_H */
