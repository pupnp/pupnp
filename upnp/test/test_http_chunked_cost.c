/* test_http_chunked_cost.c
 *
 * Regression test for the quadratic cost of parsing a chunked entity.
 *
 * parser_parse_chunky_entity() and parser_parse_chunky_body() used to drop
 * the chunk-size line and the chunk's trailing CRLF with membuffer_delete(),
 * which memmoves everything still unparsed. With one delete per chunk the
 * cost of a message grows with (number of chunks) x (bytes buffered), so a
 * body split into many tiny chunks costs far more than the same body in one
 * chunk. The fix slides each chunk's data over the framing already dropped
 * and closes the resulting gap once, at the last chunk.
 *
 * This is a complexity bug: the message parses correctly either way, only too
 * slowly. So the test measures how the cost of the adversarial shape grows
 * when the chunk count grows fourfold. A linear parser stays near 4, the
 * quadratic one reaches 16 and more. Absolute times vary with the machine
 * and the build type; the ratio does not.
 *
 * The entity bytes are checked too, over several chunk sizes and several
 * feed granularities, because the fix moves entity data inside the buffer.
 *
 * The framing dropped must not stay in the buffer until the last chunk
 * either: a chunk-size line may carry a long extension, which no limit on the
 * entity counts, so many small chunks could hold far more memory than their
 * data.
 */

#include "httpparser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Chunk counts of the two measured runs. Both bodies stay below the default
 * UpnpSetMaxContentLength() limit, which counts chunk data only. */
#define SMALL_CHUNKS 8000
#define LARGE_CHUNKS (4 * SMALL_CHUNKS)

/* Linear is 4.0 here; leave room for a noisy machine but stay far below the
 * quadratic 16. */
#define MAX_RATIO 8.0

/* Repeat each measurement until at least this much CPU time has elapsed, so
 * that a coarse clock() (15 ms ticks on Windows) does not dominate. */
#define MIN_CLOCKS (CLOCKS_PER_SEC / 10)

/* Chunks of one byte with a long extension, for the memory check: 400 KB of
 * framing for 200 bytes of data. */
#define EXT_CHUNKS 200
#define EXT_LEN 2000
/* The headers, the data and a few chunk-size lines fit easily. */
#define MAX_BUFFERED 16384

static const char REQUEST_HEAD[] = "NOTIFY /evt HTTP/1.1\r\n"
				   "HOST: 127.0.0.1:49152\r\n"
				   "TRANSFER-ENCODING: chunked\r\n"
				   "\r\n";

/* Build a chunked NOTIFY whose body is data_len bytes of a known pattern,
 * split into chunks of chunk_len bytes. Returns the message and stores its
 * length in *msg_len; *body receives the expected entity. */
static char *make_request(
	size_t data_len, size_t chunk_len, size_t *msg_len, char **body)
{
	size_t chunks = (data_len + chunk_len - 1) / chunk_len;
	size_t cap = sizeof REQUEST_HEAD + data_len + chunks * 24 + 32;
	char *msg = malloc(cap);
	char *expected = malloc(data_len + 1);
	char *p = msg;
	size_t off;
	size_t i;

	if (!msg || !expected) {
		free(msg);
		free(expected);
		return NULL;
	}
	for (i = 0; i < data_len; i++) {
		expected[i] = (char)('a' + (i % 26));
	}
	expected[data_len] = '\0';
	memcpy(p, REQUEST_HEAD, sizeof REQUEST_HEAD - 1);
	p += sizeof REQUEST_HEAD - 1;
	for (off = 0; off < data_len; off += chunk_len) {
		size_t n =
			data_len - off < chunk_len ? data_len - off : chunk_len;
		p += sprintf(p, "%lx\r\n", (unsigned long)n);
		memcpy(p, expected + off, n);
		p += n;
		*p++ = '\r';
		*p++ = '\n';
	}
	memcpy(p, "0\r\n\r\n", 5);
	p += 5;
	*msg_len = (size_t)(p - msg);
	*body = expected;
	return msg;
}

/* Feed msg to a fresh parser in blocks of block bytes. Returns 0 when the
 * message parses and its entity matches body, 1 otherwise. */
static int parse_once(const char *msg,
	size_t msg_len,
	size_t block,
	const char *body,
	size_t body_len)
{
	http_parser_t parser;
	parse_status_t status = PARSE_INCOMPLETE;
	size_t off = 0;
	int failed = 0;

	parser_request_init(&parser);
	while (off < msg_len) {
		size_t n = msg_len - off < block ? msg_len - off : block;
		status = parser_append(&parser, msg + off, n);
		off += n;
		if (status == (parse_status_t)PARSE_SUCCESS ||
			status == (parse_status_t)PARSE_FAILURE ||
			status == (parse_status_t)PARSE_NO_MATCH) {
			break;
		}
	}
	if (status != (parse_status_t)PARSE_SUCCESS) {
		fprintf(stderr, "parse failed: status=%d\n", (int)status);
		failed = 1;
	} else if (parser.msg.entity.length != body_len ||
		   memcmp(parser.msg.entity.buf, body, body_len) != 0) {
		fprintf(stderr,
			"entity mismatch: got %lu bytes, want %lu\n",
			(unsigned long)parser.msg.entity.length,
			(unsigned long)body_len);
		failed = 1;
	}
	httpmsg_destroy(&parser.msg);
	return failed;
}

/* Average cost of parsing msg in one append, in clock() ticks. Negative when
 * the message does not parse. */
