#include "remaster_texture_catalog.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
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
struct Record {
    std::string id;
    std::uint8_t kind=1,source_index=0,color_depth=0,palette_bank=255;
    std::uint8_t priority=255,flags=0;
    std::int16_t screen_x=0,screen_y=0;
    std::uint16_t width=1,height=1;
    std::vector<std::uint16_t> tiles{1};
    std::vector<std::uint8_t> rgba{255,255,255,255};
};
void write_record(std::ostream& out,const Record& record) {
    u16(out,static_cast<std::uint16_t>(record.id.size()));
    u8(out,record.kind);u8(out,record.source_index);
    u16(out,static_cast<std::uint16_t>(record.screen_x));
    u16(out,static_cast<std::uint16_t>(record.screen_y));
    u16(out,record.width);u16(out,record.height);
    u8(out,record.color_depth);u8(out,record.palette_bank);
    u8(out,record.priority);u8(out,record.flags);
    u16(out,static_cast<std::uint16_t>(record.tiles.size()));
    u32(out,static_cast<std::uint32_t>(record.rgba.size()));
    out.write(record.id.data(),static_cast<std::streamsize>(record.id.size()));
    for(const std::uint16_t tile:record.tiles)u16(out,tile);
    for(const std::uint8_t channel:record.rgba)u8(out,channel);
}
std::string temporary_path() {
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    return (std::filesystem::temp_directory_path()/
        ("craftknight-remaster-textures-"+std::to_string(stamp)+".snrtx")).string();
}
void write_catalog(const std::string& path,const std::vector<Record>& records,
                   bool valid_sha=true,bool append_trailing=false) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(kRemasterTextureCatalogMagic,8);
    u16(out,kRemasterTextureCatalogVersion);
    u16(out,static_cast<std::uint16_t>(records.size()));
    const auto digest=expected_sha1();
    for(std::size_t i=0;i<digest.size();++i) {
        const std::uint8_t byte=valid_sha?digest[i]:0;
        u8(out,byte);
    }
    for(const Record& record:records)write_record(out,record);
    if(append_trailing)u8(out,0x7f);
}
Record background_record() {
    Record record;
    record.id="bg0_albedo";
    record.kind=1;record.source_index=0;
    record.width=2;record.height=2;
    record.color_depth=0;record.palette_bank=255;
    record.priority=255;record.flags=0;
    record.tiles={4,5};
    record.rgba={255,0,0,255,0,255,0,255,
                 0,0,255,255,255,255,255,255};
    return record;
}
Record background_tile_record() {
    Record record;
    record.id="bg0_tile_0001_pal_02";
    record.kind=3;record.source_index=0;
    record.width=8;record.height=8;
    record.color_depth=4;record.palette_bank=2;
    record.priority=255;record.flags=0;
    record.tiles={1};
    record.rgba.assign(8u*8u*4u,255);
    return record;
}
Record sprite_record() {
    Record record;
    record.id="obj_oam_009_frame0";
    record.kind=2;record.source_index=9;
    record.screen_x=10;record.screen_y=20;
    record.width=2;record.height=1;
    record.color_depth=4;record.palette_bank=3;
    record.priority=1;record.flags=1;
    record.tiles={7};
    record.rgba={10,20,30,255,40,50,60,255};
    return record;
}
}

