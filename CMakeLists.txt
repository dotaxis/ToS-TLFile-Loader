cmake_minimum_required(VERSION 3.20)
project(TLFileMultiLoader)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

# Find source files
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "source/*.cpp")
file(GLOB_RECURSE INCLUDES CONFIGURE_DEPENDS "include/*.h")

# Initialize target — output is dinput8.dll (proxy DLL)
set(TARGET_NAME "dinput8")
add_library(${TARGET_NAME} SHARED ${SOURCES} ${INCLUDES}
    "source/dinput8.def")
target_include_directories(${TARGET_NAME} PRIVATE include)
set_property(TARGET ${TARGET_NAME} PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
