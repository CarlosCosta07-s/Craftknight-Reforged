#include "remaster_gameplay_memory_state.h"

#include <set>
#include <utility>

namespace craftknight::remaster {
namespace {

constexpr std::size_t kMaximumRules=32;
constexpr std::size_t kMaximumConditionsPerRule=16;

void set_error(std::string* error,const char* message) {
    if(error)*error=message;
}

bool valid_state_id(const std::string& id) noexcept {
    if(id.empty()||id.size()>64)return false;
    for(const char raw:id) {
        const unsigned char c=static_cast<unsigned char>(raw);
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;
    }
    return true;
}

std::uint32_t width_mask(std::uint8_t width) noexcept {
    switch(width) {
    case 1:return 0xffu;
    case 2:return 0xffffu;
    case 4:return 0xffffffffu;
    default:return 0u;
    }
}

std::span<const std::uint8_t> region_bytes(
    const RemasterGameplayMemoryView& memory,
    RemasterGameplayMemoryRegion region) noexcept {
    switch(region) {
    case RemasterGameplayMemoryRegion::Ewram:return memory.ewram;
    case RemasterGameplayMemoryRegion::Iwram:return memory.iwram;
    case RemasterGameplayMemoryRegion::Io:return memory.io;
    }
    return {};
}

bool validate_condition(const RemasterGameplayMemoryCondition& condition) noexcept {
    const std::uint32_t valid_mask=width_mask(condition.width);
    return valid_mask!=0&&condition.mask!=0&&
           (condition.mask&~valid_mask)==0&&
           (condition.expected&~condition.mask)==0&&
           static_cast<unsigned>(condition.region)<=
               static_cast<unsigned>(RemasterGameplayMemoryRegion::Io);
}

bool read_condition_value(
    const RemasterGameplayMemoryView& memory,
    const RemasterGameplayMemoryCondition& condition,
    std::uint32_t* output) noexcept {
    if(output==nullptr)return false;
    const auto bytes=region_bytes(memory,condition.region);
    const std::size_t offset=condition.offset;
    const std::size_t width=condition.width;
    if(width==0||offset>bytes.size()||width>bytes.size()-offset)return false;
    std::uint32_t value=0;
    for(std::size_t index=0;index<width;++index) {
        value|=static_cast<std::uint32_t>(bytes[offset+index])<<
               static_cast<unsigned>(index*8u);
    }
    *output=value;
    return true;
}

}  // namespace

bool validate_remaster_gameplay_memory_state_profile(
    const RemasterGameplayMemoryStateProfile& profile,
    std::string* error) {
    if(!valid_state_id(profile.fallback_state_id)||
       profile.rules.size()>kMaximumRules) {
        set_error(error,"gameplay memory state profile fallback or rule count is invalid");
        return false;
    }
    std::set<std::string> seen_ids;
    for(const RemasterGameplayMemoryStateRule& rule:profile.rules) {
        if(!valid_state_id(rule.state_id)||rule.all_of.empty()||
           rule.all_of.size()>kMaximumConditionsPerRule||
           !seen_ids.insert(rule.state_id).second) {
            set_error(error,"gameplay memory state rule ID or condition count is invalid");
            return false;
        }
        for(const RemasterGameplayMemoryCondition& condition:rule.all_of) {
            if(!validate_condition(condition)) {
                set_error(error,"gameplay memory state rule contains an invalid condition");
                return false;
            }
        }
    }
    if(error)error->clear();
    return true;
}

bool sample_remaster_gameplay_memory_state(
    const RemasterGameplayMemoryStateProfile& profile,
    const RemasterGameplayMemoryView& memory,
    RemasterGameplayMemoryStateSample* output,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"gameplay memory state sample output pointer is null");
        return false;
    }
    if(!validate_remaster_gameplay_memory_state_profile(profile,error))return false;

    RemasterGameplayMemoryStateSample sample;
    sample.state_id=profile.fallback_state_id;
    for(std::size_t rule_index=0;rule_index<profile.rules.size();++rule_index) {
        const RemasterGameplayMemoryStateRule& rule=profile.rules[rule_index];
        bool matches=true;
        for(const RemasterGameplayMemoryCondition& condition:rule.all_of) {
            std::uint32_t observed=0;
            if(!read_condition_value(memory,condition,&observed)) {
                set_error(error,"gameplay memory state condition reads outside its supplied memory view");
                return false;
            }
            if((observed&condition.mask)!=condition.expected) {
                matches=false;
                break;
            }
        }
        if(matches) {
            sample.state_id=rule.state_id;
            sample.matched_rule_index=rule_index;
            sample.used_fallback=false;
            break;
        }
    }
    *output=std::move(sample);
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
