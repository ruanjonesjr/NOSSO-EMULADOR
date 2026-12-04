#include "../hle/SvcDispatcher.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\\n';
        std::exit(1);
    }
}

uint32_t encodeSvc(uint16_t immediate) {
    return 0xD4000001U | (static_cast<uint32_t>(immediate) << 5U);
}

void testRegistrationAndDispatch() {
    nosso::hle::SvcDispatcher dispatcher;
    nosso::hle::SvcContext context{};
    require(!dispatcher.registerHandler(1, {}), "reject empty SVC handler");
    require(dispatcher.registerHandler(0x42, [](nosso::hle::SvcContext& state) {
        state.x[0] = 0x123456789ABCDEF0ULL;
        return nosso::hle::SvcResult::Handled;
    }), "register SVC handler");
    require(!dispatcher.registerHandler(0x42, [](nosso::hle::SvcContext&) {
        return nosso::hle::SvcResult::Handled;
    }), "reject duplicate SVC identifier");
    require(dispatcher.handlerCount() == 1, "count registered SVC handlers");
    require(dispatcher.dispatch(0x42, context) == nosso::hle::SvcResult::Handled,
            "dispatch registered SVC");
    require(context.x[0] == 0x123456789ABCDEF0ULL, "handler mutates guest register context");
    require(dispatcher.dispatch(0x43, context) == nosso::hle::SvcResult::NotImplemented,
            "unknown SVC is reported as unimplemented");
}

void testInstructionDecode() {
    nosso::hle::SvcDispatcher dispatcher;
    nosso::hle::SvcContext context{};
    uint32_t observed = 0;
    require(dispatcher.registerHandler(0xBEEF, [&observed](nosso::hle::SvcContext&) {
        observed = 0xBEEF;
        return nosso::hle::SvcResult::Handled;
    }), "register full-width SVC immediate");
    require(dispatcher.dispatchInstruction(encodeSvc(0xBEEF), context) ==
                nosso::hle::SvcResult::Handled,
            "decode and dispatch SVC immediate");
    require(observed == 0xBEEF, "decoded immediate reaches selected handler");
    require(dispatcher.dispatchInstruction(0xD503201FU, context) ==
                nosso::hle::SvcResult::InvalidCall,
            "reject non-SVC AArch64 instruction");
    require(observed == 0xBEEF, "invalid instruction does not invoke handler");
}

void testHandlerCanModifyRegistryDuringDispatch() {
    nosso::hle::SvcDispatcher dispatcher;
    nosso::hle::SvcContext context{};
    require(dispatcher.registerHandler(7, [&dispatcher](nosso::hle::SvcContext& state) {
        require(dispatcher.unregisterHandler(7), "handler unregisters itself without deadlock");
        require(dispatcher.registerHandler(8, [](nosso::hle::SvcContext& next) {
            next.x[1] = 88;
            return nosso::hle::SvcResult::Handled;
        }), "handler registers a new service during dispatch");
        state.x[0] = 77;
        return nosso::hle::SvcResult::Handled;
    }), "register self-modifying handler");

    require(dispatcher.dispatch(7, context) == nosso::hle::SvcResult::Handled,
            "finish callback after registry mutation");
    require(context.x[0] == 77 && dispatcher.handlerCount() == 1,
            "registry mutation is committed after callback");
    require(dispatcher.dispatch(8, context) == nosso::hle::SvcResult::Handled &&
                context.x[1] == 88,
            "newly registered service is immediately available");
    require(dispatcher.dispatch(7, context) == nosso::hle::SvcResult::NotImplemented,
            "removed service is no longer dispatched");
}

void testHandlerExceptionIsContained() {
    nosso::hle::SvcDispatcher dispatcher;
    nosso::hle::SvcContext context{};
    require(dispatcher.registerHandler(9, [](nosso::hle::SvcContext&) -> nosso::hle::SvcResult {
        throw std::runtime_error("host-side HLE failure");
    }), "register throwing test handler");
    require(dispatcher.dispatch(9, context) == nosso::hle::SvcResult::InvalidCall,
            "contain host exception at HLE boundary");
    require(dispatcher.handlerCount() == 1, "exception does not corrupt handler registry");
}

void testClearAndReinitialize() {
    nosso::hle::SvcDispatcher dispatcher;
    require(dispatcher.registerHandler(1, [](nosso::hle::SvcContext&) {
        return nosso::hle::SvcResult::Handled;
    }), "register before clear");
    dispatcher.clear();
    require(dispatcher.handlerCount() == 0, "clear removes all registered handlers");
    nosso::hle::SvcContext context{};
    require(dispatcher.dispatch(1, context) == nosso::hle::SvcResult::NotImplemented,
            "cleared dispatcher has no stale handler");
    require(dispatcher.registerHandler(1, [](nosso::hle::SvcContext&) {
        return nosso::hle::SvcResult::Handled;
    }), "dispatcher can be reused after clear");
}
}

int main() {
    testRegistrationAndDispatch();
    testInstructionDecode();
    testHandlerCanModifyRegistryDuringDispatch();
    testHandlerExceptionIsContained();
    testClearAndReinitialize();
    std::cout << "All SVC dispatcher tests passed\\n";
    return 0;
}
