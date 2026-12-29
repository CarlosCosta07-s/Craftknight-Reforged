#include "remaster_sprite_animation.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace craftknight::remaster;

namespace {
int failures=0;
void check(bool condition,const char* message) {
    if(!condition){std::cerr<<"FAIL: "<<message<<'\n';++failures;}
}
void u8(std::ostream& out,std::uint8_t value) {
    out.put(static_cast<char>(value));
}
void u16(std::ostream& out,std::uint16_t value) {
    u8(out,static_cast<std::uint8_t>(value&0xffu));
    u8(out,static_cast<std::uint8_t>((value>>8)&0xffu));
}
void u32(std::ostream& out,std::uint32_t value) {
    u16(out,static_cast<std::uint16_t>(value&0xffffu));
    u16(out,static_cast<std::uint16_t>((value>>16)&0xffffu));
}
std::vector<std::uint8_t> expected_sha1() {
    return {
        0xcb,0xc4,0x38,0x2b,0x1f,0xf2,0xe1,0xb2,0xd3,0x11,
        0x2a,0xe8,0xfb,0xf2,0x90,0xae,0xca,0x66,0x21,0x21
    };
}
struct Frame {
    std::uint16_t source_index=0;
    std::uint32_t duration=100;
    std::int16_t x=10,y=20;
    std::uint16_t width=2,height=1,tile=100;
    std::uint8_t priority=1,depth=4,palette=2,flags=0;
    std::vector<std::uint8_t> rgba{10,20,30,255,40,50,60,255};
};
struct Track {
    std::uint8_t oam=5,segment=1;
    std::vector<Frame> frames{Frame{},Frame{1,200,12,18,2,1,102,1,4,2,3,
        {70,80,90,255,100,110,120,255}}};
};
std::string temporary_path() {
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    return (std::filesystem::temp_directory_path()/
        ("craftknight-remaster-animation-"+std::to_string(stamp)+".sna")).string();
}
void write_pack(const std::string& path,const std::vector<Track>& tracks,
                bool valid_sha=true,bool trailing=false) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(kRemasterSpriteAnimationMagic,8);
    u16(out,kRemasterSpriteAnimationVersion);
    u16(out,static_cast<std::uint16_t>(tracks.size()));
    const auto digest=expected_sha1();
    for(const std::uint8_t value:digest)u8(out,valid_sha?value:0);
    for(const Track& track:tracks) {
        u8(out,track.oam);u8(out,track.segment);
        u16(out,static_cast<std::uint16_t>(track.frames.size()));
        for(const Frame& frame:track.frames) {
            u16(out,frame.source_index);u32(out,frame.duration);
            u16(out,static_cast<std::uint16_t>(frame.x));
            u16(out,static_cast<std::uint16_t>(frame.y));
            u16(out,frame.width);u16(out,frame.height);u16(out,frame.tile);
            u8(out,frame.priority);u8(out,frame.depth);u8(out,frame.palette);
            u8(out,frame.flags);
            u32(out,static_cast<std::uint32_t>(frame.rgba.size()));
            for(const std::uint8_t channel:frame.rgba)u8(out,channel);
        }
    }
    if(trailing)u8(out,0x7f);
}
}

