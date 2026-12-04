qt_add_executable(test_version test_version.cpp)
target_link_libraries(test_version PRIVATE Qt6::Test hexcore)
add_test(NAME VersionTest COMMAND test_version)
