include(FetchContent)

set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)

set(BUILD_SHARED OFF)
set(BUILD_STATIC ON)
set(BUILD_TESTS OFF)
set(ZMQ_BUILD_TESTS OFF)
set(WITH_LIBSODIUM OFF)
set(ENABLE_CURVE OFF)
set(ENABLE_WS OFF)
set(WITH_TLS OFF)
set(WITH_NSS OFF)
set(WITH_DOCS OFF)
set(WITH_PERF_TOOL OFF)
set(ENABLE_CPACK OFF)
set(CPPZMQ_BUILD_TESTS OFF)
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF)
set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF)

FetchContent_Declare(ZeroMQ
  URL https://github.com/zeromq/libzmq/releases/download/v4.3.5/zeromq-4.3.5.tar.gz
  EXCLUDE_FROM_ALL OVERRIDE_FIND_PACKAGE)
FetchContent_Declare(cppzmq
  URL https://github.com/zeromq/cppzmq/archive/refs/tags/v4.11.0.tar.gz
  EXCLUDE_FROM_ALL)
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  EXCLUDE_FROM_ALL)
FetchContent_Declare(httplib
  URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.72.0.tar.gz
  EXCLUDE_FROM_ALL)
FetchContent_Declare(sqlite3
  URL https://www.sqlite.org/2025/sqlite-amalgamation-3500400.zip)
FetchContent_MakeAvailable(ZeroMQ cppzmq nlohmann_json httplib sqlite3)

add_library(sqlite3_amalgamation STATIC ${sqlite3_SOURCE_DIR}/sqlite3.c)
target_include_directories(sqlite3_amalgamation SYSTEM PUBLIC ${sqlite3_SOURCE_DIR})
target_compile_definitions(sqlite3_amalgamation PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0)
find_package(Threads REQUIRED)
target_link_libraries(sqlite3_amalgamation PUBLIC Threads::Threads)
