#include "remaster_gameplay_memory_state.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace craftknight::remaster;

namespace {
int failures=0;
void check(bool condition,const char* message) {
    if(!condition) {
        std::cerr<<"FAIL: "<<message<<'\n';
        ++failures;
    }
}
RemasterGameplayMemoryCondition condition(
    RemasterGameplayMemoryRegion region,std::uint32_t offset,
    std::uint8_t width,std::uint32_t mask,std::uint32_t expected) {
    return {region,offset,width,mask,expected};
}
}

int main() {
    std::string error;
    RemasterGameplayMemoryStateProfile profile;
    profile.fallback_state_id="idle";
    profile.rules={
        {"attack",{
            condition(RemasterGameplayMemoryRegion::Ewram,0x10,1,0x03,0x02),
            condition(RemasterGameplayMemoryRegion::Io,0x00,2,0x0001,0x0001)
        }},
        {"walk",{
            condition(RemasterGameplayMemoryRegion::Ewram,0x10,1,0x03,0x01)
        }},
        {"hitstun",{
            condition(RemasterGameplayMemoryRegion::Iwram,0x04,4,0x0000ff00,0x00005a00)
        }}
    };
    check(validate_remaster_gameplay_memory_state_profile(profile,&error),
          "validates ordered state rules with bounded little-endian reads");

    std::array<std::uint8_t,64> ewram{};
    std::array<std::uint8_t,32> iwram{};
    std::array<std::uint8_t,16> io{};
    RemasterGameplayMemoryView memory{ewram,iwram,io};
    RemasterGameplayMemoryStateSample sample;

    ewram[0x10]=0;
    check(sample_remaster_gameplay_memory_state(profile,memory,&sample,&error)&&
          sample.state_id=="idle"&&sample.used_fallback&&
          sample.matched_rule_index==static_cast<std::size_t>(-1),
          "selects the explicit fallback when no state condition matches");

    ewram[0x10]=1;
    check(sample_remaster_gameplay_memory_state(profile,memory,&sample,&error)&&
          sample.state_id=="walk"&&!sample.used_fallback&&
          sample.matched_rule_index==1,
          "selects the first matching ordered rule");

    ewram[0x10]=2;
    io[0]=1;
    check(sample_remaster_gameplay_memory_state(profile,memory,&sample,&error)&&
          sample.state_id=="attack"&&sample.matched_rule_index==0,
          "requires all conditions in a compound attack rule");

    io[0]=0;
    check(sample_remaster_gameplay_memory_state(profile,memory,&sample,&error)&&
          sample.state_id=="idle"&&sample.used_fallback,
          "does not match a compound rule when one required bit is absent");

    ewram[0x10]=0;
    iwram[0x04]=0x00;
    iwram[0x05]=0x5a;
    check(sample_remaster_gameplay_memory_state(profile,memory,&sample,&error)&&
          sample.state_id=="hitstun",
          "reads a masked 32-bit little-endian field from IWRAM");

    profile.rules[0].all_of[0].width=3;
    check(!validate_remaster_gameplay_memory_state_profile(profile,&error),
          "rejects unsupported memory read widths");
    profile.rules[0].all_of[0]=condition(
        RemasterGameplayMemoryRegion::Ewram,0x10,1,0x100,0);
    check(!validate_remaster_gameplay_memory_state_profile(profile,&error),
          "rejects masks wider than the selected field");
    profile.rules[0].all_of[0]=condition(
        RemasterGameplayMemoryRegion::Ewram,0x10,1,0x03,0x04);
    check(!validate_remaster_gameplay_memory_state_profile(profile,&error),
          "rejects expected bits outside the condition mask");

    profile.rules[0].all_of[0]=condition(
        RemasterGameplayMemoryRegion::Ewram,0x3f,2,0xffff,0);
    check(validate_remaster_gameplay_memory_state_profile(profile,&error),
          "allows a valid rule whose bounds are checked against the runtime view");
    const auto unchanged=sample;
    check(!sample_remaster_gameplay_memory_state(profile,memory,&sample,&error),
          "rejects a condition extending beyond the supplied memory view");
    check(sample.state_id==unchanged.state_id&&
          sample.matched_rule_index==unchanged.matched_rule_index,
          "keeps sample output unchanged after a memory bounds failure");

    profile.rules.push_back(profile.rules.front());
    check(!validate_remaster_gameplay_memory_state_profile(profile,&error),
          "rejects duplicate state IDs");
    profile.rules.pop_back();
    profile.fallback_state_id="../attack";
    check(!validate_remaster_gameplay_memory_state_profile(profile,&error),
          "rejects malformed fallback labels");
    check(!sample_remaster_gameplay_memory_state(profile,memory,nullptr,&error),
          "rejects null sample output");

    if(failures) {
        std::cerr<<failures<<" gameplay memory-state test(s) failed\n";
        return 1;
    }
    std::cout<<"All gameplay memory-state sampler tests passed\n";
    return 0;
}
