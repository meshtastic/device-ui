cmake_minimum_required(VERSION 3.15)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(device_ui_storage_sync_tests LANGUAGES CXX)
    include(CTest)
    include(FetchContent)
    set(ENABLE_DOCTESTS ON)
    include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/Doctest.cmake)
endif()

find_package(Threads REQUIRED)
set(storage_root ${CMAKE_CURRENT_SOURCE_DIR}/../..)

add_executable(storage_sync_tests
    ../test_main.cpp
    test_PosixSync.cpp
    test_FatFsSync.cpp
    test_KeyBackup.cpp
    test_RemoteSync.cpp
    ${storage_root}/source/storage/IStorage.cpp
    ${storage_root}/source/storage/KeyBackup.cpp
    ${storage_root}/source/storage/PosixStorage.cpp
    ${storage_root}/source/storage/FatFsStorage.cpp
    ${storage_root}/source/storage/RemoteStorage.cpp
    ${storage_root}/source/util/ISpiLock.cpp
)
target_compile_features(storage_sync_tests PRIVATE cxx_std_20)
target_compile_definitions(storage_sync_tests PRIVATE ARDUINO_ARCH_ESP32)
target_include_directories(storage_sync_tests PRIVATE stubs ${storage_root}/include)
target_link_libraries(storage_sync_tests PRIVATE doctest::doctest Threads::Threads)
set_target_properties(storage_sync_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_definitions(storage_sync_tests PRIVATE STORAGE_SYNC_WRAP_FSYNC)
    target_link_options(storage_sync_tests PRIVATE "-Wl,--wrap=fsync")
endif()

add_test(NAME storage_sync_tests COMMAND storage_sync_tests)
