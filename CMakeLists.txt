cmake_minimum_required(VERSION 3.16)
project(NossoEmuladorNative LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(nosso_cpu_core STATIC
    native/core/GuestMemory.cpp
    native/core/Aarch64Cpu.cpp
    native/gpu/GpuCommandProcessor.cpp
    native/gpu/GpuAddressSpace.cpp
    native/gpu/GpuCommandQueue.cpp
)
target_include_directories(nosso_cpu_core PUBLIC native/core native/gpu)
target_compile_options(nosso_cpu_core PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    add_executable(nosso_native_tests native/tests/CoreTests.cpp)
    add_executable(nosso_gpu_tests native/tests/GpuCommandProcessorTests.cpp)
    add_executable(nosso_gpu_memory_tests native/tests/GpuAddressSpaceTests.cpp)
    add_executable(nosso_gpu_queue_tests native/tests/GpuCommandQueueTests.cpp)
    add_executable(nosso_fd_source_tests native/tests/FileDescriptorByteSourceTests.cpp native/fs/FileDescriptorByteSource.cpp)
    target_include_directories(nosso_fd_source_tests PRIVATE native/fs)
    target_compile_options(nosso_fd_source_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_fd_source_tests COMMAND nosso_fd_source_tests)
    add_executable(nosso_pfs0_tests native/tests/Pfs0ArchiveTests.cpp native/fs/Pfs0Archive.cpp native/fs/MemoryByteSource.cpp)
    target_include_directories(nosso_pfs0_tests PRIVATE native/fs)
    target_compile_options(nosso_pfs0_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_pfs0_tests COMMAND nosso_pfs0_tests)
    add_executable(nosso_hfs0_tests native/tests/Hfs0ArchiveTests.cpp native/fs/Hfs0Archive.cpp native/fs/MemoryByteSource.cpp)
    target_include_directories(nosso_hfs0_tests PRIVATE native/fs)
    target_compile_options(nosso_hfs0_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_hfs0_tests COMMAND nosso_hfs0_tests)
    target_link_libraries(nosso_gpu_queue_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_gpu_queue_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_gpu_queue_tests COMMAND nosso_gpu_queue_tests)
    target_link_libraries(nosso_gpu_memory_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_gpu_memory_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_gpu_memory_tests COMMAND nosso_gpu_memory_tests)
    target_link_libraries(nosso_gpu_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_gpu_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_gpu_tests COMMAND nosso_gpu_tests)
    target_link_libraries(nosso_native_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_native_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_native_tests COMMAND nosso_native_tests)
endif()
