/* Regression test for GHSA-qp25-6m74-phgm (ixmlDocument_getElementById).
 *
 * ixmlDocument_getElementById() in ixml/src/document.c recurses on firstChild
 * and nextSibling without a depth limit, the same shape GHSA-25cx-xv8x-j247
 * removed from five other traversal functions. A deeply nested document from
 * a UPnP peer overflows the stack when an application looks up an element in
 * it. The fix must replace the recursion with an iterative traversal.
 *
 * The only match is the innermost element, so the lookup must descend through
 * every level, and it must still find it. A miss walks the whole tree too. */

#include "poc_ghsa_qp25.h"

struct lookup
{
	IXML_Document *doc;
	IXML_Element *found;
	IXML_Element *missing;
};

static void *lookup(void *arg)
{
	struct lookup *l = arg;

	l->found = ixmlDocument_getElementById(l->doc, "b");
	l->missing = ixmlDocument_getElementById(l->doc, "nonexistent");
	return NULL;
}

int main(void);

int main(void)
{
	struct lookup l = {NULL, NULL, NULL};
	int ret = 0;

	l.doc = qp25_nested_document("<b/>");
	if (!l.doc)
		return 1;
	if (run_on_small_stack(lookup, &l) != 0)
		ret = 1;
	else if (!l.found ||
		 strcmp(ixmlElement_getTagName(l.found), "b") != 0 || l.missing)
		ret = 1;
	ixmlDocument_free(l.doc);
	return ret;
}
