/* -*- Mode: C; tab-width: 8; indent-tabs-mode: t; c-basic-offset: 8 -*- */
/**************************************************************************
 *
 * Copyright (c) 2026 The pupnp contributors
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * * Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 * * Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL INTEL OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 **************************************************************************/

/*!
 * \file
 * \brief The names the library writes into the XML it generates.
 *
 * A state variable or argument name becomes an element name, where nothing
 * escapes it. UpnpAddToAction(), UpnpMakeAction(), UpnpCreatePropertySet(),
 * UpnpAddToPropertySet() and the property set of UpnpNotify() and
 * UpnpAcceptSubscription() took the name as it was, so a name holding
 * markup wrote that markup into the document or the event.
 *
 * Every name below that is not an XML name must be refused, and every name
 * that is one must still be taken and give a document that parses.
 */

#include "upnp.h"
#include "upnptools.h"

#include "ixml.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(UPNP_HAVE_DEVICE) && defined(UPNP_HAVE_GENA) && \
	defined(UPNP_HAVE_TOOLS)

	#define TEST_UDN "uuid:7a110000-0000-4000-8000-000000000001"
	#define TEST_SERVICE_ID "urn:upnp-org:serviceId:Basic"
	#define TEST_SERVICE_TYPE "urn:schemas-upnp-org:service:Basic:1"

static const char DEVICE_DESC[] =
	"<?xml version=\"1.0\"?>"
	"<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
	"<specVersion><major>1</major><minor>0</minor></specVersion>"
	"<device>"
	"<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>"
	"<friendlyName>xml names</friendlyName>"
	"<manufacturer>Test</manufacturer>"
	"<modelName>Test</modelName>"
	"<UDN>" TEST_UDN "</UDN>"
	"<serviceList><service>"
	"<serviceType>" TEST_SERVICE_TYPE "</serviceType>"
	"<serviceId>" TEST_SERVICE_ID "</serviceId>"
	"<SCPDURL>/scpd.xml</SCPDURL>"
	"<controlURL>/control/names</controlURL>"
	"<eventSubURL>/event/names</eventSubURL>"
	"</service></serviceList>"
	"</device>"
	"</root>";

/* Names that are not XML names: each one ends the element it opens, or
 * carries markup of its own. */
static const char *const bad_names[] = {"A><e>x</e><B",
	"A xmlns:z=\"u\" z:a=\"1\"",
	"A&B",
	"A/>",
	"A B",
	"1Bad",
	""};

/* Names a device may legitimately event or send an argument under. */
static const char *const good_names[] = {
	"LastChange", "e:Prop", "_x", "A-1.b_c"};

	#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

static int failures;

static void fail(const char *what, const char *name)
{
	fprintf(stderr, "FAIL: %s with name \"%s\"\n", what, name);
	++failures;
}

/* The document the library built must still be XML. */
static int document_parses(IXML_Document *doc)
{
	IXML_Document *again = NULL;
	char *text = ixmlPrintDocument(doc);
	int ok;

	if (text == NULL) {
		return 0;
	}
	ok = ixmlParseBufferEx(text, &again) == IXML_SUCCESS;
	if (!ok) {
		fprintf(stderr, "  does not parse: %s\n", text);
	}
	ixmlFreeDOMString(text);
	ixmlDocument_free(again);

	return ok;
}

static int device_callback(Upnp_EventType t, void *e, void *c)
{
	(void)t;
	(void)e;
	(void)c;

	return 0;
}

static void check_tools(const char *name, int valid)
{
	IXML_Document *doc = NULL;
	int rc;

	rc = UpnpAddToPropertySet(&doc, name, "v");
	if (valid) {
		if (rc != UPNP_E_SUCCESS || doc == NULL ||
			!document_parses(doc)) {
			fail("UpnpAddToPropertySet refused a valid name", name);
		}
	} else if (rc == UPNP_E_SUCCESS) {
		fail("UpnpAddToPropertySet took the name", name);
		document_parses(doc);
	}
	ixmlDocument_free(doc);

	doc = UpnpCreatePropertySet(1, name, "v");
	if (valid) {
		if (doc == NULL || !document_parses(doc)) {
			fail("UpnpCreatePropertySet refused a valid name",
				name);
		}
	} else if (doc != NULL) {
		fail("UpnpCreatePropertySet took the name", name);
		document_parses(doc);
	}
	ixmlDocument_free(doc);

	doc = NULL;
	rc = UpnpAddToAction(&doc, "Act", TEST_SERVICE_TYPE, name, "v");
	if (valid) {
		if (rc != UPNP_E_SUCCESS || doc == NULL ||
			!document_parses(doc)) {
			fail("UpnpAddToAction refused a valid name", name);
		}
	} else if (rc == UPNP_E_SUCCESS) {
		fail("UpnpAddToAction took the name", name);
		document_parses(doc);
	}
	ixmlDocument_free(doc);

	doc = UpnpMakeAction("Act", TEST_SERVICE_TYPE, 1, name, "v");
	if (valid) {
		if (doc == NULL || !document_parses(doc)) {
			fail("UpnpMakeAction refused a valid name", name);
		}
	} else if (doc != NULL) {
		fail("UpnpMakeAction took the name", name);
		document_parses(doc);
	}
	ixmlDocument_free(doc);
}

static void check_notify(UpnpDevice_Handle handle, const char *name, int valid)
{
	const char *names[1];
	const char *values[1];
	int rc;

	names[0] = name;
	values[0] = "v";
	rc = UpnpNotify(handle, TEST_UDN, TEST_SERVICE_ID, names, values, 1);
	if (valid) {
		if (rc == UPNP_E_INVALID_PARAM) {
			fail("UpnpNotify refused a valid name", name);
		}
	} else if (rc != UPNP_E_INVALID_PARAM) {
		fail("UpnpNotify took the name", name);
	}
}

int main(void)
{
	UpnpDevice_Handle handle = -1;
	size_t i;
	int rc;

	for (i = 0; i < ARRAY_LEN(good_names); i++) {
		check_tools(good_names[i], 1);
	}
	for (i = 0; i < ARRAY_LEN(bad_names); i++) {
		check_tools(bad_names[i], 0);
	}

	rc = UpnpInit2(NULL, 0);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr,
			"UpnpInit2 failed (%d); skipping the event part (no "
			"network?)\n",
			rc);
		return failures ? EXIT_FAILURE : EXIT_SUCCESS;
	}
	rc = UpnpRegisterRootDevice2(UPNPREG_BUF_DESC,
		DEVICE_DESC,
		sizeof(DEVICE_DESC) - 1,
		1,
		device_callback,
		NULL,
		&handle);
	if (rc != UPNP_E_SUCCESS) {
		fprintf(stderr,
			"UpnpRegisterRootDevice2 failed (%d); skipping the "
			"event part\n",
			rc);
		UpnpFinish();
		return failures ? EXIT_FAILURE : EXIT_SUCCESS;
	}
	for (i = 0; i < ARRAY_LEN(good_names); i++) {
		check_notify(handle, good_names[i], 1);
	}
	for (i = 0; i < ARRAY_LEN(bad_names); i++) {
		check_notify(handle, bad_names[i], 0);
	}
	UpnpUnRegisterRootDevice(handle);
	UpnpFinish();

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);

		return EXIT_FAILURE;
	}
	puts("PASS: names that are not XML names are refused");

	return EXIT_SUCCESS;
}

#else /* device, GENA and tools */

int main(void)
{
	puts("SKIP: needs the device, GENA and tools APIs.");

	return EXIT_SUCCESS;
}

#endif
