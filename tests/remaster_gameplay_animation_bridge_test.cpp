#include "remaster_gameplay_animation_bridge.h"

#include <cstdint>
#include <iostream>
#include <memory>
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
std::shared_ptr<const RemasterSpriteAnimationCatalog> make_catalog(
    std::uint8_t first_red,std::uint8_t second_red) {
    auto catalog=std::make_shared<RemasterSpriteAnimationCatalog>();
    catalog->source_rom_sha1="cbc4382b1fff2e1b2d3112ae8fbf290aec662121";
    RemasterSpriteAnimationTrack track;
    track.oam_index=4;
    track.segment=1;
    for(std::uint16_t index=0;index<2;++index) {
        RemasterSpriteAnimationFrame frame;
        frame.source_frame_index=index;
        frame.duration_ms=100;
        frame.screen_x=12;
        frame.screen_y=24;
        frame.tile_number=1;
        frame.color_depth=4;
        frame.palette_bank=1;
        frame.priority=1;
        frame.texture.width=1;
        frame.texture.height=1;
        frame.texture.texels.push_back({
            index==0?first_red:second_red,30,40,255
        });
        track.frames.push_back(std::move(frame));
    }
    track.total_duration_ms=200;
    catalog->tracks.push_back(std::move(track));
    return catalog;
}
RemasterSpriteAnimationActorClip make_clip(
    const std::string& id,std::uint8_t first_red,std::uint8_t second_red,bool loop) {
    RemasterSpriteAnimationActorDefinition actor;
    actor.actor_id=77;
    actor.parts={{0,700}};
    return {id,make_catalog(first_red,second_red),std::move(actor),loop};
}
PixelSprite unrelated_sprite() {
    PixelSprite sprite;
    sprite.id=900;
    sprite.texture.width=1;
    sprite.texture.height=1;
    sprite.texture.texels={{1,2,3,255}};
    sprite.foot_position={0,0,0};
    return sprite;
}
}

int main() {
    std::string error;
    ScreenWorldMapping mapping;
    std::vector<RemasterSpriteAnimationActorClip> clips{
        make_clip("idle",10,20,true),
        make_clip("walk",70,80,true),
        make_clip("attack",130,140,false)
    };
    RemasterSpriteAnimationActorClipLibrary library;
    check(prepare_remaster_sprite_animation_actor_clip_library(
              clips,77,&library,&error),
          "prepares the captured clip library used by the gameplay bridge");

    RemasterGameplayActorAnimationProfile profile;
    profile.actor_id=77;
    profile.fallback_state_id="idle";
    profile.bindings={{"idle","idle"},{"walk","walk"},{"attack","attack"}};

    RemasterSpriteAnimationActorPlayer player;
    RemasterGameplayActorAnimationBridgeState bridge;
    Scene scene;
    scene.sprites.push_back(unrelated_sprite());

    check(update_remaster_gameplay_actor_animation(
              library,profile,"idle",1,100,0,mapping,
              &player,&bridge,&scene,&error),
          "maps the first verified idle observation into the CPU scene");
    check(player.actor_id==77&&player.active_clip_id=="idle"&&
          player.elapsed_ms==0&&bridge.last_frame_number==1,
          "commits the initial actor clip and observation cursor");
    check(scene.sprites.size()==2&&scene.sprites[0].id==900&&
          scene.sprites[1].id==700&&scene.sprites[1].texture.texels[0].r==10,
          "adds the captured actor sprite while preserving unrelated scene content");

    const auto previous_player=player;
    const auto previous_bridge=bridge;
    check(!update_remaster_gameplay_actor_animation(
              library,profile,"walk",1,100,100,mapping,
              &player,&bridge,&scene,&error),
          "rejects duplicate observations for the same guest frame");
    check(player.active_clip_id==previous_player.active_clip_id&&
          player.elapsed_ms==previous_player.elapsed_ms&&
          bridge.last_frame_number==previous_bridge.last_frame_number,
          "duplicate observations do not advance player or bridge state");

    check(update_remaster_gameplay_actor_animation(
              library,profile,"walk",2,100,50,mapping,
              &player,&bridge,&scene,&error),
          "switches to the explicitly bound walk clip");
    check(player.active_clip_id=="walk"&&player.elapsed_ms==50&&
          bridge.active_state_id=="walk"&&scene.sprites.back().texture.texels[0].r==70,
          "starts the new captured clip at its first source sample");

    check(update_remaster_gameplay_actor_animation(
              library,profile,"walk",3,100,50,mapping,
              &player,&bridge,&scene,&error),
          "advances the active walk clip using caller-supplied elapsed time");
    check(player.elapsed_ms==100&&scene.sprites.back().texture.texels[0].r==80,
          "selects the second captured sample at the exact frame-duration boundary");

    check(update_remaster_gameplay_actor_animation(
              library,profile,"unmapped_state",4,100,0,mapping,
              &player,&bridge,&scene,&error),
          "uses the explicit fallback for an unmapped gameplay state");
    check(player.active_clip_id=="idle"&&bridge.active_state_id=="idle",
          "records the resolved fallback state and clip");

    check(update_remaster_gameplay_actor_animation(
              library,profile,"idle",5,101,0,mapping,
              &player,&bridge,&scene,&error),
          "accepts a scene transition with a new scene key");
    check(player.active_clip_id=="idle"&&player.elapsed_ms==0&&
          bridge.scene_key==101,
          "restarts clip time after a scene transition");

    RemasterGameplayActorAnimationProfile duplicate_profile=profile;
    duplicate_profile.bindings.push_back({"walk","attack"});
    const auto stable_player=player;
    const auto stable_bridge=bridge;
    check(!update_remaster_gameplay_actor_animation(
              library,duplicate_profile,"walk",6,101,10,mapping,
              &player,&bridge,&scene,&error),
          "rejects duplicate gameplay state bindings");
    check(player.elapsed_ms==stable_player.elapsed_ms&&
          bridge.last_frame_number==stable_bridge.last_frame_number,
          "invalid profiles cannot mutate playback state");

    Scene invalid_scene;
    invalid_scene.sprites={unrelated_sprite(),unrelated_sprite()};
    const auto before_failure_player=player;
    const auto before_failure_bridge=bridge;
    check(!update_remaster_gameplay_actor_animation(
              library,profile,"attack",6,101,100,mapping,
              &player,&bridge,&invalid_scene,&error),
          "rejects scene application when existing sprite IDs are duplicated");
    check(player.active_clip_id==before_failure_player.active_clip_id&&
          player.elapsed_ms==before_failure_player.elapsed_ms&&
          bridge.last_frame_number==before_failure_bridge.last_frame_number&&
          invalid_scene.sprites.size()==2,
          "failed scene application leaves scene, player and observation cursor unchanged");

    check(!update_remaster_gameplay_actor_animation(
              library,profile,"walk",6,0,10,mapping,
              &player,&bridge,&scene,&error),
          "rejects a zero scene key instead of silently mixing unknown scenes");
    check(!update_remaster_gameplay_actor_animation(
              library,profile,"walk/../attack",6,101,10,mapping,
              &player,&bridge,&scene,&error),
          "rejects malformed observed gameplay state labels");

    if(failures) {
        std::cerr<<failures<<" gameplay bridge test(s) failed\n";
        return 1;
    }
    std::cout<<"All remaster gameplay animation bridge tests passed\n";
    return 0;
}