static double parse_cost(
	const char *msg, size_t msg_len, const char *body, size_t body_len)
{
	clock_t start = clock();
	clock_t elapsed;
	int runs = 0;

	do {
		if (parse_once(msg, msg_len, msg_len, body, body_len)) {
			return -1.0;
		}
		runs++;
		elapsed = clock() - start;
	} while (elapsed < MIN_CLOCKS);

	return (double)elapsed / runs;
}

/* The entity must come out intact whatever the chunk size and whatever the
 * read sizes the sender forces. */
static int check_entity(void)
{
	static const size_t chunk_sizes[] = {1, 2, 7, 64, 1000};
	static const size_t blocks[] = {1, 3, 64, 1024, 65536};
	size_t i;
	size_t j;
	int failed = 0;

	for (i = 0; i < sizeof chunk_sizes / sizeof chunk_sizes[0]; i++) {
		for (j = 0; j < sizeof blocks / sizeof blocks[0]; j++) {
			size_t msg_len;
			char *body;
			char *msg = make_request(
				3000, chunk_sizes[i], &msg_len, &body);
			if (!msg) {
				return 1;
			}
			if (parse_once(msg, msg_len, blocks[j], body, 3000)) {
				fprintf(stderr,
					"failed with chunk size %lu, block "
					"%lu\n",
					(unsigned long)chunk_sizes[i],
					(unsigned long)blocks[j]);
				failed = 1;
			}
			free(msg);
			free(body);
		}
	}
	return failed;
}

/* Parsing four times as many chunks must not cost much more than four times
 * as much. */
static int check_cost(void)
{
	size_t small_len;
	size_t large_len;
	char *small_body;
	char *large_body;
	char *small_msg =
		make_request(SMALL_CHUNKS, 1, &small_len, &small_body);
	char *large_msg =
		make_request(LARGE_CHUNKS, 1, &large_len, &large_body);
	double small_cost;
	double large_cost;
	double ratio;
	int failed = 1;

	if (!small_msg || !large_msg) {
		goto out;
	}
	small_cost = parse_cost(small_msg, small_len, small_body, SMALL_CHUNKS);
	large_cost = parse_cost(large_msg, large_len, large_body, LARGE_CHUNKS);
	if (small_cost <= 0 || large_cost < 0) {
		goto out;
	}
	ratio = large_cost / small_cost;
	printf("%d chunks: %.2f ms, %d chunks: %.2f ms, ratio %.1f (max "
	       "%.1f)\n",
		SMALL_CHUNKS,
		small_cost * 1000.0 / CLOCKS_PER_SEC,
		LARGE_CHUNKS,
		large_cost * 1000.0 / CLOCKS_PER_SEC,
		ratio,
		MAX_RATIO);
	failed = ratio > MAX_RATIO;

out:
	free(small_msg);
	free(large_msg);
	free(small_body);
	free(large_body);
	return failed;
}

/* The buffer must not keep the framing of the chunks already parsed. */
static int check_memory(void)
{
	static const size_t blocks[] = {1, 1000, 4096, 65536};
	size_t cap = sizeof REQUEST_HEAD + EXT_CHUNKS * (EXT_LEN + 16) + 16;
	char *msg = malloc(cap);
	char *p = msg;
	size_t msg_len;
	size_t i;
	int failed = 0;

	if (!msg) {
		return 1;
	}
	memcpy(p, REQUEST_HEAD, sizeof REQUEST_HEAD - 1);
	p += sizeof REQUEST_HEAD - 1;
	for (i = 0; i < EXT_CHUNKS; i++) {
		memcpy(p, "1;", 2);
		p += 2;
		memset(p, 'x', EXT_LEN);
		p += EXT_LEN;
		memcpy(p, "\r\nZ\r\n", 5);
		p += 5;
	}
	memcpy(p, "0\r\n\r\n", 5);
	p += 5;
	msg_len = (size_t)(p - msg);
	for (i = 0; i < sizeof blocks / sizeof blocks[0]; i++) {
		http_parser_t parser;
		parse_status_t status = PARSE_INCOMPLETE;
		size_t peak = 0;
		size_t off = 0;

		parser_request_init(&parser);
		while (off < msg_len &&
			status != (parse_status_t)PARSE_SUCCESS &&
			status != (parse_status_t)PARSE_FAILURE) {
			size_t n = msg_len - off < blocks[i] ? msg_len - off
							     : blocks[i];

			status = parser_append(&parser, msg + off, n);
			off += n;
			if (parser.msg.msg.length > peak) {
				peak = parser.msg.msg.length;
			}
		}
		printf("block %lu: %lu bytes sent, at most %lu buffered (max "
		       "%d)\n",
			(unsigned long)blocks[i],
			(unsigned long)msg_len,
			(unsigned long)peak,
			MAX_BUFFERED);
		if (status != (parse_status_t)PARSE_SUCCESS ||
			parser.msg.entity.length != EXT_CHUNKS ||
			peak > MAX_BUFFERED) {
			fprintf(stderr,
				"memory check failed: status %d, entity %lu\n",
				(int)status,
				(unsigned long)parser.msg.entity.length);
			failed = 1;
		}
		httpmsg_destroy(&parser.msg);
	}
	free(msg);
	return failed;
}

int main(void)
{
	int failed = 0;

	failed |= check_entity();
	failed |= check_cost();
	failed |= check_memory();

	return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
