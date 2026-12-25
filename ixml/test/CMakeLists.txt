enable_language(CXX)

file(GLOB XML_FILES ${CMAKE_CURRENT_SOURCE_DIR}/testdata/*.xml)

ixml_add_unit_test(test-ixml test_document.c ${XML_FILES})
ixml_add_unit_test(test-ixml-poc-gh-249 poc_gh_249.c "")
ixml_add_unit_test(test-ixml-poc-gh-506 poc_gh_506.c "")
ixml_add_unit_test(test-ixml-poc-gh-517 poc_gh_517.cpp "")
ixml_add_unit_test(test-ixml-attr-ns test_attr_ns.c "")
ixml_add_unit_test(test-ixml-node-reparent test_node_reparent.c "")
ixml_add_unit_test(test-ixml-node-clone-attrs test_node_clone_attrs.c "")
ixml_add_unit_test(test-ixml-node-clone-owner test_node_clone_owner.c "")
ixml_add_unit_test(test-ixml-node-attr-not-child test_node_attr_not_child.c "")
ixml_add_unit_test(test-ixml-node-clone-text test_node_clone_text.c "")
ixml_add_unit_test(test-ixml-attr-set-same test_attr_set_same.c "")
ixml_add_unit_test(test-ixml-node-self-child test_node_self_child.c "")
ixml_add_unit_test(test-ixml-node-insert-self-ref test_node_insert_self_ref.c "")
ixml_add_unit_test(test-ixml-node-insert-null-ref test_node_insert_null_ref.c "")
ixml_add_unit_test(test-ixml-attr-remove-node test_attr_remove_node.c "")
ixml_add_unit_test(test-ixml-attr-remove-ns test_attr_remove_ns.c "")
ixml_add_unit_test(test-ixml-node-last-child test_node_last_child.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-hcx4 poc_ghsa_hcx4.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-hcx4-utf8 poc_ghsa_hcx4_utf8.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-j247-print poc_ghsa_j247_print.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-j247-getbytagname poc_ghsa_j247_getbytagname.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-j247-getbytagnamens poc_ghsa_j247_getbytagnamens.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-j247-clonenode poc_ghsa_j247_clonenode.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-j247-isancestor poc_ghsa_j247_isancestor.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-qp25-getelementbyid poc_ghsa_qp25_getelementbyid.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-qp25-importnode poc_ghsa_qp25_importnode.c "")
# Tests that use small_stack.h run the call under test in a thread. Windows
# threads need no extra library.
if(NOT WIN32)
	foreach(t j247-print j247-getbytagname j247-getbytagnamens
		j247-clonenode j247-isancestor qp25-getelementbyid
		qp25-importnode)
		if(UPNP_BUILD_SHARED)
			target_link_libraries(test-ixml-poc-ghsa-${t}-shared
				PRIVATE Threads::Shared)
		endif()
		if(UPNP_BUILD_STATIC)
			target_link_libraries(test-ixml-poc-ghsa-${t}-static
				PRIVATE Threads::Static)
		endif()
	endforeach()
endif()
ixml_add_unit_test(test-ixml-poc-ghsa-q54q poc_ghsa_q54q.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-xr5m-siblings poc_ghsa_xr5m_siblings.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-xr5m-depth poc_ghsa_xr5m_depth.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-xr5m-attributes poc_ghsa_xr5m_attributes.c "")
ixml_add_unit_test(test-ixml-poc-ghsa-xr5m-prefix poc_ghsa_xr5m_prefix.c "")
ixml_add_unit_test(test-ixml-struct-layout test_struct_layout.c "")
ixml_add_unit_test(test-ixml-parse-empty-cdata test_parse_empty_cdata.c "")
ixml_add_unit_test(test-ixml-parse-cdata-utf8 test_parse_cdata_utf8.c "")
ixml_add_unit_test(test-ixml-parse-invalid-utf8 test_parse_invalid_utf8.c "")

# These tests replace strdup() with their own definition to make it fail.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	ixml_add_unit_test(test-ixml-attr-set-ns-oom test_attr_set_ns_oom.c "")
	ixml_add_unit_test(test-ixml-node-name-oom test_node_name_oom.c "")
	ixml_add_unit_test(test-ixml-node-clone-oom test_node_clone_oom.c "")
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

add_test(NAME ixml_install
	COMMAND ${CMAKE_COMMAND}
		--install ${PUPNP_BINARY_DIR}
		--prefix ${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
		--config $<CONFIG>
    WORKING_DIRECTORY ${PUPNP_BINARY_DIR})

set_tests_properties(ixml_install
	PROPERTIES FIXTURES_SETUP ixml_install)

# CMAKE_GENERATOR_PLATFORM doesn't work in the if
set(GENERATOR ${CMAKE_GENERATOR_PLATFORM})

if(GENERATOR)
	set(PLATFORM "-A ${GENERATOR}")
endif(GENERATOR)

#
# findpackage_test
#
add_test(NAME ixml_find_package_configure
	COMMAND ${CMAKE_COMMAND}
		${PLATFORM}
		-B${CMAKE_CURRENT_BINARY_DIR}/findpackage_test_build
		-DCMAKE_BUILD_TYPE=$<CONFIG>
		-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
		-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
		-DIXML_ROOT=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
		-G "${CMAKE_GENERATOR}"
		-S${CMAKE_CURRENT_BINARY_DIR}/findpackage_test)

add_test(NAME ixml_find_package_build
	COMMAND ${CMAKE_COMMAND}
		--build .
		--config $<CONFIG>
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/findpackage_test_build)

set_tests_properties(ixml_find_package_configure
	PROPERTIES
		FIXTURES_REQUIRED ixml_install
		FIXTURES_SETUP ixml_fp_config)

set_tests_properties(ixml_find_package_build
	PROPERTIES
		FIXTURES_REQUIRED ixml_fp_config
		FIXTURES_SETUP ixml_fp_build)

#
# findpackage_no_components_test
#
add_test(NAME ixml_find_package_no_components_configure
	COMMAND ${CMAKE_COMMAND}
		${PLATFORM}
		-B${CMAKE_CURRENT_BINARY_DIR}/findpackage_no_components_test_build
		-DCMAKE_BUILD_TYPE=$<CONFIG>
		-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
		-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
		-DIXML_ROOT=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
		-G "${CMAKE_GENERATOR}"
		-S${CMAKE_CURRENT_BINARY_DIR}/findpackage_no_components_test)

set_tests_properties(ixml_find_package_no_components_configure
	PROPERTIES
		FIXTURES_REQUIRED ixml_install)

#
# findpackage_no_component_test
#
add_test(NAME ixml_find_package_wrong_components_configure
	COMMAND	${CMAKE_COMMAND}
		${PLATFORM}
		-B${CMAKE_CURRENT_BINARY_DIR}/findpackage_wrong_components_test_build
		-DCMAKE_BUILD_TYPE=$<CONFIG>
		-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
		-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
		-DIXML_ROOT=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
		-G "${CMAKE_GENERATOR}"
		-S${CMAKE_CURRENT_BINARY_DIR}/findpackage_wrong_components_test)

set_tests_properties(ixml_find_package_wrong_components_configure
	PROPERTIES
		FIXTURES_REQUIRED ixml_install
		WILL_FAIL TRUE)

#
# add_subdirectory_test_shared
#
if(UPNP_BUILD_SHARED)
	add_test(NAME ixml_add_subdirectory_configure_shared
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_shared
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_SHARED=ON
			-DUPNP_BUILD_STATIC=OFF
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test)

	add_test(NAME ixml_add_subdirectory_build_shared
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_shared)

	set_tests_properties(ixml_add_subdirectory_configure_shared
		PROPERTIES
			FIXTURES_REQUIRED ixml_install
			FIXTURES_SETUP ixml_as_config_shared)

	set_tests_properties(ixml_add_subdirectory_build_shared
		PROPERTIES
		FIXTURES_REQUIRED ixml_as_config_shared)
endif()

#
# add_subdirectory_test_static
#
if(UPNP_BUILD_STATIC)
	add_test(NAME ixml_add_subdirectory_configure_static
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_static
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_STATIC=ON
			-DUPNP_BUILD_SHARED=OFF
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test)

	add_test(NAME ixml_add_subdirectory_build_static
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_test_build_static)

	set_tests_properties(ixml_add_subdirectory_configure_static
		PROPERTIES
			FIXTURES_REQUIRED ixml_install
			FIXTURES_SETUP ixml_as_config_static)

	set_tests_properties(ixml_add_subdirectory_build_static
		PROPERTIES
		FIXTURES_REQUIRED ixml_as_config_static)
endif()

#
# add_subdirectory_exclude_test_shared
#
if(UPNP_BUILD_STATIC)
	add_test(NAME ixml_add_subdirectory_exclude_configure_shared
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_shared
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_SHARED=ON
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test)

	add_test(NAME ixml_add_subdirectory_exclude_build_shared
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY
			${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_shared)


	set_tests_properties(ixml_add_subdirectory_exclude_configure_shared
		PROPERTIES
			FIXTURES_REQUIRED ixml_install
			FIXTURES_SETUP ixml_asx_config_shared)

	set_tests_properties(ixml_add_subdirectory_exclude_build_shared
		PROPERTIES
			FIXTURES_REQUIRED ixml_asx_config_shared)
endif()

#
# add_subdirectory_exclude_test_static
#
if(UPNP_BUILD_STATIC)
	add_test(NAME ixml_add_subdirectory_exclude_configure_static
		COMMAND ${CMAKE_COMMAND}
			${PLATFORM}
			-B${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_static
			-DCMAKE_BUILD_TYPE=$<CONFIG>
			-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
			-DCMAKE_INSTALL_PREFIX=${CMAKE_CURRENT_BINARY_DIR}/ixml_test_install
			-DDOWNLOAD_AND_BUILD_DEPS=${DOWNLOAD_AND_BUILD_DEPS}
			-DBUILD_TESTING=OFF
			-DUPNP_BUILD_STATIC=ON
			-G "${CMAKE_GENERATOR}"
			-S${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test)

	add_test(NAME ixml_add_subdirectory_exclude_build_static
		COMMAND ${CMAKE_COMMAND} --build . --config $<CONFIG>
		WORKING_DIRECTORY
			${CMAKE_CURRENT_BINARY_DIR}/add_subdirectory_exclude_test_build_static)


	set_tests_properties(ixml_add_subdirectory_exclude_configure_static
		PROPERTIES
			FIXTURES_REQUIRED ixml_install
			FIXTURES_SETUP ixml_asx_config_static)

	set_tests_properties(ixml_add_subdirectory_exclude_build_static
		PROPERTIES
			FIXTURES_REQUIRED ixml_asx_config_static)
endif()