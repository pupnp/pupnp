// SearchByTarget() did not check the allocations of the search it records,
// so UpnpSearchAsync() dereferenced NULL when malloc() or strdup() failed.
// It also ignored the result of TimerThreadSchedule(): the search was added
// with an expiry that was never scheduled, so it stayed active until the
// client unregistered, the expiry argument leaked, and UpnpSearchAsync()
// returned success. A failed ListAddTail() of the search leaked it, and
// UpnpSearchAsync() returned success too.
//
// The executable is linked with -Wl,--wrap=malloc, --wrap=strdup,
// --wrap=ListAddTail and --wrap=TimerThreadSchedule, so those calls in
// libupnp go through the wrappers below, which fail one of them once on the
// test thread.

#include "upnp.h"
#include "gtest/gtest.h"
#include <cstddef>
#include <cstring>

extern "C" {
#include "LinkedList.h"
#include "TimerThread.h"
#include "config.h"
#include "ssdplib.h"

void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size);
char *__real_strdup(const char *s);
char *__wrap_strdup(const char *s);
ListNode *__real_ListAddTail(LinkedList *list, void *item);
ListNode *__wrap_ListAddTail(LinkedList *list, void *item);
int __real_TimerThreadSchedule(TimerThread *timer,
	time_t timeout,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id);
int __wrap_TimerThreadSchedule(TimerThread *timer,
	time_t timeout,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id);
}

namespace
{

const char kTarget[] = "urn:schemas-upnp-org:device:SearchOom:1";

enum class Fail
{
	None,
	SearchArg,
	Target,
	ExpArg,
	ListAdd,
	Schedule,
};

/* Only the test thread fails, the stack's own threads are left alone. */
thread_local Fail g_fail = Fail::None;
thread_local bool g_failed = false;
/* The expiry argument is allocated, and the search added to the list,
 * after the target is copied. */
thread_local bool g_target_copied = false;

void Arm(Fail what)
{
	g_fail = what;
	g_failed = false;
	g_target_copied = false;
}

void Fired()
{
	g_fail = Fail::None;
	g_failed = true;
}

} // namespace

void *__wrap_malloc(size_t size)
{
	if (g_fail == Fail::SearchArg && size == sizeof(SsdpSearchArg)) {
		Fired();
		return nullptr;
	}
	if (g_fail == Fail::ExpArg && g_target_copied &&
		size == sizeof(SsdpSearchExpArg)) {
		Fired();
		return nullptr;
	}

	return __real_malloc(size);
}

char *__wrap_strdup(const char *s)
{
	if (g_fail != Fail::None && s && strcmp(s, kTarget) == 0) {
		if (g_fail == Fail::Target) {
			Fired();
			return nullptr;
		}
		g_target_copied = true;
	}

	return __real_strdup(s);
}

ListNode *__wrap_ListAddTail(LinkedList *list, void *item)
{
	if (g_fail == Fail::ListAdd && g_target_copied) {
		Fired();
		return nullptr;
	}

	return __real_ListAddTail(list, item);
}

int __wrap_TimerThreadSchedule(TimerThread *timer,
	time_t timeout,
	TimeoutType type,
	ThreadPoolJob *job,
	Duration duration,
	int *id)
{
	if (g_fail == Fail::Schedule) {
		Fired();
		return EOUTOFMEM;
	}

	return __real_TimerThreadSchedule(
		timer, timeout, type, job, duration, id);
}

namespace
{

int ctrlpt_callback(Upnp_EventType, void *, void *) { return 0; }

class SearchOomTestSuite : public ::testing::Test
{
protected:
	UpnpClient_Handle handle = -1;

	void SetUp() override
	{
		if (UpnpInit2(nullptr, 0) != UPNP_E_SUCCESS)
			GTEST_SKIP() << "UpnpInit2 failed (no network?)";
		ASSERT_EQ(UpnpRegisterClient(ctrlpt_callback, nullptr, &handle),
			UPNP_E_SUCCESS);
	}

	void TearDown() override
	{
		if (handle != -1)
			UpnpUnRegisterClient(handle);
		UpnpFinish();
	}

	/* Searches with one failure armed, and checks that it was hit. */
	int SearchFailing(Fail what)
	{
		Arm(what);
		int ret = UpnpSearchAsync(
			handle, MIN_SEARCH_TIME, kTarget, nullptr);
		bool failed = g_failed;
		Arm(Fail::None);
		EXPECT_TRUE(failed) << "the armed failure was not reached";
		return ret;
	}
};

} // namespace

/* Checks the wrappers: nothing armed, the search goes through. */
TEST_F(SearchOomTestSuite, search_without_failure_succeeds)
{
	EXPECT_EQ(UpnpSearchAsync(handle, MIN_SEARCH_TIME, kTarget, nullptr),
		UPNP_E_SUCCESS);
}

TEST_F(SearchOomTestSuite, search_arg_malloc_failure)
{
	EXPECT_EQ(SearchFailing(Fail::SearchArg), UPNP_E_OUTOF_MEMORY);
}

TEST_F(SearchOomTestSuite, search_target_strdup_failure)
{
	EXPECT_EQ(SearchFailing(Fail::Target), UPNP_E_OUTOF_MEMORY);
}

TEST_F(SearchOomTestSuite, expiry_arg_malloc_failure)
{
	EXPECT_EQ(SearchFailing(Fail::ExpArg), UPNP_E_OUTOF_MEMORY);
}

TEST_F(SearchOomTestSuite, search_list_add_failure)
{
	EXPECT_EQ(SearchFailing(Fail::ListAdd), UPNP_E_OUTOF_MEMORY);
}

TEST_F(SearchOomTestSuite, expiry_schedule_failure)
{
	EXPECT_EQ(SearchFailing(Fail::Schedule), UPNP_E_OUTOF_MEMORY);
}

int main(int argc, char **argv)
{
	::testing::InitGoogleTest(&argc, argv);
	return RUN_ALL_TESTS();
}
