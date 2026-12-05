#===============#
#    irx_host   #
#===============#

# Protocol test for tools/irx/arsh_host.cpp: it starts the built host, speaks irx's line protocol
# and checks the known answers of every result layout. irx itself is not needed, so the test runs
# wherever the host builds.

set(TEST_NAME irx_host_test)
add_definitions("-DARSH_HOST_PATH=\"${CMAKE_BINARY_DIR}/tools/irx/arsh_host\"")
add_executable(${TEST_NAME}
        irx_host_test.cpp
)
target_link_libraries(${TEST_NAME} gtest gtest_main test_common)
add_dependencies(${TEST_NAME} arsh_host)
add_test(${TEST_NAME} ${TEST_NAME})
