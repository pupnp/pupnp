UPNP_Add_Unit_Test(test-upnp-list test_list.c)
UPNP_Add_Unit_Test(test-upnp-init test_init.c)
UPNP_Add_Unit_Test(test-upnp-log test_log.c)
UPNP_Add_Unit_Test(test-upnp-url test_url.c)
UPNP_Add_Unit_Test(test-upnp-sock-io test_sock_io.c)
UPNP_Add_Unit_Test(test-upnp-ssdp-req-port test_ssdp_req_port.c)
UPNP_Add_Unit_Test(test-upnp-virtual-dir test_virtual_dir.c)
UPNP_Add_Unit_Test(test-upnp-webserver-setters test_webserver_setters.c)
UPNP_Add_Unit_Test(test-upnp-ssdp-multi-device test_ssdp_multi_device.c)
UPNP_Add_Unit_Test(test-upnp-ssdp-type-version test_ssdp_type_version.c)
# ssdp_handle_ctrlpt_msg() has hidden visibility in the shared library, so
# this test links the static library only. A reply is taken only when its
# ST is the target of the search.
if(UPNP_BUILD_STATIC AND UPNP_ENABLE_CLIENT_API AND UPNP_ENABLE_SSDP)
	add_executable(test-upnp-ssdp-ctrlpt-st test_ssdp_ctrlpt_st.c)
	target_link_libraries(test-upnp-ssdp-ctrlpt-st PRIVATE upnp_static)
	target_include_directories(
		test-upnp-ssdp-ctrlpt-st
		PRIVATE ${PUPNP_BINARY_DIR}
		PRIVATE ${PUPNP_BINARY_DIR}/upnp/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../ixml/inc
	)
	target_compile_definitions(test-upnp-ssdp-ctrlpt-st
		PRIVATE $<$<BOOL:${MSVC}>:UPNP_USE_MSVCPP>)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(
			test-upnp-ssdp-ctrlpt-st
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.
		)
	endif()
	add_test(NAME test-upnp-ssdp-ctrlpt-st
		COMMAND test-upnp-ssdp-ctrlpt-st)
	set_tests_properties(test-upnp-ssdp-ctrlpt-st
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()
# MD5 has hidden visibility in the shared library: compile md5.c into the
# test. It uses no other part of the library.
add_executable(test-upnp-md5 test_md5.c
	${CMAKE_CURRENT_SOURCE_DIR}/../src/uuid/md5.c)
target_include_directories(test-upnp-md5
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../inc
	PRIVATE ${PUPNP_BINARY_DIR}
)
target_compile_definitions(test-upnp-md5
	PRIVATE $<$<BOOL:${MSVC}>:UPNP_USE_MSVCPP>)
add_test(NAME test-upnp-md5 COMMAND test-upnp-md5)
# test_threadpool_overflow calls internal ThreadPool API (ThreadPoolInit,
# TPAttrInit, …) that have hidden visibility in the shared library.  Compile
# the three ThreadPool translation units directly into each test variant so
# both shared and static builds test the same code without needing symbol
# exports.
set(TP_OVERFLOW_SOURCES
	test_threadpool_overflow.c
	${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil/ThreadPool.c
	${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil/FreeList.c
	${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil/LinkedList.c
)
set(TP_OVERFLOW_INCLUDES
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../inc
	PRIVATE ${PUPNP_BINARY_DIR}
)

if(UPNP_BUILD_SHARED)
	add_executable(test-upnp-threadpool-overflow ${TP_OVERFLOW_SOURCES})
	target_include_directories(test-upnp-threadpool-overflow
		${TP_OVERFLOW_INCLUDES})
	target_compile_definitions(test-upnp-threadpool-overflow
		PRIVATE $<$<BOOL:${MSVC}>:UPNP_USE_MSVCPP>
		PRIVATE $<$<BOOL:${_FILE_OFFSET_BITS}>:_FILE_OFFSET_BITS=64>)
	target_link_libraries(test-upnp-threadpool-overflow PRIVATE Threads::Shared)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test-upnp-threadpool-overflow
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.)
	endif()
	add_test(NAME test-upnp-threadpool-overflow
		COMMAND test-upnp-threadpool-overflow)
	if(MSVC OR MSYS OR MINGW OR CYGWIN)
		UPNP_Find_Test_Env(test-upnp-threadpool-overflow TEST_ENV)
		set_tests_properties(test-upnp-threadpool-overflow
			PROPERTIES ENVIRONMENT "${TEST_ENV}")
	endif()
endif()

if(UPNP_BUILD_STATIC)
	add_executable(test-upnp-threadpool-overflow-static ${TP_OVERFLOW_SOURCES})
	target_include_directories(test-upnp-threadpool-overflow-static
		${TP_OVERFLOW_INCLUDES})
	target_compile_definitions(test-upnp-threadpool-overflow-static
		PRIVATE $<$<BOOL:${MSVC}>:UPNP_USE_MSVCPP>
		PRIVATE $<$<BOOL:${_FILE_OFFSET_BITS}>:_FILE_OFFSET_BITS=64>)
	target_link_libraries(test-upnp-threadpool-overflow-static
		PRIVATE Threads::Static)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test-upnp-threadpool-overflow-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.)
	endif()
	add_test(NAME test-upnp-threadpool-overflow-static
		COMMAND test-upnp-threadpool-overflow-static)
endif()

# Connections that stay silent must not starve the miniserver worker pool.
UPNP_Add_Unit_Test(test-upnp-miniserver-first-byte test_miniserver_first_byte.c)

# One peer must not be able to take all the workers of the miniserver. The
# test reads MINISERVER_MAX_CONNECTIONS_PER_PEER from config.h (a private
# header).
UPNP_Add_Unit_Test(test-upnp-miniserver-peer-cap test_miniserver_peer_cap.c)
if(UPNP_BUILD_SHARED)
	target_include_directories(test-upnp-miniserver-peer-cap
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc)
endif()
if(UPNP_BUILD_STATIC)
	target_include_directories(test-upnp-miniserver-peer-cap-static
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc)
endif()

# test_threadpool_burst: the pool must grow to run a burst of blocking jobs.
# Same internal ThreadPool API as the overflow test above, so the same
# translation units are compiled into each test variant.
set(TP_BURST_SOURCES
	test_threadpool_burst.c
	${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil/ThreadPool.c
	${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil/FreeList.c
	${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil/LinkedList.c
)

if(UPNP_BUILD_SHARED)
	add_executable(test-upnp-threadpool-burst ${TP_BURST_SOURCES})
	target_include_directories(test-upnp-threadpool-burst
		${TP_OVERFLOW_INCLUDES})
	target_compile_definitions(test-upnp-threadpool-burst
		PRIVATE $<$<BOOL:${MSVC}>:UPNP_USE_MSVCPP>
		PRIVATE $<$<BOOL:${_FILE_OFFSET_BITS}>:_FILE_OFFSET_BITS=64>)
	target_link_libraries(test-upnp-threadpool-burst PRIVATE Threads::Shared)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test-upnp-threadpool-burst
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.)
	endif()
	add_test(NAME test-upnp-threadpool-burst
		COMMAND test-upnp-threadpool-burst)
	if(MSVC OR MSYS OR MINGW OR CYGWIN)
		UPNP_Find_Test_Env(test-upnp-threadpool-burst TEST_ENV)
		set_tests_properties(test-upnp-threadpool-burst
			PROPERTIES ENVIRONMENT "${TEST_ENV}")
	endif()
endif()

if(UPNP_BUILD_STATIC)
	add_executable(test-upnp-threadpool-burst-static ${TP_BURST_SOURCES})
	target_include_directories(test-upnp-threadpool-burst-static
		${TP_OVERFLOW_INCLUDES})
	target_compile_definitions(test-upnp-threadpool-burst-static
		PRIVATE $<$<BOOL:${MSVC}>:UPNP_USE_MSVCPP>
		PRIVATE $<$<BOOL:${_FILE_OFFSET_BITS}>:_FILE_OFFSET_BITS=64>)
	target_link_libraries(test-upnp-threadpool-burst-static
		PRIVATE Threads::Static)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test-upnp-threadpool-burst-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.)
	endif()
	add_test(NAME test-upnp-threadpool-burst-static
		COMMAND test-upnp-threadpool-burst-static)
endif()

# ithread_rwlock_t must allow concurrent readers (not serialize them like a
# mutex).  The test exits 77 (skip) when UPNP_USE_RWLOCK=0 (mutex fallback is
# intentional on that platform).
UPNP_Add_Unit_Test(test-upnp-ithread-rwlock test_ithread_rwlock.c)
if(UPNP_BUILD_SHARED)
	target_include_directories(test-upnp-ithread-rwlock
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc)
	target_link_libraries(test-upnp-ithread-rwlock PRIVATE Threads::Threads)
	set_tests_properties(test-upnp-ithread-rwlock
		PROPERTIES SKIP_RETURN_CODE 77)
endif()
if(UPNP_BUILD_STATIC)
	target_include_directories(test-upnp-ithread-rwlock-static
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc)
	target_link_libraries(test-upnp-ithread-rwlock-static PRIVATE Threads::Threads)
	set_tests_properties(test-upnp-ithread-rwlock-static
		PROPERTIES SKIP_RETURN_CODE 77)
endif()

# The status code tables were initialised lazily without synchronisation.
# http_get_code_text() has hidden visibility in the shared library, so
# statcodes.c is compiled into each test variant.
UPNP_Add_Unit_Test(test-upnp-statcodes-race test_statcodes_race.c)
set(STATCODES_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/../src/genlib/net/http/statcodes.c)
if(UPNP_BUILD_SHARED)
	target_sources(test-upnp-statcodes-race PRIVATE ${STATCODES_SOURCE})
	target_include_directories(test-upnp-statcodes-race
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc)
	target_link_libraries(test-upnp-statcodes-race PRIVATE Threads::Shared)
endif()
if(UPNP_BUILD_STATIC)
	target_sources(test-upnp-statcodes-race-static PRIVATE ${STATCODES_SOURCE})
	target_include_directories(test-upnp-statcodes-race-static
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc)
	target_link_libraries(test-upnp-statcodes-race-static
		PRIVATE Threads::Static)
endif()

UPNP_Add_Unit_Test(test-upnp-gena-subscribe-dos test_gena_subscribe_dos.c)
UPNP_Add_Unit_Test(test-upnp-gena-subscribe-pressure test_gena_subscribe_pressure.c)
UPNP_Add_Unit_Test(test-upnp-gena-callback-hostname test_gena_callback_hostname.c)
UPNP_Add_Unit_Test(test-upnp-subscribe-out-sid test_subscribe_out_sid.c)
# Both GENA issue-#435 tests read constants from config.h (a private header).
if(UPNP_BUILD_SHARED)
	target_include_directories(
		test-upnp-gena-subscribe-dos
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	)
	target_include_directories(
		test-upnp-gena-subscribe-pressure
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	)
	target_link_libraries(
		test-upnp-gena-subscribe-pressure PRIVATE Threads::Threads
	)
endif()
if(UPNP_BUILD_STATIC)
	target_include_directories(
		test-upnp-gena-subscribe-dos-static
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	)
	target_include_directories(
		test-upnp-gena-subscribe-pressure-static
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	)
	target_link_libraries(
		test-upnp-gena-subscribe-pressure-static PRIVATE Threads::Threads
	)
endif()

# GHSA-gvhr-pxx7-ch7x: reads AUTO_RENEW_TIME and CP_MINIMUM_SUBSCRIPTION_TIME
# from config.h (a private header) and runs a fake publisher thread.
UPNP_Add_Unit_Test(test-upnp-gena-granted-timeout test_gena_granted_timeout.c)
if(UPNP_BUILD_SHARED)
	target_include_directories(
		test-upnp-gena-granted-timeout
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	)
	target_link_libraries(
		test-upnp-gena-granted-timeout PRIVATE Threads::Threads
	)
endif()
if(UPNP_BUILD_STATIC)
	target_include_directories(
		test-upnp-gena-granted-timeout-static
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
	)
	target_link_libraries(
		test-upnp-gena-granted-timeout-static PRIVATE Threads::Threads
	)
endif()

# GHSA-ggw2-jjv9-h22c: runs a fake publisher thread, then sends NOTIFY
# requests with malformed SIDs to the control point.
UPNP_Add_Unit_Test(test-upnp-gena-notify-sid test_gena_notify_sid.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-gena-notify-sid PRIVATE Threads::Threads)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(
		test-upnp-gena-notify-sid-static PRIVATE Threads::Threads
	)
endif()

# On Solaris/illumos, getaddrinfo and freeaddrinfo live in libsocket (and
# sometimes libnsl) rather than in the C library.  find_library() probes for
# each library at configure time and stores the full path (or "<VAR>-NOTFOUND")
# in the named variable.  On Linux, macOS, and other platforms that bundle
# these symbols in libc the probe simply sets the variable to "<VAR>-NOTFOUND",
# which is treated as "not found" by the generator expressions below.
find_library(SOCKET_LIBRARY NAMES socket)
find_library(NSL_LIBRARY NAMES nsl)

# A notification tried every delivery URL of a subscription with no limit on
# their number or on the total time (reported as GHSA-wxg8-23wg-mr8j). Uses
# the gena_ut_set_notify_deadline() hook. Its sockets need libsocket on
# illumos, so the link blocks come after find_library().
UPNP_Add_Unit_Test(test-upnp-gena-notify-limits test_gena_notify_limits.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-gena-notify-limits PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-gena-notify-limits-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# A full send thread pool must not stop the events of a subscription.
UPNP_Add_Unit_Test(test-upnp-gena-queue-stuck test_gena_queue_stuck.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-gena-queue-stuck PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-gena-queue-stuck-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# UpnpInit2() must accept a loopback interface named explicitly. getifaddrs()
# is in libsocket on illumos, so the link blocks come after find_library().
UPNP_Add_Unit_Test(test-upnp-init-loopback test_init_loopback.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-init-loopback PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-init-loopback-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# A backslash in a request path must not let a request leave the document
# root on Windows.  The test uses sockets directly: libsocket on illumos and
# ws2_32 on Windows, so the link blocks come after the find_library() calls.
UPNP_Add_Unit_Test(test-upnp-webserver-backslash test_webserver_backslash.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-backslash PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		$<$<PLATFORM_ID:Windows>:ws2_32>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-backslash-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		$<$<PLATFORM_ID:Windows>:ws2_32>
	)
endif()

# The MX header of an M-SEARCH request must be capped.  Raw sockets, so the
# link blocks come after the find_library() calls (libsocket on illumos).
UPNP_Add_Unit_Test(test-upnp-ssdp-mx-cap test_ssdp_mx_cap.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ssdp-mx-cap PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ssdp-mx-cap-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# UpnpFinish() used to hang when the miniserver workers were still serving
# connections while it stopped.  Raw sockets: on illumos they live in
# libsocket, so the link blocks have to come after the find_library() calls.
UPNP_Add_Unit_Test(test-upnp-miniserver-shutdown test_miniserver_shutdown.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-miniserver-shutdown PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-miniserver-shutdown-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# test_ssdp_multi_device and test_ssdp_type_version use raw sockets: on
# illumos they live in libsocket, so the link block has to come after the
# find_library() calls above.
foreach(_test IN ITEMS test-upnp-ssdp-multi-device test-upnp-ssdp-type-version)
	if(UPNP_BUILD_SHARED)
		target_link_libraries(${_test} PRIVATE
			$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
			$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		)
	endif()
	if(UPNP_BUILD_STATIC)
		target_link_libraries(${_test}-static PRIVATE
			$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
			$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		)
	endif()
endforeach()

# Issue #227 regression (PR #579): SSDP socket bound to unicast address cannot
# receive multicast M-SEARCH queries on Linux.  Skipped on non-Linux platforms.
UPNP_Add_Unit_Test(test-upnp-ssdp-multicast-recv test_ssdp_multicast_recv.c)
if(UPNP_BUILD_SHARED)
	set_tests_properties(test-upnp-ssdp-multicast-recv
		PROPERTIES SKIP_RETURN_CODE 77)
	target_link_libraries(test-upnp-ssdp-multicast-recv PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	set_tests_properties(test-upnp-ssdp-multicast-recv-static
		PROPERTIES SKIP_RETURN_CODE 77)
	target_link_libraries(test-upnp-ssdp-multicast-recv-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# GENA issue-#435 tests, test-upnp-gena-callback-hostname,
# test-upnp-gena-granted-timeout and test-upnp-gena-notify-sid call socket(),
# connect(), send(), recv() directly.  On Solaris/illumos those symbols live in libsocket, not libc;
# link explicitly.
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-gena-subscribe-dos PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-granted-timeout PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-notify-sid PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-subscribe-pressure PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-callback-hostname PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-gena-subscribe-dos-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-granted-timeout-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-notify-sid-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-subscribe-pressure-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
	target_link_libraries(test-upnp-gena-callback-hostname-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# Issue #423: crash when socket fd >= FD_SETSIZE due to FD_SET overflow in
# Check_Connect_And_Wait_Connection().  The fix uses poll() on non-Windows.
UPNP_Add_Unit_Test(test-upnp-connect-high-fd test_connect_high_fd.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-connect-high-fd PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-connect-high-fd-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

if(UPNP_BUILD_SHARED)
	add_executable(
		test-upnp-parse-uri
		test_parse_uri.c
		test_parse_uri_impl.c
	)
	# Link against the Solaris socket/nsl libraries when they were found.
	#
	# On Windows, Winsock2 functions (htons, getaddrinfo, freeaddrinfo, inet_pton)
	# used in parse_hostport() are not linked automatically. We must explicitly link
	# against ws2_32 to resolve these symbols at link time.
	#
	# The generator expression $<$<BOOL:${VAR}>:${VAR}> works as follows:
	#   - The inner $<BOOL:${VAR}> evaluates to 1 when VAR is a non-empty,
	#     non-false value (i.e. when find_library found the library), and to
	#     0 otherwise (VAR is empty or ends with "-NOTFOUND").
	#   - The outer $<condition:value> expands to 'value' when condition is 1,
	#     and to nothing (an empty string) when condition is 0.
	# Together they add the library path only on platforms that have it.
	target_link_libraries(test-upnp-parse-uri PRIVATE upnp_shared
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		$<$<PLATFORM_ID:Windows>:ws2_32>
	)
	target_include_directories(
		test-upnp-parse-uri
		PRIVATE ${PUPNP_BINARY_DIR}
		PRIVATE ${PUPNP_BINARY_DIR}/upnp/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../ixml/inc
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(
			test-upnp-parse-uri
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.
		)
	endif()
	add_test(NAME test-upnp-parse-uri COMMAND test-upnp-parse-uri)
	set_tests_properties(test-upnp-parse-uri
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

if(UPNP_BUILD_STATIC)
	add_executable(
		test-upnp-parse-uri-static
		test_parse_uri.c
		test_parse_uri_impl.c
	)
	target_link_libraries(test-upnp-parse-uri-static PRIVATE upnp_static
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		$<$<PLATFORM_ID:Windows>:ws2_32>
	)
	target_include_directories(
		test-upnp-parse-uri-static
		PRIVATE ${PUPNP_BINARY_DIR}
		PRIVATE ${PUPNP_BINARY_DIR}/upnp/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../ixml/inc
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(
			test-upnp-parse-uri-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.
		)
	endif()
	add_test(NAME test-upnp-parse-uri-static COMMAND test-upnp-parse-uri-static)
	set_tests_properties(test-upnp-parse-uri-static
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# Issue #153: use-after-free in the alias lifecycle when an HTTP handler grabs
# the alias concurrently with unregistration.  Detected by ASan.
# The test calls web_server_ut_* hooks exported from libupnp (extern decls
# in the test file avoid pulling in the internal header chain).
UPNP_Add_Unit_Test(test-upnp-gh-153 poc_gh_153.c)

# Issue #325: crash in alias_release() when UpnpFinish() destroys gWebMutex
# while a thread pool thread still holds or waits on it.  Detected by TSan.
# Uses the same web_server_ut_* hooks and requires Threads::Threads because
# the test spawns a background thread with pthread_create.
UPNP_Add_Unit_Test(test-upnp-gh-325 poc_gh_325.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-gh-325 PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-gh-325-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# GHSA-279g-pwr2-f8r2: embedded NUL byte (%00) in a request path is decoded
# to a literal NUL by remove_escaped_chars(), but downstream alias/routing
# checks in webserver.c use NUL-terminated string functions, so bytes after
# the NUL are silently dropped and the request wrongly matches a shorter
# registered alias.  Uses the same web_server_ut_set_alias hook.
UPNP_Add_Unit_Test(test-upnp-ghsa-f8r2 poc_ghsa_f8r2_nullbyte.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ghsa-f8r2 PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ghsa-f8r2-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# GHSA-4pw9-q67x-hfc3: an "HTTP/1.1 0 OK" response made http_Download()
# return 0 (success) without writing *document, so UpnpDownloadXmlDoc()
# parsed and freed an uninitialised pointer.
UPNP_Add_Unit_Test(test-upnp-ghsa-4pw9 poc_ghsa_4pw9_status_zero.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ghsa-4pw9 PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ghsa-4pw9-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# GHSA-7vj7-3hjc-p8q9: a chunked body followed by an extra CRLF left a
# non-NUL byte after the entity, and http_Download() returned the document
# without a terminator.
UPNP_Add_Unit_Test(test-upnp-ghsa-7vj7 poc_ghsa_7vj7_chunked_nul.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ghsa-7vj7 PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ghsa-7vj7-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# Parsing a chunked entity used to cost one memmove of everything still
# buffered per chunk, so a body split into many tiny chunks was quadratic in
# the chunk count. The parser entry points have hidden visibility in the
# shared library, so this one links against the static library only.
if(UPNP_BUILD_STATIC)
	add_executable(test-upnp-http-chunked-cost test_http_chunked_cost.c)
	target_link_libraries(test-upnp-http-chunked-cost PRIVATE upnp_static)
	target_include_directories(
		test-upnp-http-chunked-cost
		PRIVATE ${PUPNP_BINARY_DIR}
		PRIVATE ${PUPNP_BINARY_DIR}/upnp/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/inc
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/threadutil
		PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../ixml/inc
	)
	target_compile_definitions(test-upnp-http-chunked-cost
		PRIVATE $<$<BOOL:${MSVC}>:UPNP_USE_MSVCPP>)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(
			test-upnp-http-chunked-cost
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=.
		)
	endif()
	add_test(NAME test-upnp-http-chunked-cost
		COMMAND test-upnp-http-chunked-cost)
endif()

# GHSA-wcf8-pjfj-w9wv: installing an alias after the previous one was
# uninstalled while an HTTP handler still held it released the old alias a
# second time (use after free, double free).  Detected by ASan.
UPNP_Add_Unit_Test(test-upnp-ghsa-wcf8 poc_ghsa_wcf8_alias_replace.c)

# GHSA-8qhc-v27r-66fp: a request checked the XML alias without the lock and
# then took a reference to it assuming it was still installed: unregistering
# the device in between made it increment a NULL reference count.
UPNP_Add_Unit_Test(test-upnp-ghsa-8qhc poc_ghsa_8qhc_alias_grab.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ghsa-8qhc PRIVATE
		Threads::Shared
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ghsa-8qhc-static PRIVATE
		Threads::Static
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# GHSA-9mqx-m85r-46wh: a NUL byte in the CALLBACK header of a SUBSCRIBE was
# kept in the delivery URL list, whose copy for a notification was sized with
# strlen(), so the copied URL tokens pointed past the allocation.
UPNP_Add_Unit_Test(test-upnp-ghsa-9mqx poc_ghsa_9mqx_callback_nul.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ghsa-9mqx PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ghsa-9mqx-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# process_request() leaked a reference on the alias document for requests
# that were not answered from it, so an uninstalled alias kept being served.
UPNP_Add_Unit_Test(test-upnp-webserver-alias-leak test_webserver_alias_leak.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-alias-leak PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-alias-leak-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# The virtual directory list, the document root and the CORS string were
# changed by the API without a lock while requests read them, so a request
# served at that moment read freed memory.
UPNP_Add_Unit_Test(test-upnp-webserver-settings-race
	test_webserver_settings_race.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-settings-race PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-settings-race-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# A Range request starting at or after the end of the file was answered with
# 206 and a "Content-Range: bytes 6-5/6" header instead of 416.
UPNP_Add_Unit_Test(test-upnp-webserver-range test_webserver_range.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-range PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-range-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# A '?' or '#' encoded in the path of a virtual directory request became a
# delimiter once decoded, and the dot segments after it reached the
# application unchecked.
UPNP_Add_Unit_Test(test-upnp-webserver-vdir-query test_webserver_vdir_query.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-vdir-query PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-vdir-query-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# The XML alias got the headers of a Range or chunked response but was sent
# whole, so its body did not match the length or framing they announced.
UPNP_Add_Unit_Test(test-upnp-webserver-alias-range test_webserver_alias_range.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-alias-range PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-alias-range-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# A TE header in an HTTP/1.0 request made the web server answer with
# "Transfer-Encoding: chunked", which that requester cannot parse.
UPNP_Add_Unit_Test(test-upnp-webserver-te-http10 test_webserver_te_http10.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-te-http10 PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-te-http10-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# The framing of a request body was taken from a substring search for
# "chunked" in the Transfer-Encoding header, and a Content-Length next to
# it was ignored instead of refused.  The test uses sockets directly:
# libsocket on illumos and ws2_32 on Windows, so the link blocks come after
# the find_library() calls.
UPNP_Add_Unit_Test(test-upnp-http-transfer-encoding
	test_http_transfer_encoding.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-http-transfer-encoding PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		$<$<PLATFORM_ID:Windows>:ws2_32>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-http-transfer-encoding-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		$<$<PLATFORM_ID:Windows>:ws2_32>
	)
endif()

# A POST is accepted only for a virtual directory, whose callbacks get the
# body; a POST to a file in the document root is answered with 404.
UPNP_Add_Unit_Test(test-upnp-webserver-post test_webserver_post.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-webserver-post PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-webserver-post-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# GHSA-rrvq-43fw-cpw7: a POST to a virtual directory was read with no size
# limit and no timeout, and the optional virtual directory callbacks (write,
# read, seek...) were called without checking they were set.
UPNP_Add_Unit_Test(test-upnp-ghsa-rrvq poc_ghsa_rrvq_vdir_limits.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ghsa-rrvq PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ghsa-rrvq-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# GHSA-7mx2-6v7x-xhv7: a QueryStateVariable SOAP request with a text or
# CDATA node where <varName> is expected made check_soap_request() pass a
# NULL local name to strcmp(), crashing the process.
UPNP_Add_Unit_Test(test-upnp-ghsa-xhv7 poc_ghsa_xhv7_soap_varname.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-ghsa-xhv7 PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-ghsa-xhv7-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# The SOAP fault for a QueryStateVariable request was made from the error
# description of the device callback after the request holding it was freed.
UPNP_Add_Unit_Test(test-upnp-soap-query-var-error test_soap_query_var_error.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-soap-query-var-error PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-soap-query-var-error-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# The device wrote the state variable value of a QueryStateVariable response
# and the error description of a SOAP fault into the XML without escaping.
UPNP_Add_Unit_Test(test-upnp-soap-xml-escape test_soap_xml_escape.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-soap-xml-escape PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-soap-xml-escape-static PRIVATE
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# A control point gave no RespNode for the SOAP faults with an error code from
# 401 to 899, and took a fault with an error code outside that range for a
# result (errorCode 0 for success).
UPNP_Add_Unit_Test(test-upnp-soap-action-error test_soap_action_error.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-soap-action-error PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-soap-action-error-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# Issue #347: HTTP response headers must use title-case names.
# Starts the UPnP HTTP server via UpnpInit2, sends a GET request over a raw
# TCP socket, and verifies title-case header names in the response.
# Skipped on Windows (raw POSIX sockets) and when no network is available.
UPNP_Add_Unit_Test(test-upnp-http-headers test_http_headers.c)
if(UPNP_BUILD_SHARED)
	target_link_libraries(test-upnp-http-headers PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()
if(UPNP_BUILD_STATIC)
	target_link_libraries(test-upnp-http-headers-static PRIVATE
		Threads::Threads
		$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
		$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
	)
endif()

# Without the internal web server there is no HTTP server: these tests need
# one to serve a description, a SOAP or GENA request or a file, or they use
# the web_server_ut_* hooks. Neither build nor run them.
if(NOT UPNP_ENABLE_WEBSERVER)
	foreach(_test IN ITEMS
		test-upnp-miniserver-first-byte
		test-upnp-miniserver-peer-cap
		test-upnp-ssdp-multi-device
		test-upnp-ssdp-type-version
		test-upnp-ssdp-multicast-recv
		test-upnp-ssdp-mx-cap
		test-upnp-gena-subscribe-dos
		test-upnp-gena-callback-hostname
		test-upnp-gena-notify-sid
		test-upnp-gena-notify-limits
		test-upnp-gena-queue-stuck
		test-upnp-webserver-backslash
		test-upnp-gh-153
		test-upnp-gh-325
		test-upnp-ghsa-f8r2
		test-upnp-ghsa-wcf8
		test-upnp-ghsa-8qhc
		test-upnp-ghsa-9mqx
		test-upnp-webserver-alias-leak
		test-upnp-webserver-settings-race
		test-upnp-webserver-vdir-query
		test-upnp-webserver-range
		test-upnp-webserver-alias-range
		test-upnp-webserver-post
		test-upnp-ghsa-rrvq
		test-upnp-ghsa-xhv7
		test-upnp-soap-query-var-error
		test-upnp-soap-xml-escape
		test-upnp-soap-action-error
		test-upnp-http-headers
		test-upnp-http-transfer-encoding
	)
		foreach(_variant IN ITEMS ${_test} ${_test}-static)
			if(TARGET ${_variant})
				set_target_properties(${_variant}
					PROPERTIES EXCLUDE_FROM_ALL TRUE)
				set_tests_properties(${_variant}
					PROPERTIES DISABLED TRUE)
			endif()
		endforeach()
	endforeach()
endif()

# Issue #365: UpnpPrintf must not appear in the shared library's public symbol
# table.  The script exits 77 (skip) when nm is unavailable or on non-ELF
# platforms (Windows, macOS).
if(UPNP_BUILD_SHARED)
	add_test(
		NAME test-upnp-UpnpPrintf-not-exported
		COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/check_symbol_visibility.sh
			$<TARGET_FILE:upnp_shared>
	)
	# Clear LD_PRELOAD so the sh subprocess does not inherit TSan's preload library.
	# TSan CI sets LD_PRELOAD=libtsan.so globally; sh running under TSan with
	# TSAN_OPTIONS=halt_on_error=1 causes a SEGFAULT before the script can run.
	set_tests_properties(test-upnp-UpnpPrintf-not-exported
		PROPERTIES
			SKIP_RETURN_CODE 77
			ENVIRONMENT "LD_PRELOAD=")
endif()

# SSDP-only BasicDevice registration with XML on an application-owned server.
# The fixture calls socket/getifaddrs APIs directly: libsocket on illumos.
if(UPNP_ENABLE_DEVICE_API AND UPNP_ENABLE_SSDP)
	UPNP_Add_Unit_Test(test-upnp-http-listener-lifecycle test_http_listener_lifecycle.c)
	if(UPNP_BUILD_SHARED)
		target_link_libraries(test-upnp-http-listener-lifecycle PRIVATE
			$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
			$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		)
		set_tests_properties(test-upnp-http-listener-lifecycle PROPERTIES TIMEOUT 35 SKIP_RETURN_CODE 77)
	endif()
	if(UPNP_BUILD_STATIC)
		target_link_libraries(test-upnp-http-listener-lifecycle-static PRIVATE
			$<$<BOOL:${SOCKET_LIBRARY}>:${SOCKET_LIBRARY}>
			$<$<BOOL:${NSL_LIBRARY}>:${NSL_LIBRARY}>
		)
		set_tests_properties(test-upnp-http-listener-lifecycle-static PROPERTIES TIMEOUT 35 SKIP_RETURN_CODE 77)
	endif()
endif()

if(NOT UPNP_ENABLE_TESTING_INTEGRATION)
	return()
endif()

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/find_package_test.cmake.in
	${CMAKE_CURRENT_BINARY_DIR}/findpackage_test/CMakeLists.txt @ONLY)

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/find_package_no_components.cmake.in
	${CMAKE_CURRENT_BINARY_DIR}/findpackage_no_components_test/CMakeLists.txt
	@ONLY)

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/find_package_wrong_components.cmake.in
	${CMAKE_CURRENT_BINARY_DIR}/findpackage_wrong_components_test/CMakeLists.txt
	@ONLY)

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/add_subdirectory.cmake.in
	${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test/CMakeLists.txt @ONLY)

configure_file(
	${CMAKE_CURRENT_SOURCE_DIR}/add_subdirectory_exclude.cmake.in
	${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test/CMakeLists.txt
	@ONLY)

add_test(NAME upnp_install
	COMMAND ${CMAKE_COMMAND}
		--install ${PUPNP_BINARY_DIR}
		--prefix ${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
		--config $<CONFIG>
    WORKING_DIRECTORY ${PUPNP_BINARY_DIR})

set_tests_properties(upnp_install
	PROPERTIES FIXTURES_SETUP upnp_install)

# CMAKE_GENERATOR_PLATFORM doesn't work in the if
set(GENERATOR ${CMAKE_GENERATOR_PLATFORM})

if(GENERATOR)
	set(PLATFORM "-A ${GENERATOR}")
endif(GENERATOR)

#
# findpackage_test
#
add_test(NAME upnp_find_package_configure
	COMMAND ${CMAKE_COMMAND}
		${PLATFORM}
		-B${CMAKE_CURRENT_BINARY_DIR}/findpackage_test_build
		-DCMAKE_BUILD_TYPE=$<CONFIG>
		-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
		-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
		-DUPNP_ROOT=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
		-G "${CMAKE_GENERATOR}"
		-S${CMAKE_CURRENT_BINARY_DIR}/findpackage_test)

add_test(NAME upnp_find_package_build
	COMMAND ${CMAKE_COMMAND}
		--build .
		--config $<CONFIG>
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/findpackage_test_build)

set_tests_properties(upnp_find_package_configure
	PROPERTIES
		FIXTURES_REQUIRED upnp_install
		FIXTURES_SETUP upnp_fp_config)

set_tests_properties(upnp_find_package_build
	PROPERTIES
		FIXTURES_REQUIRED upnp_fp_config
		FIXTURES_SETUP upnp_fp_build)

#
# findpackage_no_components_test
#
add_test(NAME upnp_find_package_no_components_configure
	COMMAND ${CMAKE_COMMAND}
		${PLATFORM}
		-B${CMAKE_CURRENT_BINARY_DIR}/findpackage_no_components_test_build
		-DCMAKE_BUILD_TYPE=$<CONFIG>
		-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
		-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
		-DUPNP_ROOT=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
		-G "${CMAKE_GENERATOR}"
		-S${CMAKE_CURRENT_BINARY_DIR}/findpackage_no_components_test)

set_tests_properties(upnp_find_package_no_components_configure
	PROPERTIES
		FIXTURES_REQUIRED upnp_install)

#
# findpackage_wrong_component_test
#
add_test(NAME upnp_find_package_wrong_components_configure
	COMMAND	${CMAKE_COMMAND}
		${PLATFORM}
		-B${CMAKE_CURRENT_BINARY_DIR}/findpackage_wrong_components_test_build
		-DCMAKE_BUILD_TYPE=$<CONFIG>
		-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
		-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
		-DUPNP_ROOT=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
		-G "${CMAKE_GENERATOR}"
		-S${CMAKE_CURRENT_BINARY_DIR}/findpackage_wrong_components_test)

set_tests_properties(upnp_find_package_wrong_components_configure
	PROPERTIES
		FIXTURES_REQUIRED upnp_install
		WILL_FAIL TRUE)

#
# add_subdirectory_test_shared
#
if(UPNP_BUILD_SHARED)
	add_test(NAME upnp_add_subdirectory_configure_shared
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_shared
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_SHARED=ON
			-DUPNP_BUILD_STATIC=OFF
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test)

	add_test(NAME upnp_add_subdirectory_build_shared
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_shared)

	set_tests_properties(upnp_add_subdirectory_configure_shared
		PROPERTIES
			FIXTURES_REQUIRED upnp_install
			FIXTURES_SETUP upnp_as_config_shared)

	set_tests_properties(upnp_add_subdirectory_build_shared
		PROPERTIES
		FIXTURES_REQUIRED upnp_as_config_shared)
endif()

#
# add_subdirectory_test_static
#
if(UPNP_BUILD_STATIC)
	add_test(NAME upnp_add_subdirectory_configure_static
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_static
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_STATIC=ON
			-DUPNP_BUILD_SHARED=OFF
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test)

	add_test(NAME upnp_add_subdirectory_build_static
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_static)

	set_tests_properties(upnp_add_subdirectory_configure_static
		PROPERTIES
			FIXTURES_REQUIRED upnp_install
			FIXTURES_SETUP upnp_as_config_static)

	set_tests_properties(upnp_add_subdirectory_build_static
		PROPERTIES
		FIXTURES_REQUIRED upnp_as_config_static)
endif()

#
# add_subdirectory_exclude_test_shared
#
if(UPNP_BUILD_SHARED)
	add_test(NAME upnp_add_subdirectory_exclude_configure_shared
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_shared
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_SHARED=ON
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test)

	add_test(NAME upnp_add_subdirectory_exclude_build_shared
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY
			${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_shared)


	set_tests_properties(upnp_add_subdirectory_exclude_configure_shared
		PROPERTIES
			FIXTURES_REQUIRED upnp_install
			FIXTURES_SETUP upnp_asx_config_shared)

	set_tests_properties(upnp_add_subdirectory_exclude_build_shared
		PROPERTIES
			FIXTURES_REQUIRED upnp_asx_config_shared)
endif()

#
# add_subdirectory_exclude_test_static
#
if(UPNP_BUILD_STATIC)
	add_test(NAME upnp_add_subdirectory_exclude_configure_static
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_static
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/upnp_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_STATIC=ON
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test)

	add_test(NAME upnp_add_subdirectory_exclude_build_static
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY
			${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_static)


	set_tests_properties(upnp_add_subdirectory_exclude_configure_static
		PROPERTIES
			FIXTURES_REQUIRED upnp_install
			FIXTURES_SETUP upnp_asx_config_static)

	set_tests_properties(upnp_add_subdirectory_exclude_build_static
		PROPERTIES
			FIXTURES_REQUIRED upnp_asx_config_static)
endif()
