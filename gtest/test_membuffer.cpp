// membuffer_set_size() grew the buffer by MEMBUF_DEF_SIZE_INC (5 bytes) or
// the requested difference, whichever was larger, so a buffer built by many
// small appends was reallocated O(n) times. That is quadratic whenever
// realloc() cannot grow the block in place and copies it (ThreadSanitizer,
// musl, many embedded allocators). ixml_membuf had the same policy, see
// PR #703.
//
// The test appends one byte at a time and counts how often the capacity
// changes, that is how many times the buffer was reallocated.

#include "gtest/gtest.h"

extern "C" {
#include "membuffer.h"
}

TEST(MembufferTestSuite, grows_geometrically)
{
	const size_t n = 100000;
	membuffer m;
	size_t capacity;
	int reallocs = 0;

	membuffer_init(&m);
	capacity = m.capacity;
	for (size_t i = 0; i < n; i++) {
		char c = static_cast<char>('a' + i % 26);

		ASSERT_EQ(membuffer_append(&m, &c, 1), 0);
		if (m.capacity != capacity) {
			reallocs++;
			capacity = m.capacity;
		}
	}
	ASSERT_EQ(m.length, n);
	EXPECT_GE(m.capacity, n);
	EXPECT_EQ(m.buf[n - 1], static_cast<char>('a' + (n - 1) % 26));
	EXPECT_EQ(m.buf[n], '\0');
	// Doubling needs about log2(n / MEMBUF_DEF_SIZE_INC), 15 for 100 000
	// bytes; growing by 5 bytes needed 20 000.
	EXPECT_LT(reallocs, 64)
		<< reallocs << " reallocs for " << n << " one-byte appends";
	membuffer_destroy(&m);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
