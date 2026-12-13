cmake_minimum_required(VERSION 3.16)
project(nwipe_grid_cpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

add_executable(nwipe_grid_cpp main.cpp)
target_link_libraries(nwipe_grid_cpp PRIVATE Qt6::Widgets Qt6::Network)
