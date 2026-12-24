# A product outside the KNstaX tree. It finds an installed KNstaX, so nothing
# here can lean on the stack's sources or on its build. See README.md.
cmake_minimum_required(VERSION 3.22)
project(custom_product LANGUAGES CXX)

find_package(KNstaX CONFIG REQUIRED)

add_executable(custom_product main.cpp)
target_link_libraries(custom_product PRIVATE KNX::knx_core)

enable_testing()
add_test(NAME custom_product COMMAND custom_product)
set_tests_properties(custom_product PROPERTIES TIMEOUT 60)
