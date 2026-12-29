/*******************************************************************************
 *
 * Copyright (c) 2000-2003 Intel Corporation
 * All rights reserved.
 * Copyright (c) 2012 France Telecom All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * - Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 * - Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 * - Neither name of Intel Corporation nor the names of its contributors
 * may be used to endorse or promote products derived from this software
 * without specific prior written permission.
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
 ******************************************************************************/

/*!
 * \file
 *
 * Purpose: This file contains functions for copying strings based on
 * different options.
 */

#include "upnp.h"
#include "upnputil.h"

#include <string.h>

#include "posix_overwrites.h" // IWYU pragma: keep

void linecopy(char dest[LINE_SIZE], const char *src)
{
	strncpy(dest, src, LINE_SIZE - (size_t)1);
	/* null-terminate if len(src) >= LINE_SIZE. */
	dest[LINE_SIZE - 1] = '\0';
}

void namecopy(char dest[NAME_SIZE], const char *src)
{
	strncpy(dest, src, NAME_SIZE - (size_t)1);
	/* null-terminate if len(src) >= NAME_SIZE. */
	dest[NAME_SIZE - 1] = '\0';
}

void linecopylen(char dest[LINE_SIZE], const char *src, size_t srclen)
{
	size_t len;

	len = srclen < (LINE_SIZE - (size_t)1) ? srclen
					       : (LINE_SIZE - (size_t)1);
	strncpy(dest, src, len);
	dest[len] = '\0';
}

/*!
 * \brief Return 1 if c may appear in an XML name, 0 otherwise.
 *
 * The ASCII characters XML 1.0 allows in a Name, and nothing else. A byte
 * above 127 is left to the XML parser: no byte of a multi-byte character can
 * end a tag, which is what this is about.
 */
static int is_name_byte(
	/*! [in] Byte to check. */
	int c,
	/*! [in] 1 for the first byte of the name, 0 for the rest. */
	int first)
{
	if (c > 127)
		return 1;
	if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
		c == ':')
		return 1;
	if (!first && ((c >= '0' && c <= '9') || c == '-' || c == '.'))
		return 1;

	return 0;
}

int is_valid_xml_name(const char *name)
{
	const unsigned char *s = (const unsigned char *)name;
	size_t i;

	if (!s || !s[0])
		return 0;
	for (i = (size_t)0; s[i] != '\0'; i++) {
		if (!is_name_byte(s[i], i == (size_t)0))
			return 0;
	}

	return 1;
}

int is_rfc1918_addr(struct in_addr addr)
{
	uint32_t a = ntohl(addr.s_addr);
	/* 10.0.0.0/8 */
	if ((a & 0xFF000000u) == 0x0A000000u)
		return 1;
	/* 172.16.0.0/12 */
	if ((a & 0xFFF00000u) == 0xAC100000u)
		return 1;
	/* 192.168.0.0/16 */
	if ((a & 0xFFFF0000u) == 0xC0A80000u)
		return 1;
	return 0;
}
