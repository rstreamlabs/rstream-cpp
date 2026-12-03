# See LICENSE file in the project root for license information.

# process tests

add_test_target(${PROJECT_NAME}-test-io-rstrm-convert test_io_rstrm_convert.cpp ${PROJECT_NAME}::io-rstrm ${PROJECT_NAME}::io-rstrm-protobuf)
target_include_directories(${PROJECT_NAME}-test-io-rstrm-convert SYSTEM PRIVATE ${PROJECT_BINARY_DIR}/lib/rstream/io-rstrm/generated-cpp-sources)
add_test_target(${PROJECT_NAME}-test-io-rstrm-config test_io_rstrm_config.cpp ${PROJECT_NAME}::io-rstrm Boost::url)
add_test_target(${PROJECT_NAME}-test-io-rstrm-handshake test_io_rstrm_handshake.cpp ${PROJECT_NAME}::io-rstrm ${PROJECT_NAME}::io-rstrm-protobuf)
target_include_directories(${PROJECT_NAME}-test-io-rstrm-handshake SYSTEM PRIVATE ${PROJECT_BINARY_DIR}/lib/rstream/io-rstrm/generated-cpp-sources)
add_test_target(${PROJECT_NAME}-test-io-rstrm-control-channel test_io_rstrm_control_channel.cpp ${PROJECT_NAME}::io-rstrm ${PROJECT_NAME}::io-rstrm-protobuf ${PROJECT_NAME}::${PROJECT_NAME})
target_include_directories(${PROJECT_NAME}-test-io-rstrm-control-channel SYSTEM PRIVATE ${PROJECT_BINARY_DIR}/lib/rstream/io-rstrm/generated-cpp-sources)
rstream_enable_runtime_plugins(${PROJECT_NAME}-test-io-rstrm-control-channel ${PROJECT_NAME}-plugin-io-generic ${PROJECT_NAME}-plugin-io-rstrm)
add_test_target(${PROJECT_NAME}-test-io-rstrm-endpoint test_io_rstrm_endpoint.cpp ${PROJECT_NAME}::io-rstrm Boost::url)
add_test_target(${PROJECT_NAME}-test-io-rstrm-format test_io_rstrm_format.cpp ${PROJECT_NAME}::io-rstrm)
add_test_target(${PROJECT_NAME}-test-io-rstrm-beast test_io_rstrm_beast.cpp ${PROJECT_NAME}::io-rstrm)

add_executable(${PROJECT_NAME}-test-io-rstrm-inventory test_io_rstrm_inventory.cpp)
target_include_directories(${PROJECT_NAME}-test-io-rstrm-inventory PRIVATE ${PROJECT_SOURCE_DIR}/test/support)
target_link_libraries(${PROJECT_NAME}-test-io-rstrm-inventory PRIVATE ${PROJECT_NAME}::io-rstrm ${PROJECT_NAME}::${PROJECT_NAME})
rstream_enable_runtime_plugins(${PROJECT_NAME}-test-io-rstrm-inventory ${PROJECT_NAME}-plugin-io-generic ${PROJECT_NAME}-plugin-io-rstrm)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME ${PROJECT_NAME}-test-io-rstrm-inventory COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/inventory_fixture.py $<TARGET_FILE:${PROJECT_NAME}-test-io-rstrm-inventory>)
rstream_configure_test(${PROJECT_NAME}-test-io-rstrm-inventory)
set_property(GLOBAL APPEND PROPERTY RSTREAM_TEST_TARGETS ${PROJECT_NAME}-test-io-rstrm-inventory)
