#include "mod_function_hooks.h"
#include "title_function_hooks.h"

#include <cassert>
#include <cstdint>

namespace {
int g_title_calls = 0;
int g_mod_calls = 0;

int title_callback(std::uint32_t, int, ArmCpuState* cpu) {
    ++g_title_calls;
    cpu->R[0] = 0xC0FFEEu;
    return 1;
}

int mod_callback(std::uint32_t, int, ArmCpuState* cpu) {
    ++g_mod_calls;
    cpu->R[1] = 0xBADC0DEu;
    return 1;
}
}  // namespace

int main() {
    constexpr std::uint32_t address = 0x08001234u;
    assert(gba_title_register_function_hook(
        "craftknight.test.native", address, 1, title_callback));
    assert(gba_mod_register_function_entry_plugin(
        "community.test.mod", address, 1, mod_callback));
    assert(gba_title_set_function_hook_enabled("craftknight.test.native", 1));
    assert(gba_mod_set_function_hook_enabled("community.test.mod", 1));

    ArmCpuState cpu{};
    assert(gba_mod_function_entry(address, 1, &cpu) == 1);
    assert(g_mod_calls == 1);
    assert(cpu.R[1] == 0xBADC0DEu);
    assert(gba_title_function_entry(address, 1, &cpu) == 1);
    assert(g_title_calls == 1);
    assert(cpu.R[0] == 0xC0FFEEu);

    // Community package activation resets community hooks, not title-owned hooks.
    gba_mod_disable_all_function_hooks();
    assert(gba_mod_function_entry(address, 1, &cpu) == 0);
    assert(g_mod_calls == 1);
    assert(gba_title_function_entry(address, 1, &cpu) == 1);
    assert(g_title_calls == 2);
    assert(cpu.R[0] == 0xC0FFEEu);
    return 0;
}
