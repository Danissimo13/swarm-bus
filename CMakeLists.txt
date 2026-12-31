cmake_minimum_required(VERSION 3.24)
project(swarm-bus VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(cmake/Dependencies.cmake)
include(cmake/EmbedWeb.cmake)

add_library(swarm_core STATIC
  src/domain/agent.cpp
  src/domain/heavy_command_policy.cpp
  src/domain/job_queue.cpp
  src/domain/path_claim.cpp
  src/domain/text_similarity.cpp
  src/domain/work_board.cpp
  src/application/agent_registry.cpp
  src/application/cooperation.cpp
  src/application/correspondence.cpp
  src/application/job_scheduler.cpp
  src/application/message_center.cpp
  src/application/notebook.cpp
  src/application/waiting_room.cpp
  src/application/work_coordinator.cpp)
target_include_directories(swarm_core PUBLIC src)

add_library(swarm_adapters STATIC
  src/infrastructure/bus_client.cpp
  src/infrastructure/command_router.cpp
  src/infrastructure/command_server.cpp
  src/infrastructure/daemon.cpp
  src/infrastructure/event_hub.cpp
  src/infrastructure/project_locator.cpp
  src/infrastructure/settings.cpp
  src/infrastructure/sqlite_store.cpp
  src/infrastructure/system.cpp
  src/infrastructure/web_server.cpp
  src/interface/agent_guide.cpp
  src/interface/autostart.cpp
  src/interface/hook_handler.cpp
  src/interface/job_runner.cpp
  src/interface/mcp_server.cpp
  src/interface/provider_setup.cpp
  src/interface/standby.cpp)
target_link_libraries(swarm_adapters PUBLIC swarm_core nlohmann_json::nlohmann_json
  PRIVATE libzmq-static cppzmq-static httplib::httplib sqlite3_amalgamation swarm_web)
target_compile_definitions(swarm_adapters PUBLIC SWARM_BUS_VERSION="${PROJECT_VERSION}")
if(WIN32)
  target_compile_definitions(swarm_adapters PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
endif()

add_executable(swarm-bus src/interface/main.cpp)
if(WIN32)
  target_sources(swarm-bus PRIVATE packaging/utf8.manifest)
endif()
target_link_libraries(swarm-bus PRIVATE swarm_adapters)

foreach(target swarm_core swarm_adapters swarm-bus)
  target_compile_options(${target} PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W3 /utf-8>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra>)
endforeach()

install(TARGETS swarm-bus RUNTIME DESTINATION bin)

enable_testing()
add_executable(domain_tests tests/domain_tests.cpp)
target_link_libraries(domain_tests PRIVATE swarm_core)
add_test(NAME domain COMMAND domain_tests)
add_executable(bus_tests tests/bus_tests.cpp)
target_link_libraries(bus_tests PRIVATE swarm_adapters)
add_test(NAME bus COMMAND bus_tests)
