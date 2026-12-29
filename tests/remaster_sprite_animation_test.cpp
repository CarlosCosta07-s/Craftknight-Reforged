#include "remaster_sprite_animation.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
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
        check(select_remaster_sprite_animation_frame(track,650,true,&selected,&error)&&selected==1,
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
