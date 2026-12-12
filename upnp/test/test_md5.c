/*
 * MD5 test vectors from RFC 1321, appendix A.5.
 *
 * MD5Transform() chose between a memcpy() of the block and a portable
 * little-endian read with "#if BYTE_ORDER == LITTLE_ENDIAN", but md5.c did
 * not include anything that defines those macros, so the test was always
 * true and the digest was wrong on big-endian hosts. On a little-endian host
 * this test passes either way; it guards the digest on big-endian CI or
 * cross builds.
 */

#include "md5.h"

#include <stdio.h>
#include <string.h>

static const struct
{
	const char *input;
	const char *digest;
} vectors[] = {
	{"", "d41d8cd98f00b204e9800998ecf8427e"},
	{"a", "0cc175b9c0f1b6a831c399e269772661"},
	{"abc", "900150983cd24fb0d6963f7d28e17f72"},
	{"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
	{"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b"},
	{"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789",
		"d174ab98d277d9f5a5611c2c9f419d9f"},
	{"1234567890123456789012345678901234567890123456789012345678901234"
	 "5678901234567890",
		"57edf4a22be3c955ac49da2e2107b67a"},
};

int main(void)
{
	size_t i;
	int j;
	int failed = 0;

	for (i = 0; i < sizeof(vectors) / sizeof(vectors[0]); i++) {
		MD5_CTX ctx;
		uint8_t digest[MD5_DIGEST_LENGTH];
		char hex[2 * MD5_DIGEST_LENGTH + 1];

		MD5Init(&ctx);
		MD5Update(&ctx, vectors[i].input, strlen(vectors[i].input));
		MD5Final(digest, &ctx);
		for (j = 0; j < MD5_DIGEST_LENGTH; j++) {
			snprintf(hex + 2 * j, 3, "%02x", digest[j]);
		}
		if (strcmp(hex, vectors[i].digest) != 0) {
			printf("FAIL: MD5(\"%s\") = %s, expected %s\n",
				vectors[i].input,
				hex,
				vectors[i].digest);
			failed = 1;
		}
	}
	if (failed) {
		return 1;
	}
	printf("PASS\n");

	return 0;
}