int main() {
    std::string error;
    RemasterTextureCatalog catalog;
    const std::string path=temporary_path();

    write_catalog(path,{background_record(),background_tile_record(),sprite_record()});
    check(load_remaster_texture_catalog(path,&catalog,&error),
          "loads a provenance-pinned BG/OBJ texture pack");
    check(catalog.source_rom_sha1=="cbc4382b1fff2e1b2d3112ae8fbf290aec662121",
          "retains the verified USA ROM identity");
    check(catalog.assets.size()==3,"loads BG layer, BG tile and OBJ texture records");
    if(catalog.assets.size()==3) {
        SurfaceMaterial material;
        check(make_environment_surface_material(catalog.assets[0],&material,&error),
              "converts original BG albedo into a renderer surface material");
        check(material.albedo.width==2&&material.albedo.height==2&&
              material.albedo.pixels[0].r==255&&material.albedo.pixels[0].g==0,
              "surface material retains exact RGBA source pixels");

        SurfaceMaterial tile_material;
        check(make_environment_surface_material(catalog.assets[1],&tile_material,&error),
              "converts an original palette-specific BG tile into a surface material");
        check(tile_material.albedo.width==8&&tile_material.albedo.height==8&&
              tile_material.albedo.pixels.size()==64,
              "BG tile remains an 8x8 source texture");

        check(catalog.assets[2].screen_x==10&&catalog.assets[2].screen_y==20,
              "retains the captured signed OAM screen position");

        PixelSprite mapped_sprite;
        ScreenWorldMapping screen_mapping;
        screen_mapping.world_at_screen_origin={0,0,0};
        screen_mapping.world_per_screen_x={0.5f,0,0};
        screen_mapping.world_per_screen_y={0,-0.75f,0};
        screen_mapping.world_units_per_texture_texel=0.5f;
        check(instantiate_remaster_sprite_from_capture(
                  catalog.assets[2],43,screen_mapping,&mapped_sprite,&error),
              "maps captured OAM coordinates through a calibrated screen-to-world basis");
        check(mapped_sprite.foot_position.x==5.5f&&
              mapped_sprite.foot_position.y==-15.75f&&
              mapped_sprite.foot_position.z==0.0f,
              "derives the original lower-center foot anchor from signed OAM coordinates");
        check(mapped_sprite.world_width==1.0f&&
              mapped_sprite.world_height==0.5f,
              "keeps square sprite texel scale independent from screen ground projection");

        PixelSprite sprite;
        check(instantiate_remaster_sprite(catalog.assets[2],42,{1,2,3},0.5f,
                                           &sprite,&error),
              "instantiates an original OBJ using an explicit calibrated foot position");
        check(sprite.id==42&&sprite.foot_position.x==1.0f&&
              sprite.foot_position.y==2.0f&&sprite.foot_position.z==3.0f,
              "keeps the caller-supplied world-space foot anchor");
        check(sprite.world_width==1.0f&&sprite.world_height==0.5f&&sprite.flip_x,
              "preserves the OAM flip and one shared world scale per source texel");
        check(sprite.oam_index==9&&sprite.priority==1,
              "retains captured OAM index and priority for unified composition");
        check(sprite.texture.texels.size()==2&&sprite.texture.texels[0].r==10,
              "sprite texture remains unflipped source RGBA");
        check(!make_environment_surface_material(catalog.assets[2],&material,&error),
              "rejects treating a sprite as an environment material");
        check(!instantiate_remaster_sprite(catalog.assets[0],43,{0,0,0},0.5f,
                                           &sprite,&error),
              "rejects treating a BG texture as a sprite");
    }

    write_catalog(path,{background_record()},false);
    check(!load_remaster_texture_catalog(path,&catalog,&error),
          "rejects a texture pack pinned to a different ROM");

    write_catalog(path,{background_record(),background_tile_record(),sprite_record()},true,true);
    check(!load_remaster_texture_catalog(path,&catalog,&error),
          "rejects trailing data in the binary texture pack");

    Record duplicate=sprite_record();
    duplicate.id="obj_oam_009_frame1";
    write_catalog(path,{sprite_record(),duplicate});
    check(!load_remaster_texture_catalog(path,&catalog,&error),
          "rejects multiple ambiguous texture entries for one OAM index");

    write_catalog(path,{background_record()});
    {
        std::ifstream input(path,std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                                std::istreambuf_iterator<char>());
        if(!bytes.empty())bytes.pop_back();
        std::ofstream output(path,std::ios::binary|std::ios::trunc);
        output.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    }
    check(!load_remaster_texture_catalog(path,&catalog,&error),
          "rejects a truncated pixel payload");

    Record duplicate_tile=background_tile_record();
    duplicate_tile.id="bg0_tile_0001_pal_02_duplicate";
    write_catalog(path,{background_tile_record(),duplicate_tile});
    check(!load_remaster_texture_catalog(path,&catalog,&error),
          "rejects duplicate source BG tile/palette slots");

    Record bad_position=sprite_record();
    bad_position.screen_x=300;
    write_catalog(path,{bad_position});
    check(!load_remaster_texture_catalog(path,&catalog,&error),
          "rejects a sprite with an impossible signed OAM X position");

    Record bad_sprite=sprite_record();
    bad_sprite.color_depth=8;bad_sprite.palette_bank=3;
    write_catalog(path,{bad_sprite});
    check(!load_remaster_texture_catalog(path,&catalog,&error),
          "rejects an 8bpp OBJ with a non-255 palette-bank marker");

    std::remove(path.c_str());
    if(failures) {
        std::cerr<<failures<<" remaster texture catalog test(s) failed\n";
        return 1;
    }
    std::cout<<"All remaster texture catalog tests passed\n";
    return 0;
}
