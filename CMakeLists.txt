cmake_minimum_required(VERSION 3.20)
project(UniversalDownloadManager VERSION 2.2.9 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(unofficial-sqlite3 CONFIG QUIET)
if(NOT unofficial-sqlite3_FOUND)
    find_package(SQLite3 REQUIRED)
endif()
find_package(LibtorrentRasterbar CONFIG REQUIRED)

set(UDM_CORE_SOURCES
    src/storage/Database.cpp
    src/core/NetworkInterface.cpp
    src/core/TorrentEngine.cpp
    src/core/DownloadTask.cpp
    src/core/Orchestrator.cpp
    src/core/Updater.cpp
    src/net/ExtensionBridge.cpp
)

add_library(udm_core STATIC ${UDM_CORE_SOURCES})
target_include_directories(udm_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(udm_core PUBLIC
    CURL::libcurl
    OpenSSL::SSL
    OpenSSL::Crypto
    $<IF:$<BOOL:${unofficial-sqlite3_FOUND}>,unofficial::sqlite3::sqlite3,SQLite::SQLite3>
    LibtorrentRasterbar::torrent-rasterbar
)

if(WIN32)
    target_compile_definitions(udm_core PUBLIC
        UNICODE
        _UNICODE
        _WIN32_WINNT=0x0A00
        _CRT_SECURE_NO_WARNINGS
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        TORRENT_LINKING_SHARED
        BOOST_ASIO_NO_DEPRECATED
        BOOST_SYSTEM_USE_UTF8
        TORRENT_ABI_VERSION=2
        TORRENT_USE_OPENSSL
        TORRENT_USE_LIBCRYPTO
        TORRENT_SSL_PEERS
    )
    target_link_libraries(udm_core PUBLIC ws2_32 iphlpapi shell32 advapi32)

    add_executable(UDM WIN32 src/win/WinMain.cpp)
    target_link_libraries(UDM PRIVATE udm_core comctl32 shell32 advapi32)

    add_executable(udm_native_host src/net/udm_native_host.cpp)
    target_compile_definitions(udm_native_host PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

enable_testing()
add_executable(test_suite tests/test_suite.cpp)
target_link_libraries(test_suite PRIVATE udm_core)
add_test(NAME test_suite COMMAND test_suite)

add_executable(test_audit_suite tests/test_audit_suite.cpp)
target_link_libraries(test_audit_suite PRIVATE udm_core)
add_test(NAME test_audit_suite COMMAND test_audit_suite)
