/* test_gena_delivery_prefix.c
 *
 * Regression test: gena_validate_delivery_urls() must not accept an
 * arbitrary IPv6 delivery URL when the interface prefix length is unknown.
 *
 * The CallStranger fix (CVE-2020-12695) keeps a GENA subscriber from
 * pointing event notifications at a host outside the local network. For
 * IPv6 it compared the delivery address against the interface address over
 * if_prefix / 8 bytes, where if_prefix is gIF_IPV6_PREFIX_LENGTH for a
 * link-local delivery address and gIF_IPV6_ULA_GUA_PREFIX_LENGTH otherwise.
 * Both start at zero and stay there when the platform reports no netmask
 * for the address (UpnpComputeIpv6PrefixLength() returns 0 for a NULL
 * netmask, and the Windows branch of UpnpGetIfInfo() never sets either).
 * memcmp() over zero bytes returns 0, so every address matched and the
 * subscriber could have the device deliver its events anywhere.
 *
 * The test drives the function directly with the interface globals set, so
 * it does not depend on what the host's own interfaces look like.
 */

#include "sock.h"
#include "upnpapi.h"
#include "uri.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Internal to the library and not declared in a header. */
int gena_validate_delivery_urls(SOCKINFO *info, URL_list *url_list);

struct prefix_case
{
	const char *name;
	const char *iface_lla;
	unsigned lla_prefix;
	const char *iface_ula_gua;
	unsigned ula_gua_prefix;
	const char *delivery;
	int expected;
};

static const struct prefix_case cases[] = {
	/* The defect: no ULA or GUA prefix, so any address was accepted. */
	{"unknown ula prefix, global delivery",
		"fe80::1",
		64,
		"fd00:1234:5678:9abc::1",
		0,
		"2606:4700:4700::1111",
		-1},
	/* The same for a link-local delivery address and the LLA prefix. */
	{"unknown lla prefix, link-local delivery",
		"fe80::1",
		0,
		"fd00:1234:5678:9abc::1",
		64,
		"fe80::dead:beef",
		-1},
	/* A known prefix must keep working, in both directions. */
	{"known ula prefix, delivery on it",
		"fe80::1",
		64,
		"fd00:1234:5678:9abc::1",
		64,
		"fd00:1234:5678:9abc::99",
		0},
	{"known ula prefix, global delivery",
		"fe80::1",
		64,
		"fd00:1234:5678:9abc::1",
		64,
		"2606:4700:4700::1111",
		-1},
	{"known lla prefix, link-local delivery",
		"fe80::1",
		64,
		"fd00:1234:5678:9abc::1",
		64,
		"fe80::2",
		0},
};

static int run_case(const struct prefix_case *c)
{
	SOCKINFO info;
	URL_list url_list;
	uri_type parsed;
	struct sockaddr_in6 *delivery;
	int got;

	memset(&info, 0, sizeof(info));
	memset(&parsed, 0, sizeof(parsed));
	memset(&url_list, 0, sizeof(url_list));

	strncpy(gIF_IPV6, c->iface_lla, sizeof(gIF_IPV6) - 1);
	gIF_IPV6[sizeof(gIF_IPV6) - 1] = 0;
	gIF_IPV6_PREFIX_LENGTH = c->lla_prefix;
	strncpy(gIF_IPV6_ULA_GUA,
		c->iface_ula_gua,
		sizeof(gIF_IPV6_ULA_GUA) - 1);
	gIF_IPV6_ULA_GUA[sizeof(gIF_IPV6_ULA_GUA) - 1] = 0;
	gIF_IPV6_ULA_GUA_PREFIX_LENGTH = c->ula_gua_prefix;

	info.foreign_sockaddr.ss_family = AF_INET6;

	delivery = (struct sockaddr_in6 *)&parsed.hostport.IPaddress;
	delivery->sin6_family = AF_INET6;
	if (inet_pton(AF_INET6, c->delivery, &delivery->sin6_addr) != 1) {
		fprintf(stderr,
			"%s: inet_pton(%s) failed\n",
			c->name,
			c->delivery);
		return 1;
	}
	url_list.size = 1;
	url_list.parsedURLs = &parsed;

	got = gena_validate_delivery_urls(&info, &url_list);
	if (got != c->expected) {
		fprintf(stderr,
			"%s: delivery %s: expected %d, got %d\n",
			c->name,
			c->delivery,
			c->expected,
			got);
		return 1;
	}
	printf("ok: %s\n", c->name);
	return 0;
}

int main(void)
{
	size_t i;
	int failures = 0;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		failures += run_case(&cases[i]);
	}
	if (failures) {
		fprintf(stderr, "%d case(s) failed\n", failures);
		return EXIT_FAILURE;
	}
	printf("all %u cases passed\n",
		(unsigned)(sizeof(cases) / sizeof(cases[0])));
	return EXIT_SUCCESS;
}
