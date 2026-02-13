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

add_executable(tsctl tools/tsctl.cpp)
target_link_libraries(tsctl PRIVATE tickstore_core)

install(TARGETS tsctl RUNTIME DESTINATION bin)
