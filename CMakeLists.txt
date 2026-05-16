cmake_minimum_required(VERSION 3.20)

project(EntropyAnalyzerWui LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(thirdparty/wui/src)

add_executable(EntropyAnalyzerWui WIN32
    src/Main.cpp
    src/EntropyCore.cpp
    src/EntropyCore.h
    src/Resource.h
    src/entropy_wui.rc
)

target_include_directories(EntropyAnalyzerWui PRIVATE
    src
    thirdparty/wui/include
    thirdparty/wui/thirdparty
)

target_link_libraries(EntropyAnalyzerWui PRIVATE wui)
