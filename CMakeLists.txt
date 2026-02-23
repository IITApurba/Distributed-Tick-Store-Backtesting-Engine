cmake_minimum_required(VERSION 3.20)
project(tickstore VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(TICKSTORE_NATIVE "Tune for the build machine" OFF)
# AUTO builds a feature when its libraries are installed; ON requires them.
set(TICKSTORE_WITH_GRPC AUTO CACHE STRING "gRPC coordinator and worker: AUTO, ON or OFF")
set(TICKSTORE_WITH_ARROW AUTO CACHE STRING "Apache Arrow IPC import/export: AUTO, ON or OFF")

find_package(Threads REQUIRED)

add_library(tickstore_core
  src/common/status.cpp
  src/common/hash.cpp
  src/common/logging.cpp
  src/common/thread_pool.cpp
  src/common/args.cpp
  src/codec/bitpack.cpp
  src/codec/bitpack_avx2.cpp
  src/codec/column_codec.cpp
  src/codec/block_codec.cpp
  src/io/file.cpp
  src/io/pread_backend.cpp
  src/io/uring_backend.cpp
  src/storage/format.cpp
  src/storage/segment_writer.cpp
  src/storage/segment_reader.cpp
  src/storage/catalog.cpp
  src/storage/ingest.cpp
  src/storage/compaction.cpp
  src/query/cursor.cpp
  src/query/asof_join.cpp
  src/query/aggregate.cpp
  src/backtest/portfolio.cpp
  src/backtest/execution.cpp
  src/backtest/risk.cpp
  src/backtest/strategies.cpp
  src/backtest/engine.cpp
  src/backtest/report.cpp
  src/cluster/task.cpp
  src/cluster/coordinator.cpp
  src/cluster/worker.cpp
  src/cluster/checkpoint_store.cpp
  src/cluster/local_cluster.cpp
  src/arrow/export.cpp)
target_include_directories(tickstore_core PUBLIC include)
target_link_libraries(tickstore_core PUBLIC Threads::Threads)
target_compile_options(tickstore_core PRIVATE -Wall -Wextra -Wpedantic)
if(TICKSTORE_NATIVE)
  target_compile_options(tickstore_core PUBLIC -march=native)
endif()

set(USE_ARROW ${TICKSTORE_WITH_ARROW})
if(TICKSTORE_WITH_ARROW STREQUAL "AUTO")
  find_package(Arrow QUIET)
  set(USE_ARROW ${Arrow_FOUND})
endif()
message(STATUS "tickstore: Arrow ${USE_ARROW}")
if(USE_ARROW)
  find_package(Arrow REQUIRED)
  target_sources(tickstore_core PRIVATE src/arrow/arrow_io.cpp)
  target_link_libraries(tickstore_core PUBLIC Arrow::arrow_shared)
  target_compile_definitions(tickstore_core PUBLIC TICKSTORE_WITH_ARROW)
endif()

add_executable(tsctl tools/tsctl.cpp)
target_link_libraries(tsctl PRIVATE tickstore_core)

set(USE_GRPC ${TICKSTORE_WITH_GRPC})
if(TICKSTORE_WITH_GRPC STREQUAL "AUTO")
  find_package(Protobuf QUIET)
  find_package(gRPC CONFIG QUIET)
  set(USE_GRPC OFF)
  if(Protobuf_FOUND AND gRPC_FOUND)
    set(USE_GRPC ON)
  endif()
endif()
message(STATUS "tickstore: gRPC ${USE_GRPC}")
if(USE_GRPC)
  find_package(Protobuf REQUIRED)
  find_package(gRPC CONFIG REQUIRED)
  set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/gen)
  file(MAKE_DIRECTORY ${GEN_DIR})
  add_library(tickstore_proto proto/scheduler.proto)
  target_link_libraries(tickstore_proto PUBLIC protobuf::libprotobuf gRPC::grpc++)
  target_include_directories(tickstore_proto PUBLIC ${GEN_DIR})
  protobuf_generate(TARGET tickstore_proto LANGUAGE cpp
    IMPORT_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/proto PROTOC_OUT_DIR ${GEN_DIR})
  protobuf_generate(TARGET tickstore_proto LANGUAGE grpc GENERATE_EXTENSIONS .grpc.pb.h .grpc.pb.cc
    PLUGIN "protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>"
    IMPORT_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/proto PROTOC_OUT_DIR ${GEN_DIR})

  add_executable(tsnode src/rpc/node_main.cpp src/rpc/grpc_server.cpp src/rpc/grpc_client.cpp)
  target_link_libraries(tsnode PRIVATE tickstore_core tickstore_proto)
endif()

install(TARGETS tsctl RUNTIME DESTINATION bin)
