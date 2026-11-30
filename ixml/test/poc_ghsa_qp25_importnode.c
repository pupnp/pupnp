/* Regression test for GHSA-qp25-6m74-phgm (ixmlDocument_importNode).
 *
 * ixmlDocument_importNode() clones the node iteratively, then calls
 * ixmlDocument_setOwnerDocument() in ixml/src/document.c, which recurses on
 * firstChild and nextSibling without a depth limit. A deep import of a deeply
 * nested subtree overflows the stack. The fix must replace the recursion with
 * an iterative traversal.
 *
 * Every node of the imported copy must belong to the target document. */

#include "poc_ghsa_qp25.h"

struct import
{
	IXML_Document *dst;
	IXML_Node *node;
	IXML_Node *copy;
	int rc;
};

static void *import(void *arg)
{
	struct import *im = arg;

	im->rc = ixmlDocument_importNode(im->dst, im->node, 1, &im->copy);
	return NULL;
}

int main(void);

int main(void)
{
	struct import im = {NULL, NULL, NULL, IXML_FAILED};
	IXML_Document *src = qp25_nested_document("");
	int ret = 0;

	if (!src)
		return 1;
	if (ixmlParseBufferEx("<r/>", &im.dst) != IXML_SUCCESS) {
		ixmlDocument_free(src);
		return 1;
	}
	im.node = ixmlNode_getFirstChild((IXML_Node *)src);
	if (run_on_small_stack(import, &im) != 0 || im.rc != IXML_SUCCESS ||
		!im.copy) {
		ret = 1;
	} else {
		/* Walk the copy iteratively to avoid any recursion in the test.
		 */
		int depth = 0;
		IXML_Node *n;

		for (n = im.copy; n; n = ixmlNode_getFirstChild(n)) {
			if (ixmlNode_getOwnerDocument(n) != im.dst)
				ret = 1;
			depth++;
		}
		if (depth != QP25_NESTING_DEPTH)
			ret = 1;
	}
	ixmlNode_free(im.copy);
	ixmlDocument_free(im.dst);
	ixmlDocument_free(src);
	return ret;
}
