function(UPNP_addGTest testName sourceFile)
	cmake_parse_arguments(
		PARSE_ARGV 2 "agm" "" "" "ADDITIONAL_INCLUDE_DIRS"
	)

	if(agm_UNPARSED_ARGUMENTS)
		message(
			FATAL_ERROR
				"Additional Arg given to ${testName}: ${agm_UNPARSED_ARGUMENTS}"
		)
	endif()

	UPNP_Add_Test_Executable(${testName} ${sourceFile})

	if(UPNP_BUILD_SHARED)
		if(agm_ADDITIONAL_INCLUDE_DIRS)
			target_include_directories(
				${testName}
				PRIVATE ${agm_ADDITIONAL_INCLUDE_DIRS}
			)
		endif()

		target_link_libraries(${testName} PRIVATE GTest::gmock)

		gtest_add_tests(
			TARGET ${testName}
			TEST_PREFIX test-upnp-
			TEST_LIST GTEST_${testName}
		)
		set_tests_properties(
			${GTEST_${testName}} PROPERTIES RESOURCE_LOCK upnp_stack
		)

		if(MSVC OR MSYS OR MINGW OR CYGWIN)
			UPNP_Find_Test_Env(${testName} TEST_ENV)

			set_tests_properties(
				${GTEST_${testName}} PROPERTIES ENVIRONMENT
								"${TEST_ENV}"
			)
		endif()
	endif()

	if(UPNP_BUILD_STATIC)
		if(agm_ADDITIONAL_INCLUDE_DIRS)
			target_include_directories(
				${testName}-static
				PRIVATE ${agm_ADDITIONAL_INCLUDE_DIRS}
			)
		endif()

		target_link_libraries(${testName}-static PRIVATE GTest::gmock)

		gtest_add_tests(
			TARGET ${testName}-static
			TEST_PREFIX test-upnp-
			TEST_SUFFIX -static
			TEST_LIST GTEST_${testName}_static
		)
		set_tests_properties(
			${GTEST_${testName}_static} PROPERTIES RESOURCE_LOCK
								upnp_stack
		)
	endif()
endfunction()

function(UPNP_Add_Test_Executable testName sourceFile)
	if(UPNP_BUILD_SHARED)
		add_executable(${testName} ${sourceFile})
		target_link_libraries(${testName} PRIVATE upnp_shared)
		if(HAVE_MACRO_PREFIX_MAP)
			target_compile_options(
				${testName}
				PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
			)
		endif()
	endif()

	if(UPNP_BUILD_STATIC)
		add_executable(${testName}-static ${sourceFile})
		target_link_libraries(${testName}-static PRIVATE upnp_static)
		if(HAVE_MACRO_PREFIX_MAP)
			target_compile_options(
				${testName}-static
				PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=
			)
		endif()
	endif()
endfunction()

# Most of the upnp tests start the UPnP stack. Two stacks running at the same
# time on one host hear each other on the SSDP multicast group and compete for
# the same ports, so a parallel run (ctest -j) made tests fail at random. The
# tests added here, and the others that start the stack, share the resource
# lock upnp_stack: ctest never runs two of them at the same time.
function(UPNP_Add_Unit_Test testName sourceFile)
	UPNP_Add_Test_Executable(${testName} ${sourceFile})

	if(UPNP_BUILD_SHARED)
		add_test(NAME ${testName} COMMAND ${testName})
		set_tests_properties(
			${testName} PROPERTIES RESOURCE_LOCK upnp_stack
		)

		if(MSVC
			OR MSYS
			OR MINGW
			OR CYGWIN
		)
			UPNP_Find_Test_Env(${testName} TEST_ENV)

			set_tests_properties(
				${testName} PROPERTIES ENVIRONMENT
							"${TEST_ENV}"
			)
		endif()
	endif()

	if(UPNP_BUILD_STATIC)
		add_test(NAME ${testName}-static COMMAND ${testName}-static)
		set_tests_properties(
			${testName}-static PROPERTIES RESOURCE_LOCK upnp_stack
		)
	endif()
endfunction()

# For MSVC toolchain only
function(UPNP_Find_Test_Env testName resultVar)
	UPNP_Find_Test_Libs(${testName} ${resultVar})
	set(tempEnv "PATH=")

	if(MSVC OR MINGW)
		set(separator "\\\;")
	else()
		set(separator ":")
	endif()

	foreach(entry IN ITEMS ${${resultVar}})
		string(APPEND tempEnv "${entry}${separator}")
	endforeach()

	# On Windows $ENV{PATH} is ;-separated: escape it as the entries above,
	# or ENVIRONMENT keeps only its first entry and the test cannot find
	# DLLs such as OpenSSL's.
	string(REPLACE ";" "${separator}" pathEnv "$ENV{PATH}")
	string(APPEND tempEnv "${pathEnv}")
	set(${resultVar}
		${tempEnv}
		PARENT_SCOPE
	)
endfunction()

function(UPNP_Find_Test_Libs testName resultVar)
	unset(linkLibs)

	if(NOT TARGET ${testName})
		set(interface TRUE)
	else()
		get_property(
			interface
			TARGET ${testName}
			PROPERTY IMPORTED
		)
	endif()

	if(NOT ${interface})
		get_property(
			linkLibs
			TARGET ${testName}
			PROPERTY LINK_LIBRARIES
		)

		foreach(lib IN ITEMS ${linkLibs})
			UPNP_Find_Test_Libs(${lib} ${resultVar})

			if(NOT TARGET ${lib})
				set(interface2 TRUE)
			else()
				get_property(
					interface2
					TARGET ${lib}
					PROPERTY IMPORTED
				)
			endif()

			if(NOT ${interface2})
				list(FIND ${resultVar}
					"$<TARGET_FILE_DIR:${lib}>" index
				)
				if(${index} STREQUAL "-1")
					list(APPEND ${resultVar}
						"$<TARGET_FILE_DIR:${lib}>"
					)
				endif()
			endif()
		endforeach()
	endif()

	set(${resultVar}
		${${resultVar}}
		PARENT_SCOPE
	)
endfunction()

function(IXML_add_unit_test testName sourceFile parameters)
	if(UPNP_BUILD_SHARED)
		add_executable("${testName}-shared" "${sourceFile}")
		target_link_libraries("${testName}-shared" PRIVATE ixml_shared)
		if(MINGW OR MSYS)
			target_link_options(
				"${testName}-shared" PRIVATE -static-libstdc++
							-static-libgcc
			)
		endif()
		add_test(NAME ${testName} COMMAND "${testName}-shared"
							${parameters}
		)
		set_tests_properties(
			${testName}
			PROPERTIES ENVIRONMENT
					"PATH=$<TARGET_FILE_DIR:ixml_shared>\;%PATH%"
		)
	endif()

	if(UPNP_BUILD_STATIC)
		add_executable("${testName}-static" "${sourceFile}")
		target_link_libraries("${testName}-static" PRIVATE ixml_static)
		add_test(NAME "${testName}-static" COMMAND "${testName}-static"
								${parameters}
		)
	endif()
endfunction()
