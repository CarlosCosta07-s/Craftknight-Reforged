#include "remaster_gameplay_animation_bridge.h"

#include <algorithm>
#include <set>
#include <utility>

namespace craftknight::remaster {
namespace {

void set_error(std::string* error,const char* message) {
    if(error)*error=message;
}

bool valid_key(const std::string& key) noexcept {
    if(key.empty()||key.size()>64)return false;
    for(const char raw:key) {
        const unsigned char c=static_cast<unsigned char>(raw);
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;
    }
    return true;
}

bool validate_profile(
    const RemasterSpriteAnimationActorClipLibrary& library,
    const RemasterGameplayActorAnimationProfile& profile,
    std::string* error) {
    if(library.empty()||profile.actor_id==0||
       library.actor_id()!=profile.actor_id||
       profile.bindings.empty()||profile.bindings.size()>32||
       !valid_key(profile.fallback_state_id)) {
        set_error(error,"gameplay animation profile identity or binding count is invalid");
        return false;
    }
    std::set<std::string> seen_states;
    bool has_fallback=false;
    for(const RemasterGameplayActorAnimationBinding& binding:profile.bindings) {
        if(!valid_key(binding.state_id)||!valid_key(binding.clip_id)||
           !seen_states.insert(binding.state_id).second) {
            set_error(error,"gameplay animation profile has an invalid or duplicate state binding");
            return false;
        }
        if(binding.state_id==profile.fallback_state_id)has_fallback=true;
    }
    if(!has_fallback) {
        set_error(error,"gameplay animation profile does not bind its fallback state");
        return false;
    }
    return true;
}

}  // namespace

bool update_remaster_gameplay_actor_animation(
    const RemasterSpriteAnimationActorClipLibrary& clip_library,
    const RemasterGameplayActorAnimationProfile& profile,
    const std::string& observed_state_id,
    std::uint64_t frame_number,
    std::uint32_t scene_key,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    RemasterGameplayActorAnimationBridgeState* bridge_state,
    Scene* scene,
    std::string* error) {
    if(player==nullptr||bridge_state==nullptr||scene==nullptr) {
        set_error(error,"gameplay animation bridge requires player, bridge state and scene");
        return false;
    }
    if(!validate_profile(clip_library,profile,error))return false;
    if(scene_key==0) {
        set_error(error,"gameplay animation scene key must be nonzero");
        return false;
    }
    if(!observed_state_id.empty()&&!valid_key(observed_state_id)) {
        set_error(error,"observed gameplay state ID is invalid");
        return false;
    }
    if(bridge_state->initialized&&frame_number<=bridge_state->last_frame_number) {
        set_error(error,"gameplay animation observation is duplicate or out of order");
        return false;
    }

    const std::string requested_state=observed_state_id.empty()
        ? profile.fallback_state_id : observed_state_id;
    auto binding=std::find_if(
        profile.bindings.begin(),profile.bindings.end(),
        [&requested_state](const RemasterGameplayActorAnimationBinding& candidate) {
            return candidate.state_id==requested_state;
        });
    if(binding==profile.bindings.end()) {
        binding=std::find_if(
            profile.bindings.begin(),profile.bindings.end(),
            [&profile](const RemasterGameplayActorAnimationBinding& candidate) {
                return candidate.state_id==profile.fallback_state_id;
            });
    }
    if(binding==profile.bindings.end()) {
        set_error(error,"gameplay animation fallback binding is unavailable");
        return false;
    }

    const bool scene_changed=!bridge_state->initialized||
                             bridge_state->scene_key!=scene_key;
    RemasterSpriteAnimationActorPlayer next_player=*player;
    if(scene_changed||next_player.actor_id!=profile.actor_id||
       next_player.active_clip_id!=binding->clip_id) {
        if(!select_remaster_sprite_animation_actor_clip(
               clip_library,binding->clip_id,true,&next_player,error))return false;
    }

    if(!update_remaster_sprite_animation_actor_scene(
           clip_library,delta_ms,mapping,&next_player,scene,error))return false;

    RemasterGameplayActorAnimationBridgeState next_state;
    next_state.initialized=true;
    next_state.last_frame_number=frame_number;
    next_state.scene_key=scene_key;
    next_state.active_state_id=binding->state_id;
    next_state.active_clip_id=binding->clip_id;
    *player=std::move(next_player);
    *bridge_state=std::move(next_state);
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
