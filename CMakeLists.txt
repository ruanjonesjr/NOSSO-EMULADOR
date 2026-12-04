cmake_minimum_required(VERSION 3.16)
project(NossoEmuladorNative LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(nosso_cpu_core STATIC
    native/core/GuestMemory.cpp
    native/core/Aarch64Cpu.cpp
    native/core/EmulatorCore.cpp
    native/hle/HandleTable.cpp
    native/hle/KernelSync.cpp
    native/hle/KernelSession.cpp
    native/hle/KernelProcess.cpp
    native/hle/ThreadScheduler.cpp
    native/hle/SvcDispatcher.cpp
    native/gpu/GpuCommandProcessor.cpp
    native/gpu/GpuAddressSpace.cpp
    native/gpu/GpuCommandQueue.cpp
    native/gpu/Maxwell3DEngine.cpp
    native/gpu/MaxwellGpu.cpp
    native/gpu/MaxwellVertexDecoder.cpp
    native/gpu/MaxwellDrawPacket.cpp
    native/gpu/MaxwellSoftwareRasterizer.cpp
    native/gpu/MaxwellFrameQueue.cpp
)
target_include_directories(nosso_cpu_core PUBLIC native/core native/gpu)
target_compile_options(nosso_cpu_core PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
    add_executable(nosso_svc_dispatcher_tests native/tests/SvcDispatcherTests.cpp)
    target_link_libraries(nosso_svc_dispatcher_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_svc_dispatcher_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_svc_dispatcher_tests COMMAND nosso_svc_dispatcher_tests)
    add_executable(nosso_native_tests native/tests/CoreTests.cpp)
    add_executable(nosso_emulator_core_tests native/tests/EmulatorCoreTests.cpp)
    target_link_libraries(nosso_emulator_core_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_emulator_core_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_emulator_core_tests COMMAND nosso_emulator_core_tests)
    add_executable(nosso_gpu_tests native/tests/GpuCommandProcessorTests.cpp)
    add_executable(nosso_gpu_memory_tests native/tests/GpuAddressSpaceTests.cpp)
    add_executable(nosso_gpu_queue_tests native/tests/GpuCommandQueueTests.cpp)
    add_executable(nosso_maxwell_tests native/tests/Maxwell3DEngineTests.cpp)
    add_executable(nosso_maxwell_gpu_tests native/tests/MaxwellGpuTests.cpp)
    add_executable(nosso_software_rasterizer_tests native/tests/MaxwellSoftwareRasterizerTests.cpp)
    target_link_libraries(nosso_software_rasterizer_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_software_rasterizer_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_software_rasterizer_tests COMMAND nosso_software_rasterizer_tests)
    target_link_libraries(nosso_maxwell_gpu_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_maxwell_gpu_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_maxwell_gpu_tests COMMAND nosso_maxwell_gpu_tests)
    add_executable(nosso_maxwell_frame_queue_tests native/tests/MaxwellFrameQueueTests.cpp)
    target_link_libraries(nosso_maxwell_frame_queue_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_maxwell_frame_queue_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_maxwell_frame_queue_tests COMMAND nosso_maxwell_frame_queue_tests)
    add_executable(nosso_nso_tests native/tests/NsoImageTests.cpp native/fs/NsoImage.cpp native/fs/Lz4Block.cpp native/fs/MemoryByteSource.cpp)
    target_include_directories(nosso_nso_tests PRIVATE native/fs)
    target_compile_options(nosso_nso_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_nso_tests COMMAND nosso_nso_tests)
    add_executable(nosso_nso_loader_tests
        native/tests/NsoLoaderTests.cpp
        native/fs/NsoImage.cpp
        native/fs/NsoLoader.cpp
        native/fs/Lz4Block.cpp
        native/fs/MemoryByteSource.cpp
        native/core/GuestMemory.cpp
        native/hle/KernelProcess.cpp
        native/hle/HandleTable.cpp
    )
    target_include_directories(nosso_nso_loader_tests PRIVATE native/fs native/core native/hle)
    target_compile_options(nosso_nso_loader_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_nso_loader_tests COMMAND nosso_nso_loader_tests)
    add_executable(nosso_xci_tests native/tests/XciImageTests.cpp native/fs/XciImage.cpp native/fs/Hfs0Archive.cpp native/fs/MemoryByteSource.cpp)
    target_include_directories(nosso_xci_tests PRIVATE native/fs)
    target_compile_options(nosso_xci_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_xci_tests COMMAND nosso_xci_tests)
    add_executable(nosso_fd_source_tests native/tests/FileDescriptorByteSourceTests.cpp native/fs/FileDescriptorByteSource.cpp)
    target_include_directories(nosso_fd_source_tests PRIVATE native/fs)
    target_compile_options(nosso_fd_source_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_fd_source_tests COMMAND nosso_fd_source_tests)
    add_executable(nosso_pfs0_tests native/tests/Pfs0ArchiveTests.cpp native/fs/Pfs0Archive.cpp native/fs/MemoryByteSource.cpp)
    target_include_directories(nosso_pfs0_tests PRIVATE native/fs)
    target_compile_options(nosso_pfs0_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_pfs0_tests COMMAND nosso_pfs0_tests)
    add_executable(nosso_hfs0_tests native/tests/Hfs0ArchiveTests.cpp native/fs/Hfs0Archive.cpp native/fs/MemoryByteSource.cpp)
    add_executable(nosso_nca_pfs0_tests native/tests/NcaPfs0SectionTests.cpp native/fs/NcaPfs0Section.cpp native/fs/Pfs0Archive.cpp native/fs/MemoryByteSource.cpp)
    target_include_directories(nosso_nca_pfs0_tests PRIVATE native/fs)
    target_compile_options(nosso_nca_pfs0_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_nca_pfs0_tests COMMAND nosso_nca_pfs0_tests)
    add_executable(nosso_nca_tests native/tests/NcaHeaderTests.cpp native/fs/NcaHeader.cpp native/fs/MemoryByteSource.cpp)
    add_executable(nosso_nca_section_view_tests native/tests/NcaSectionViewTests.cpp native/fs/MemoryByteSource.cpp)
    target_include_directories(nosso_nca_section_view_tests PRIVATE native/fs)
    target_compile_options(nosso_nca_section_view_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_nca_section_view_tests COMMAND nosso_nca_section_view_tests)
    target_include_directories(nosso_nca_tests PRIVATE native/fs)
    target_compile_options(nosso_nca_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_nca_tests COMMAND nosso_nca_tests)
    target_include_directories(nosso_hfs0_tests PRIVATE native/fs)
    target_compile_options(nosso_hfs0_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_hfs0_tests COMMAND nosso_hfs0_tests)
    target_link_libraries(nosso_gpu_queue_tests PRIVATE nosso_cpu_core)
    target_link_libraries(nosso_maxwell_tests PRIVATE nosso_cpu_core)
    target_compile_options(nosso_maxwell_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME nosso_maxwell_tests COMMAND nosso_maxwell_tests)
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
