
#include "config.h"
#if EXCLUDE_SOAP == 0

	#include "soaplib.h"
	#include "upnp.h"

const char *ContentTypeHeader = "Content-Type: text/xml; charset=\"utf-8\"\r\n";

int soap_append_xml_escaped(
	/*! [in,out] Buffer to append to. */
	membuffer *out,
	/*! [in] Text to escape. */
	const char *text)
{
	const char *entity;
	int rc;

	for (; *text; ++text) {
		switch (*text) {
		case '<':
			entity = "&lt;";
			break;
		case '>':
			entity = "&gt;";
			break;
		case '&':
			entity = "&amp;";
			break;
		case '\'':
			entity = "&apos;";
			break;
		case '"':
			entity = "&quot;";
			break;
		default:
			entity = NULL;
			break;
		}
		if (entity)
			rc = membuffer_append_str(out, entity);
		else
			rc = membuffer_append(out, text, (size_t)1);
		if (rc != 0)
			return UPNP_E_OUTOF_MEMORY;
	}

	return 0;
}

#endif /* EXCLUDE_SOAP */
