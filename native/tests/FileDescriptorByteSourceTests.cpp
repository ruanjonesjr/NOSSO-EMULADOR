#include "FileDescriptorByteSource.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <unistd.h>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
}

int main() {
    FILE* file = std::tmpfile();
    require(file != nullptr, "create temporary file");
    const char payload[] = "NSP-random-access";
    require(std::fwrite(payload, 1, sizeof(payload) - 1, file) == sizeof(payload) - 1,
            "write temporary payload");
    require(std::fflush(file) == 0, "flush temporary payload");

    nosso::fs::FileDescriptorByteSource source(
            ::fileno(file), static_cast<uint64_t>(sizeof(payload) - 1));
    char slice[5]{};
    require(source.size() == sizeof(payload) - 1, "reported file size");
    require(source.read(4, slice, 4), "read positional slice");
    require(std::memcmp(slice, "rand", 4) == 0, "slice contents");
    require(!source.read(source.size() - 2, slice, 4), "reject read beyond end");
    require(!source.read(source.size(), slice, 1), "reject offset at end with data");
    require(source.read(source.size(), nullptr, 0), "allow empty read at end");

    nosso::fs::FileDescriptorByteSource subrange(::fileno(file), 4, 4);
    char nested[4]{};
    require(subrange.read(0, nested, sizeof(nested)), "read subrange");
    require(std::memcmp(nested, "rand", 4) == 0, "subrange starts at base offset");
    require(!subrange.read(3, nested, 2), "reject read beyond subrange");

    std::fclose(file);
    std::cout << "All file descriptor byte source tests passed\n";
    return 0;
}
