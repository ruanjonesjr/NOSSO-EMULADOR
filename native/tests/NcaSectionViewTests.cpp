#include "NcaSectionView.hpp"
#include "MemoryByteSource.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
void readsOnlySelectedSection() {
    std::vector<uint8_t> bytes(64);
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<uint8_t>(i);
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes));
    nosso::fs::NcaSection section{16, 12, true};
    auto view = nosso::fs::NcaSectionView::open(source, section);
    require(static_cast<bool>(view), "open valid section");
    require(view->size() == 12, "view has section length");
    uint8_t data[4]{};
    require(view->read(0, data, sizeof(data)), "read section start");
    require(data[0] == 16 && data[3] == 19, "section offsets are translated");
    require(view->read(8, data, sizeof(data)), "read section end");
    require(data[0] == 24 && data[3] == 27, "end read stays in section");
    require(!view->read(9, data, sizeof(data)), "reject read crossing section end");
}
void rejectsInvalidRanges() {
    auto source = std::make_shared<nosso::fs::MemoryByteSource>(std::vector<uint8_t>(32, 0xA5));
    require(!nosso::fs::NcaSectionView::open(source, {0, 8, false}), "reject absent section");
    require(!nosso::fs::NcaSectionView::open(source, {28, 8, true}), "reject section past file end");
    require(!nosso::fs::NcaSectionView::open(source, {0, 0, true}), "reject empty section");
    require(!nosso::fs::NcaSectionView::open({}, {0, 8, true}), "reject null source");
}
}
int main() {
    readsOnlySelectedSection();
    rejectsInvalidRanges();
    std::cout << "All NCA section view tests passed\n";
    return 0;
}
