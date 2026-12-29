#pragma once

#include "remaster_sprite_animation.h"

#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

// A gameplay state is a verified label supplied by a title-side sampler.
// The bridge deliberately does not infer movement from input, OAM proximity,
// sprite pixels, or undocumented RAM addresses.
struct RemasterGameplayActorAnimationBinding {
    std::string state_id;
    std::string clip_id;
};

struct RemasterGameplayActorAnimationProfile {
    std::uint32_t actor_id=0;
    std::string fallback_state_id;
    std::vector<RemasterGameplayActorAnimationBinding> bindings;
};

// Caller-owned cursor. Frame numbers must be strictly increasing. scene_key
// changes restart the selected clip so animation time cannot leak across maps.
struct RemasterGameplayActorAnimationBridgeState {
    bool initialized=false;
    std::uint64_t last_frame_number=0;
    std::uint32_t scene_key=0;
    std::string active_state_id;
    std::string active_clip_id;
};

// Applies one trusted gameplay observation to the isolated CPU scene.
// delta_ms is measured by the caller; no FPS or capture interval is inferred.
// Player and bridge state are committed only after the complete scene update
// succeeds. A repeated/out-of-order frame is rejected without advancing time.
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
    std::string* error=nullptr);

}  // namespace craftknight::remaster
