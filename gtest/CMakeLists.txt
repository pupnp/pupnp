include (GoogleTest)

UPNP_addGTest (test_template test_template.cpp
	ADDITIONAL_INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
)

if(UPNP_ENABLE_OPEN_SSL)
	UPNP_addGTest(test_ssl_ctx test_ssl_ctx.cpp)
endif()

# regression test for GHSA-8rmx-x2cq-xh33 — server authentication; the test
# server uses POSIX sockets.
if(UPNP_ENABLE_OPEN_SSL AND NOT WIN32)
	UPNP_addGTest(test_ssl_verify test_ssl_verify.cpp)
endif()

#UPNP_addGTest (test_UpnpHttpHeaderList test_UpnpHttpHeaderList.cpp
#	ADDITIONAL_INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
#)

#if (NOT WIN32)
#	UPNP_addGTest (test_upnpapi test_upnpapi.cpp
#		ADDITIONAL_INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
#	)
#endif()

# regression test for issue #195 — accesses internal symbols (gIF_IPV6 etc.)
# that have hidden visibility in the shared library, so only the static variant
# is built.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_miniserver-static test_miniserver.cpp)
	target_link_libraries(test_miniserver-static PRIVATE upnp_static GTest::gmock)
	target_include_directories(test_miniserver-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_miniserver-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_miniserver-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_miniserver_static
	)
	# These tests start the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_miniserver_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test for issue #379 — gena_validate_delivery_urls() must accept