int main() {
    std::string error;
    RemasterSpriteAnimationCatalog catalog;
    const std::string path=temporary_path();

    write_pack(path,{Track{}});
    check(load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "loads a valid ROM-pinned OAM animation pack");
    check(catalog.source_rom_sha1=="cbc4382b1fff2e1b2d3112ae8fbf290aec662121",
          "retains the pinned USA ROM identity");
    check(catalog.tracks.size()==1&&catalog.tracks[0].frames.size()==2,
          "loads one ordered OAM slot animation track");
    if(catalog.tracks.size()==1) {
        const auto& track=catalog.tracks[0];
        check(track.oam_index==5&&track.segment==1,
              "preserves OAM slot and continuity segment");
        check(track.total_duration_ms==300,
              "accumulates explicit frame durations without using capture interval");
        check(track.frames[0].texture.texels[0].r==10&&
              track.frames[1].texture.texels[0].r==70,
              "preserves source RGBA texels byte-for-byte");

        std::size_t selected=99;
        check(select_remaster_sprite_animation_frame(track,0,false,&selected,&error)&&selected==0,
              "selects first frame at the start of playback");
        check(select_remaster_sprite_animation_frame(track,99,false,&selected,&error)&&selected==0,
              "keeps first frame until its explicit duration expires");
        check(select_remaster_sprite_animation_frame(track,100,false,&selected,&error)&&selected==1,
              "selects the next frame at the exact duration boundary");
        check(select_remaster_sprite_animation_frame(track,299,false,&selected,&error)&&selected==1,
              "keeps final frame through the final millisecond");
        check(select_remaster_sprite_animation_frame(track,300,false,&selected,&error)&&selected==1,
              "holds the final frame when non-looping playback completes");
        check(select_remaster_sprite_animation_frame(track,300,true,&selected,&error)&&selected==0,
              "wraps to the first frame at the loop boundary");
        check(select_remaster_sprite_animation_frame(track,650,true,&selected,&error)&&selected==0,
              "wraps elapsed time modulo total animation duration");

        ScreenWorldMapping mapping;
        mapping.world_at_screen_origin={0,0,0};
        mapping.world_per_screen_x={0.5f,0,0};
        mapping.world_per_screen_y={0,-0.75f,0};
        mapping.world_units_per_texture_texel=0.5f;
        PixelSprite sprite;
        std::uint16_t source_frame=999;
        check(instantiate_remaster_animated_sprite(
                  track,77,0,false,mapping,&sprite,&source_frame,&error),
              "instantiates an animation frame using calibrated screen-to-world mapping");
        check(sprite.id==77&&sprite.oam_index==5&&sprite.priority==1,
              "retains sprite identity, OAM index and GBA priority");
        check(sprite.foot_position.x==5.5f&&sprite.foot_position.y==-15.75f,
              "maps the captured lower-center foot anchor into world space");
        check(sprite.world_width==1.0f&&sprite.world_height==0.5f&&
              !sprite.flip_x&&!sprite.flip_y,
              "keeps square texels and the first sample's flip flags");
        check(source_frame==0&&sprite.texture.texels[0].r==10,
              "returns the source frame index and original first-frame texels");
        check(instantiate_remaster_animated_sprite(
                  track,77,100,false,mapping,&sprite,&source_frame,&error),
              "instantiates a later captured animation frame");
        check(source_frame==1&&sprite.foot_position.x==6.5f&&
              sprite.foot_position.y==-14.25f&&sprite.flip_x&&sprite.flip_y&&
              sprite.texture.texels[0].r==70,
              "updates per-frame position, flips and texture without interpolation");

        RemasterSpriteAnimationTrack second_track=track;
        second_track.oam_index=9;
        second_track.frames[0].screen_x=30;
        second_track.frames[1].screen_x=32;
        second_track.frames[0].texture.texels[0].r=130;
        second_track.frames[1].texture.texels[0].r=170;
        RemasterSpriteAnimationCatalog actor_catalog=catalog;
        actor_catalog.tracks.push_back(second_track);
        RemasterSpriteAnimationActorDefinition actor_definition;
        actor_definition.actor_id=400;
        actor_definition.parts={{0,77},{1,78}};
        RemasterSpriteAnimationActorPose pose;
        check(update_remaster_sprite_animation_actor(
                  actor_catalog,actor_definition,0,false,mapping,&pose,&error),
              "updates all explicitly bound actor OAM parts together");
        check(pose.actor_id==400&&pose.source_frame_index==0&&
              pose.sprites.size()==2,
              "returns a single actor pose with both captured parts");
        if(pose.sprites.size()==2) {
            check(pose.sprites[0].id==77&&pose.sprites[1].id==78&&
                  pose.sprites[0].oam_index==5&&pose.sprites[1].oam_index==9,
                  "keeps explicit actor part IDs and original OAM slot identities");
            check(pose.sprites[0].texture.texels[0].r==10&&
                  pose.sprites[1].texture.texels[0].r==130,
                  "preserves separate source textures for each assembled actor part");
        }
        check(update_remaster_sprite_animation_actor(
                  actor_catalog,actor_definition,100,false,mapping,&pose,&error),
              "advances every actor part on the same elapsed-time timeline");
        check(pose.source_frame_index==1&&pose.sprites.size()==2&&
              pose.sprites[0].texture.texels[0].r==70&&
              pose.sprites[1].texture.texels[0].r==170,
              "selects matching captured sample indices for all actor parts");
        check(update_remaster_sprite_animation_actor(
                  actor_catalog,actor_definition,300,true,mapping,&pose,&error)&&
              pose.source_frame_index==0,
              "loops the complete actor assembly as one synchronized unit");

        Scene scene;
        PixelSprite unrelated;
        unrelated.id=900;
        unrelated.texture.width=1;
        unrelated.texture.height=1;
        unrelated.texture.texels={{1,2,3,255}};
        unrelated.foot_position={0,0,0};
        unrelated.world_width=1.0f;
        unrelated.world_height=1.0f;
        scene.sprites.push_back(unrelated);
        check(apply_remaster_sprite_animation_actor_pose(&scene,pose,&error),
              "applies an actor pose to the isolated CPU scene");
        check(scene.sprites.size()==3,
              "adds animated actor parts without removing unrelated scene sprites");
        check(update_remaster_sprite_animation_actor(
                  actor_catalog,actor_definition,100,false,mapping,&pose,&error)&&
              apply_remaster_sprite_animation_actor_pose(&scene,pose,&error),
              "replaces the previous actor sprites when the pose advances");
        check(scene.sprites.size()==3,
              "updates stable sprite IDs without appending duplicate actor parts");
        const auto updated_part=std::find_if(
            scene.sprites.begin(),scene.sprites.end(),
            [](const PixelSprite& current){return current.id==78;});
        check(updated_part!=scene.sprites.end()&&
              updated_part->texture.texels[0].r==170,
              "the CPU scene receives the latest captured texture for the actor part");
        const auto retained_unrelated=std::find_if(
            scene.sprites.begin(),scene.sprites.end(),
            [](const PixelSprite& current){return current.id==900;});
        check(retained_unrelated!=scene.sprites.end()&&
              retained_unrelated->texture.texels[0].r==1,
              "scene pose application preserves unrelated sprites");
        RemasterSpriteAnimationActorPose invalid_pose=pose;
        invalid_pose.sprites[1].id=invalid_pose.sprites[0].id;
        check(!apply_remaster_sprite_animation_actor_pose(&scene,invalid_pose,&error)&&
              scene.sprites.size()==3,
              "rejects duplicate IDs in an actor pose without mutating the scene");
        check(!apply_remaster_sprite_animation_actor_pose(nullptr,pose,&error),
              "rejects a null target CPU scene");


        auto idle_clip_catalog=std::make_shared<const RemasterSpriteAnimationCatalog>(
            actor_catalog);
        RemasterSpriteAnimationCatalog walk_catalog_data=actor_catalog;
        walk_catalog_data.tracks[0].frames[0].texture.texels[0].r=25;
        walk_catalog_data.tracks[0].frames[1].texture.texels[0].r=85;
        auto walk_clip_catalog=std::make_shared<const RemasterSpriteAnimationCatalog>(
            std::move(walk_catalog_data));
        std::vector<RemasterSpriteAnimationActorClip> actor_clips{
            {"idle",idle_clip_catalog,actor_definition,true},
            {"walk",walk_clip_catalog,actor_definition,false}
        };

        RemasterSpriteAnimationActorClipLibrary prepared_clips;
        check(prepare_remaster_sprite_animation_actor_clip_library(
                  actor_clips,400,&prepared_clips,&error),
              "prepares and validates an immutable actor clip library once");
        check(prepared_clips.actor_id()==400&&prepared_clips.clip_count()==2&&
              !prepared_clips.empty(),
              "prepared library retains actor identity and named clips");
        RemasterSpriteAnimationActorClipLibrary invalid_prepared_clips;
        std::vector<RemasterSpriteAnimationActorClip> invalid_duplicate_clip_ids=actor_clips;
        invalid_duplicate_clip_ids[1].id="idle";
        check(!prepare_remaster_sprite_animation_actor_clip_library(
                  invalid_duplicate_clip_ids,400,&invalid_prepared_clips,&error),
              "rejects duplicate IDs while preparing a clip library");
        check(!prepare_remaster_sprite_animation_actor_clip_library(
                  actor_clips,0,&invalid_prepared_clips,&error),
              "rejects clip library preparation without actor identity");
        check(!prepare_remaster_sprite_animation_actor_clip_library(
                  actor_clips,400,nullptr,&error),
              "rejects null prepared library output");

        RemasterSpriteAnimationActorPlayer prepared_player;
        RemasterSpriteAnimationActorPose prepared_pose;
        check(select_remaster_sprite_animation_actor_clip(
                  prepared_clips,"idle",true,&prepared_player,&error),
              "selects a clip from the prevalidated library");
        check(advance_remaster_sprite_animation_actor_player(
                  prepared_clips,100,mapping,&prepared_player,&prepared_pose,&error)&&
              prepared_player.elapsed_ms==100&&prepared_pose.source_frame_index==1,
              "advances a prepared clip using its cached duration");
        check(select_remaster_sprite_animation_actor_clip(
                  prepared_clips,"walk",true,&prepared_player,&error)&&
              advance_remaster_sprite_animation_actor_player(
                  prepared_clips,100,mapping,&prepared_player,&prepared_pose,&error)&&
              prepared_pose.sprites[0].texture.texels[0].r==85,
              "switches named clips through the prepared runtime library");
        Scene prepared_scene;
        prepared_scene.sprites.push_back(unrelated);
        RemasterSpriteAnimationActorPlayer prepared_scene_player;
        check(select_remaster_sprite_animation_actor_clip(
                  prepared_clips,"idle",true,&prepared_scene_player,&error)&&
              update_remaster_sprite_animation_actor_scene(
                  prepared_clips,0,mapping,&prepared_scene_player,&prepared_scene,&error)&&
              prepared_scene.sprites.size()==3,
              "updates the CPU scene directly from the prepared clip library");

        RemasterSpriteAnimationActorPlayer actor_player;
        RemasterSpriteAnimationActorPose controlled_pose;
        check(select_remaster_sprite_animation_actor_clip(
                  actor_clips,400,"idle",true,&actor_player,&error),
              "selects a caller-defined idle clip for the actor");
        check(advance_remaster_sprite_animation_actor_player(
                  actor_clips,0,mapping,&actor_player,&controlled_pose,&error)&&
              controlled_pose.source_frame_index==0&&actor_player.elapsed_ms==0,
              "evaluates the selected clip at its first captured sample");
        check(advance_remaster_sprite_animation_actor_player(
                  actor_clips,100,mapping,&actor_player,&controlled_pose,&error)&&
              controlled_pose.source_frame_index==1&&actor_player.elapsed_ms==100,
              "advances the actor clip with explicit elapsed time");
        check(advance_remaster_sprite_animation_actor_player(
                  actor_clips,200,mapping,&actor_player,&controlled_pose,&error)&&
              controlled_pose.source_frame_index==0&&actor_player.elapsed_ms==0,
              "wraps a looping actor clip at its measured duration");
        check(select_remaster_sprite_animation_actor_clip(
                  actor_clips,400,"walk",true,&actor_player,&error)&&
              actor_player.active_clip_id=="walk"&&actor_player.elapsed_ms==0,
              "switches to another named clip without blending captured pixels");
        check(advance_remaster_sprite_animation_actor_player(
                  actor_clips,100,mapping,&actor_player,&controlled_pose,&error)&&
              controlled_pose.source_frame_index==1&&
              controlled_pose.sprites[0].texture.texels[0].r==85,
              "plays the selected clip's own captured samples");
        check(advance_remaster_sprite_animation_actor_player(
                  actor_clips,1000,mapping,&actor_player,&controlled_pose,&error)&&
              actor_player.finished&&actor_player.elapsed_ms==300&&
              controlled_pose.source_frame_index==1,
              "holds a one-shot clip on its final captured frame after completion");
        check(advance_remaster_sprite_animation_actor_player(
                  actor_clips,50,mapping,&actor_player,&controlled_pose,&error)&&
              actor_player.finished&&actor_player.elapsed_ms==300&&
              controlled_pose.source_frame_index==1,
              "keeps a completed one-shot clip stable on subsequent updates");
        check(select_remaster_sprite_animation_actor_clip(
                  actor_clips,400,"walk",true,&actor_player,&error)&&
              actor_player.elapsed_ms==0&&!actor_player.finished,
              "restarts the current clip when explicitly requested");
        check(select_remaster_sprite_animation_actor_clip(
                  actor_clips,400,"walk",false,&actor_player,&error)&&
              actor_player.elapsed_ms==0&&!actor_player.finished,
              "preserves current clip playback when restart is disabled");
        check(!select_remaster_sprite_animation_actor_clip(
                  actor_clips,400,"missing",true,&actor_player,&error)&&
              actor_player.active_clip_id=="walk"&&actor_player.elapsed_ms==0,
              "rejects unknown clip IDs without mutating player state");


        Scene controlled_scene;
        controlled_scene.sprites.push_back(unrelated);
        RemasterSpriteAnimationActorPlayer scene_player;
        check(select_remaster_sprite_animation_actor_clip(
                  actor_clips,400,"idle",true,&scene_player,&error)&&
              update_remaster_sprite_animation_actor_scene(
                  actor_clips,0,mapping,&scene_player,&controlled_scene,&error),
              "updates actor playback and applies the pose to the CPU scene in one operation");
        check(controlled_scene.sprites.size()==3&&
              scene_player.active_clip_id=="idle"&&scene_player.elapsed_ms==0,
              "scene integration adds actor parts and commits the selected player state");
        check(update_remaster_sprite_animation_actor_scene(
                  actor_clips,100,mapping,&scene_player,&controlled_scene,&error)&&
              scene_player.elapsed_ms==100,
              "scene integration advances the actor and replaces its previous sprite IDs");
        const auto scene_actor_part=std::find_if(
            controlled_scene.sprites.begin(),controlled_scene.sprites.end(),
            [](const PixelSprite& current){return current.id==77;});
        check(scene_actor_part!=controlled_scene.sprites.end()&&
              scene_actor_part->texture.texels[0].r==70,
              "scene integration presents the selected captured animation frame");

        Scene invalid_controlled_scene;
        invalid_controlled_scene.sprites.push_back(unrelated);
        invalid_controlled_scene.sprites.push_back(unrelated);
        RemasterSpriteAnimationActorPlayer atomic_player=scene_player;
        const RemasterSpriteAnimationActorPlayer player_before_failed_tick=atomic_player;
        check(!update_remaster_sprite_animation_actor_scene(
                  actor_clips,50,mapping,&atomic_player,&invalid_controlled_scene,&error),
              "rejects scene integration when the target scene has duplicate IDs");
        check(atomic_player.elapsed_ms==player_before_failed_tick.elapsed_ms&&
              atomic_player.active_clip_id==player_before_failed_tick.active_clip_id&&
              invalid_controlled_scene.sprites.size()==2,
              "keeps actor clock and scene unchanged when applying a pose fails");
        check(!update_remaster_sprite_animation_actor_scene(
                  actor_clips,0,mapping,nullptr,&controlled_scene,&error),
              "rejects scene integration with a null player");
        check(!update_remaster_sprite_animation_actor_scene(
                  actor_clips,0,mapping,&scene_player,nullptr,&error),
              "rejects scene integration with a null target scene");

        std::vector<RemasterSpriteAnimationActorClip> duplicate_clip_ids=actor_clips;
        duplicate_clip_ids[1].id="idle";
        check(!select_remaster_sprite_animation_actor_clip(
                  duplicate_clip_ids,400,"idle",true,&actor_player,&error),
              "rejects duplicate IDs in an actor clip library");
        std::vector<RemasterSpriteAnimationActorClip> mismatched_clip_parts=actor_clips;
        mismatched_clip_parts[1].actor.parts[1].sprite_id=999;
        check(!select_remaster_sprite_animation_actor_clip(
                  mismatched_clip_parts,400,"idle",true,&actor_player,&error),
              "rejects clip libraries that change stable actor sprite IDs");
        std::vector<RemasterSpriteAnimationActorClip> missing_clip_catalog=actor_clips;
        missing_clip_catalog[1].catalog.reset();
        check(!select_remaster_sprite_animation_actor_clip(
                  missing_clip_catalog,400,"idle",true,&actor_player,&error),
              "rejects actor clips without an animation catalog");
        check(!advance_remaster_sprite_animation_actor_player(
                  actor_clips,0,mapping,nullptr,&controlled_pose,&error),
              "rejects a null actor animation player");
        RemasterSpriteAnimationActorPlayer unselected_player;
        check(!advance_remaster_sprite_animation_actor_player(
                  actor_clips,0,mapping,&unselected_player,&controlled_pose,&error),
              "rejects updates before an actor clip is selected");

        RemasterSpriteAnimationActorDefinition duplicate_part=actor_definition;
        duplicate_part.parts[1].sprite_id=duplicate_part.parts[0].sprite_id;
        check(!update_remaster_sprite_animation_actor(
                  actor_catalog,duplicate_part,0,false,mapping,&pose,&error),
              "rejects duplicate sprite IDs in an actor definition");
        duplicate_part=actor_definition;
        duplicate_part.parts[1].track_index=duplicate_part.parts[0].track_index;
        check(!update_remaster_sprite_animation_actor(
                  actor_catalog,duplicate_part,0,false,mapping,&pose,&error),
              "rejects binding the same animation track twice");
        duplicate_part=actor_definition;
        duplicate_part.actor_id=0;
        check(!update_remaster_sprite_animation_actor(
                  actor_catalog,duplicate_part,0,false,mapping,&pose,&error),
              "rejects an actor definition without a stable ID");
        duplicate_part=actor_definition;
        duplicate_part.parts[1].track_index=2;
        check(!update_remaster_sprite_animation_actor(
                  actor_catalog,duplicate_part,0,false,mapping,&pose,&error),
              "rejects an actor binding outside the animation catalog");

        RemasterSpriteAnimationCatalog mismatched_duration=actor_catalog;
        mismatched_duration.tracks[1].frames[1].duration_ms=201;
        RemasterSpriteAnimationActorDefinition two_parts=actor_definition;
        check(!update_remaster_sprite_animation_actor(
                  mismatched_duration,two_parts,0,false,mapping,&pose,&error),
              "rejects actor tracks with different per-frame durations");
        RemasterSpriteAnimationCatalog mismatched_source=actor_catalog;
        mismatched_source.tracks[1].frames[0].source_frame_index=10;
        mismatched_source.tracks[1].frames[1].source_frame_index=11;
        check(!update_remaster_sprite_animation_actor(
                  mismatched_source,two_parts,0,false,mapping,&pose,&error),
              "rejects actor tracks from different captured source-frame ranges");
        RemasterSpriteAnimationCatalog duplicate_oam=actor_catalog;
        duplicate_oam.tracks[1].oam_index=5;
        check(!update_remaster_sprite_animation_actor(
                  duplicate_oam,two_parts,0,false,mapping,&pose,&error),
              "rejects binding two segments that claim the same OAM slot");
        RemasterSpriteAnimationCatalog wrong_identity=actor_catalog;
        wrong_identity.source_rom_sha1="0000000000000000000000000000000000000000";
        check(!update_remaster_sprite_animation_actor(
                  wrong_identity,two_parts,0,false,mapping,&pose,&error),
              "rejects actor catalogs from another ROM identity");
        check(!update_remaster_sprite_animation_actor(
                  actor_catalog,actor_definition,0,false,mapping,nullptr,&error),
              "rejects a null actor pose output");

        check(!select_remaster_sprite_animation_frame(track,0,false,nullptr,&error),
              "rejects a null frame-index output pointer");
        check(!instantiate_remaster_animated_sprite(
                  track,0,0,false,mapping,&sprite,&source_frame,&error),
              "rejects an invalid runtime sprite id");
        ScreenWorldMapping invalid=mapping;
        invalid.world_per_screen_y={1,0,0};
        check(!instantiate_remaster_animated_sprite(
                  track,77,0,false,invalid,&sprite,&source_frame,&error),
              "rejects an uncalibrated collinear screen mapping");
    }

    write_pack(path,{Track{}},false);
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects animation packs belonging to another ROM");

    write_pack(path,{Track{}},true,true);
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects trailing data after animation tracks");

    Track zero_duration;
    zero_duration.frames[0].duration=0;
    write_pack(path,{zero_duration});
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects zero-duration animation samples");

    Track invalid_palette;
    invalid_palette.frames[0].palette=16;
    write_pack(path,{invalid_palette});
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects out-of-range 4bpp palette banks");

    Track invalid_order;
    invalid_order.frames[1].source_index=3;
    write_pack(path,{invalid_order});
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects nonconsecutive source frame indices");

    Track invalid_flags;
    invalid_flags.frames[0].flags=0x80;
    write_pack(path,{invalid_flags});
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects unknown sprite flip flags");

    Track duplicate=Track{};
    duplicate.segment=1;
    write_pack(path,{Track{},duplicate});
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects duplicate OAM segment tracks");

    Track bad_size;
    bad_size.frames[0].rgba.pop_back();
    write_pack(path,{bad_size});
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects RGBA payload sizes that disagree with frame dimensions");

    write_pack(path,{Track{}});
    {
        std::ifstream input(path,std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                                std::istreambuf_iterator<char>());
        if(!bytes.empty())bytes.pop_back();
        std::ofstream output(path,std::ios::binary|std::ios::trunc);
        output.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    }
    check(!load_remaster_sprite_animation_catalog(path,&catalog,&error),
          "rejects a truncated final frame texture");

    std::remove(path.c_str());
    if(failures) {
        std::cerr<<failures<<" remaster sprite animation test(s) failed\n";
        return 1;
    }
    std::cout<<"All remaster sprite animation tests passed\n";
    return 0;
}