# cross-subnet delivery URLs when both device and subscriber are on RFC 1918
# private addresses; accesses internal symbols so only the static variant.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_gena-static test_gena.cpp)
	target_link_libraries(test_gena-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_gena-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_gena-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_gena-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test — freeSubscription() must free the list nodes its event
# queue parked for reuse; freeSubscription() and copy_subscription() are
# internal symbols so only the static variant is built.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_service_table-static test_service_table.cpp)
	target_link_libraries(test_service_table-static
		PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_service_table-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_service_table-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_service_table-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test — Windows UpnpGetIfInfo() must not format an address
# family that was not found on the interface (amule-org/amule#242, #301);
# UpnpSetIfAddrStrings() is an internal symbol so only the static variant
# is built.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_upnpapi_setifaddrstrings-static
		test_upnpapi_setifaddrstrings.cpp)
	target_link_libraries(test_upnpapi_setifaddrstrings-static
		PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_upnpapi_setifaddrstrings-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_upnpapi_setifaddrstrings-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_upnpapi_setifaddrstrings-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test: UpnpGetIfInfo(NULL) must prefer an interface with link;
# wraps getifaddrs() through the GNU ld/lld --wrap option, so Linux only, and
# internal, so static only.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC)
	add_executable(test_upnpapi_getifinfo-static test_upnpapi_getifinfo.cpp)
	target_link_libraries(test_upnpapi_getifinfo-static
		PRIVATE upnp_static GTest::gtest)
	target_link_options(test_upnpapi_getifinfo-static PRIVATE
		-Wl,--wrap=getifaddrs,--wrap=freeifaddrs
	)
	target_include_directories(test_upnpapi_getifinfo-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_upnpapi_getifinfo-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_upnpapi_getifinfo-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test for issue #395 — sock_write must not pass MSG_DONTROUTE to
# send() on TCP sockets; sock_write() is an internal symbol (hidden visibility
# in the shared library) so only the static variant is built.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_sock-static test_sock.cpp)
	target_link_libraries(test_sock-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_sock-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_sock-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_sock-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# membuffer_set_size() must grow the buffer geometrically; membuffer_* are
# internal symbols (hidden in the shared library), so static only.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_membuffer-static test_membuffer.cpp)
	target_link_libraries(test_membuffer-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_membuffer-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_membuffer-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_membuffer-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test for issue #394 — http_RecvMessage must reject oversized POST
# bodies before buffering them; accesses internal symbols so static only.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_httpreadwrite-static test_httpreadwrite.cpp)
	target_link_libraries(test_httpreadwrite-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_httpreadwrite-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_httpreadwrite-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_httpreadwrite-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test for PR #710 — http_RecvMessage() must initialize the
# parser even when its read buffer cannot be allocated; fails malloc() through
# the GNU ld/lld --wrap option, so Linux only, and internal, so static only.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC)
	add_executable(test_recvmessage_oom-static test_recvmessage_oom.cpp)
	target_link_libraries(test_recvmessage_oom-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_recvmessage_oom-static PRIVATE -Wl,--wrap=malloc)
	target_include_directories(test_recvmessage_oom-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_recvmessage_oom-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_recvmessage_oom-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test — do_bind() must move on to the next port only when the
# port is in use or refused; wraps bind() through the GNU ld/lld --wrap
# option, so Linux only, and internal, so static only; the HTTP listeners
# only exist with the web server.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_miniserver_bind-static test_miniserver_bind.cpp)
	target_link_libraries(test_miniserver_bind-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_miniserver_bind-static PRIVATE
		-Wl,--wrap=bind
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_miniserver_bind-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_miniserver_bind-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_miniserver_bind_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_miniserver_bind_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — with no IPv4 address, nothing must be sent to an IPv4
# SSDP destination; wraps setsockopt() through the GNU ld/lld --wrap option,
# so Linux only, and internal, so static only; it registers a device from a
# buffer, which needs the web server.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC AND UPNP_ENABLE_DEVICE_API AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_ssdp_no_ipv4-static test_ssdp_no_ipv4.cpp)
	target_link_libraries(test_ssdp_no_ipv4-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_ssdp_no_ipv4-static PRIVATE
		-Wl,--wrap=setsockopt
	)
	target_include_directories(test_ssdp_no_ipv4-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_ssdp_no_ipv4-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_ssdp_no_ipv4-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_ssdp_no_ipv4_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_ssdp_no_ipv4_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — process_request() must answer 500 when it cannot
# allocate its file information; wraps UpnpFileInfo_new() through the GNU
# ld/lld --wrap option, so Linux only, and static only; needs the web server.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_webserver_finfo_oom-static test_webserver_finfo_oom.cpp)
	target_link_libraries(test_webserver_finfo_oom-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_webserver_finfo_oom-static PRIVATE
		-Wl,--wrap=UpnpFileInfo_new
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_webserver_finfo_oom-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_webserver_finfo_oom-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_webserver_finfo_oom_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_webserver_finfo_oom_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — ssdp_handle_device_request() must give every device the
# same reply window and free a reply it cannot schedule; wraps
# TimerThreadSchedule() and free() through the GNU ld/lld --wrap option, so
# Linux only, and internal, so static only; it registers devices from a
# buffer, which needs the web server.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC AND UPNP_ENABLE_DEVICE_API AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_ssdp_reply_mx-static test_ssdp_reply_mx.cpp)
	target_link_libraries(test_ssdp_reply_mx-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_ssdp_reply_mx-static PRIVATE
		-Wl,--wrap=TimerThreadSchedule,--wrap=free
	)
	target_include_directories(test_ssdp_reply_mx-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_ssdp_reply_mx-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_ssdp_reply_mx-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_ssdp_reply_mx_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_ssdp_reply_mx_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — UpnpSearchAsync() must fail cleanly when SearchByTarget()
# cannot allocate, record or schedule its search; fails malloc(), strdup(),
# ListAddTail() and TimerThreadSchedule() through the GNU ld/lld --wrap
# option, so Linux only, and internal, so static only.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC)
	add_executable(test_search_oom-static test_search_oom.cpp)
	target_link_libraries(test_search_oom-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_search_oom-static PRIVATE
		-Wl,--wrap=malloc,--wrap=strdup,--wrap=ListAddTail,--wrap=TimerThreadSchedule
	)
	target_include_directories(test_search_oom-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_search_oom-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_search_oom-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_search_oom_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_search_oom_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — SoapSendAction() and SoapSendActionEx() must not write
# CR or LF from the service type into the SOAPAction header; they are internal
# symbols so only the static variant is built.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_soap_ctrlpt-static test_soap_ctrlpt.cpp)
	target_link_libraries(test_soap_ctrlpt-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_soap_ctrlpt-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_soap_ctrlpt-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_soap_ctrlpt-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test for GHSA-mrw2-788c-f6w7 — no search result callback may run
# after UpnpUnRegisterClient() returns; drives ssdp_handle_ctrlpt_msg() and
# gRecvThreadPool, which are internal, so only the static variant is built.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_ssdp_ctrlpt-static test_ssdp_ctrlpt.cpp)
	target_link_libraries(test_ssdp_ctrlpt-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_ssdp_ctrlpt-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_ssdp_ctrlpt-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_ssdp_ctrlpt-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_ssdp_ctrlpt_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_ssdp_ctrlpt_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — a recvfrom() error that is not fatal must not make
# readFromSSDPSocket() fail; it is internal, so only the static variant.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_ssdp_read-static test_ssdp_read.cpp)
	target_link_libraries(test_ssdp_read-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_ssdp_read-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_ssdp_read-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_ssdp_read-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test — no GENA event callback may run after UpnpUnRegisterClient()
# returns; the fake publisher uses POSIX sockets.
if (NOT WIN32 AND UPNP_BUILD_STATIC AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_gena_ctrlpt-static test_gena_ctrlpt.cpp)
	target_link_libraries(test_gena_ctrlpt-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_gena_ctrlpt-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_gena_ctrlpt-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_gena_ctrlpt-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_gena_ctrlpt_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_gena_ctrlpt_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — no asynchronous completion callback may run after
# UpnpUnRegisterClient() returns; the fake server uses POSIX sockets.
if (NOT WIN32 AND UPNP_BUILD_STATIC)
	add_executable(test_ctrlpt_async-static test_ctrlpt_async.cpp)
	target_link_libraries(test_ctrlpt_async-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_ctrlpt_async-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_ctrlpt_async-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_ctrlpt_async-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_ctrlpt_async_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_ctrlpt_async_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — no device callback may run after UpnpUnRegisterRootDevice()
# returns; the requests are sent over POSIX sockets.
if (NOT WIN32 AND UPNP_BUILD_STATIC AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_device_unregister-static test_device_unregister.cpp)
	target_link_libraries(test_device_unregister-static PRIVATE upnp_static GTest::gtest)
	target_include_directories(test_device_unregister-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_device_unregister-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_device_unregister-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_device_unregister_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_device_unregister_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression: GHSA-74cf-x2mr-g9vm — UpnpGetServiceVarStatusAsync() must not
# leak the value sent by the device; the fake device uses POSIX sockets.
if (NOT WIN32 AND UPNP_BUILD_STATIC AND UPNP_ENABLE_CLIENT_API AND UPNP_ENABLE_SOAP)
	add_executable(test_ctrlpt_getvar_async-static test_ctrlpt_getvar_async.cpp)
	target_link_libraries(test_ctrlpt_getvar_async-static PRIVATE upnp_static GTest::gtest)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_ctrlpt_getvar_async-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_ctrlpt_getvar_async-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_ctrlpt_getvar_async_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_ctrlpt_getvar_async_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression: GHSA-q58m-892c-pppg — device GENA subscription IDs must be
# random UUIDs, they are the only credential for renewing or cancelling a
# subscription; the requests are sent over POSIX sockets.
if (NOT WIN32 AND UPNP_BUILD_STATIC AND UPNP_ENABLE_DEVICE_API AND UPNP_ENABLE_GENA AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_gena_device_sid-static test_gena_device_sid.cpp)
	target_link_libraries(test_gena_device_sid-static PRIVATE upnp_static GTest::gtest)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_gena_device_sid-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_gena_device_sid-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_gena_device_sid_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_gena_device_sid_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test — UpnpResolveURL() must not write past a buffer of the
# documented size (BaseURL and RelURL combined).
if (UPNP_BUILD_STATIC AND UPNP_ENABLE_HELPER_API_TOOLS)
	add_executable(test_upnptools_resolve_url-static
		test_upnptools_resolve_url.cpp)
	target_link_libraries(test_upnptools_resolve_url-static
		PRIVATE upnp_static GTest::gtest)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_upnptools_resolve_url-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_upnptools_resolve_url-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test — a subscription made or renewed while its client is
# unregistered must not go to a new client on the same handle number; the
# fake publisher uses POSIX sockets, and the NOTIFY it sends needs the
# internal web server.
if (NOT WIN32 AND UPNP_BUILD_STATIC AND UPNP_ENABLE_CLIENT_API AND UPNP_ENABLE_GENA AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_gena_ctrlpt_handle_reuse-static
		test_gena_ctrlpt_handle_reuse.cpp)
	target_link_libraries(test_gena_ctrlpt_handle_reuse-static
		PRIVATE upnp_static GTest::gtest)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_gena_ctrlpt_handle_reuse-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_gena_ctrlpt_handle_reuse-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_gena_ctrlpt_handle_reuse_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_gena_ctrlpt_handle_reuse_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test: GHSA-4rq8-p546-hqx2, the events of UpnpAcceptSubscription()
# and UpnpNotify() must carry the values escaped; the library is the device and
# the control point.
if (NOT WIN32 AND UPNP_BUILD_STATIC AND UPNP_ENABLE_CLIENT_API AND UPNP_ENABLE_DEVICE_API AND UPNP_ENABLE_GENA AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_gena_event_escape-static test_gena_event_escape.cpp)
	target_link_libraries(test_gena_event_escape-static
		PRIVATE upnp_static GTest::gtest)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_gena_event_escape-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_gena_event_escape-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_gena_event_escape_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_gena_event_escape_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()

# regression test: config_description_doc() must not report success when the
# URLBase text node cannot be created; fails ixmlDocument_createTextNode()
# through the GNU ld/lld --wrap option, so Linux only, and internal, so
# static only; urlconfig.c is built with the device API and the internal web
# server.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC AND UPNP_ENABLE_DEVICE_API AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_urlconfig_oom-static test_urlconfig_oom.cpp)
	target_link_libraries(test_urlconfig_oom-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_urlconfig_oom-static PRIVATE
		-Wl,--wrap=ixmlDocument_createTextNode
	)
	target_include_directories(test_urlconfig_oom-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_urlconfig_oom-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_urlconfig_oom-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
	)
endif()

# regression test: a subscription whose renewal cannot be scheduled must not
# stay in the list of the client; wraps TimerThreadSchedule() through the GNU
# ld/lld --wrap option, so Linux only, and internal, so static only; the client
# needs the internal web server.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND UPNP_BUILD_STATIC AND UPNP_ENABLE_CLIENT_API AND UPNP_ENABLE_GENA AND UPNP_ENABLE_WEBSERVER)
	add_executable(test_gena_subscribe_fail-static test_gena_subscribe_fail.cpp)
	target_link_libraries(test_gena_subscribe_fail-static PRIVATE upnp_static GTest::gtest)
	target_link_options(test_gena_subscribe_fail-static PRIVATE
		-Wl,--wrap=TimerThreadSchedule
	)
	target_include_directories(test_gena_subscribe_fail-static PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/inc/
		${CMAKE_CURRENT_SOURCE_DIR}/../upnp/src/threadutil/
	)
	if(HAVE_MACRO_PREFIX_MAP)
		target_compile_options(test_gena_subscribe_fail-static
			PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
		)
	endif()
	gtest_add_tests(
		TARGET test_gena_subscribe_fail-static
		TEST_PREFIX test-upnp-
		TEST_SUFFIX -static
		TEST_LIST GTEST_test_gena_subscribe_fail_static
	)
	# This test starts the UPnP stack, see UPNP_Add_Unit_Test.
	set_tests_properties(${GTEST_test_gena_subscribe_fail_static}
		PROPERTIES RESOURCE_LOCK upnp_stack)
endif()
