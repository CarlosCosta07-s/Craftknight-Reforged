#include "gba_sprite_catalog.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

using namespace craftknight::remaster;
namespace {
int failures=0;
void check(bool value,const char* label){
    if(!value){std::cerr<<"FAIL: "<<label<<'\n';++failures;}
}
void u8(std::ofstream& f,std::uint8_t value){f.put(static_cast<char>(value));}
void u16(std::ofstream& f,std::uint16_t value){
    u8(f,static_cast<std::uint8_t>(value&0xff));
    u8(f,static_cast<std::uint8_t>((value>>8)&0xff));
}
void i16(std::ofstream& f,std::int16_t value){u16(f,static_cast<std::uint16_t>(value));}
void u32(std::ofstream& f,std::uint32_t value){u16(f,static_cast<std::uint16_t>(value&0xffff));u16(f,static_cast<std::uint16_t>(value>>16));}
std::string temp_path(const char* suffix){return std::string("craftknight-test-objtex-")+suffix+".bin";}
void write_fixture(const std::string& path,bool add_trailing=false){
    std::ofstream f(path,std::ios::binary|std::ios::trunc);
    const char magic[8]={'S','N','O','B','J','T','X','1'};
    f.write(magic,8);
    u16(f,1);u16(f,1);u16(f,240);u16(f,160);
    u16(f,5);i16(f,10);i16(f,20);u16(f,2);u16(f,2);u16(f,42);
    u8(f,0); // normal OBJ mode
    u8(f,1); // priority
    u8(f,8); // 8bpp
    u8(f,255); // 8bpp uses OBJ global palette
    u8(f,3); // H-flip and V-flip metadata
    u32(f,16);
    const std::uint8_t pixels[16]={
        0,0,255,255, 0,255,0,255,
        255,0,0,255, 255,255,255,255
    };
    f.write(reinterpret_cast<const char*>(pixels),sizeof(pixels));
    if(add_trailing)u8(f,0xaa);
}
}
int main(){
    const std::string path=temp_path("valid");
    write_fixture(path);
    GbaSpriteCatalog catalog;
    std::string error;
    check(load_gba_sprite_catalog(path,&catalog,&error),"loads SNOBJTX1 catalog");
    check(catalog.screen_width==240&&catalog.screen_height==160,"reads GBA frame dimensions");
    check(catalog.sprites.size()==1,"reads one captured OBJ sprite");
    if(!catalog.sprites.empty()){
        const auto& captured=catalog.sprites.front();
        check(captured.oam_index==5&&captured.screen_x==10&&captured.screen_y==20,
              "preserves OAM identity and screen location");
        check(captured.tile_number==42&&captured.priority==1&&captured.color_depth==8,
              "preserves source tile and priority metadata");
        check(captured.hflip&&captured.vflip&&captured.sprite.flip_x&&captured.sprite.flip_y,
              "keeps OAM flip flags separate from source texture pixels");
        check(captured.sprite.texture.width==2&&captured.sprite.texture.height==2,
              "loads the RGBA texture dimensions");
        const auto& tex=captured.sprite.texture.texels;
        check(tex.size()==4&&tex[0].b==255&&tex[2].r==255,
              "loads source RGBA texels without applying OAM flips");
        ScreenWorldMapping mapping;
        mapping.world_at_screen_origin={1.0f,2.0f,0.0f};
        mapping.world_per_screen_x={0.05f,0.0f,0.0f};
        mapping.world_per_screen_y={0.0f,-0.08f,0.0f};
        mapping.world_units_per_texture_texel=0.05f;
        PixelSprite placed;
        check(instantiate_gba_sprite(captured,mapping,&placed,&error),
              "places a captured OAM sprite through explicit screen-to-world calibration");
        check(std::abs(placed.foot_position.x-1.55f)<0.0001f&&
              std::abs(placed.foot_position.y-0.24f)<0.0001f,
              "maps the captured bottom-center foot anchor into world coordinates");
        check(std::abs(placed.world_width-0.1f)<0.0001f&&
              std::abs(placed.world_height-0.1f)<0.0001f,
              "converts source texel dimensions with one non-stretching world scale");
        check(std::abs(mapping.world_per_screen_y.y)>
                  mapping.world_units_per_texture_texel*1.5f&&
              std::abs(placed.world_width-placed.world_height)<0.0001f,
              "allows camera foreshortening while keeping source sprite pixels square");
        ScreenWorldMapping skewed_mapping=mapping;
        skewed_mapping.world_per_screen_y={0.02f,-0.08f,0.0f};
        check(instantiate_gba_sprite(captured,skewed_mapping,&placed,&error),
              "accepts non-orthogonal calibrated ground axes for a rotated camera");
        check(placed.flip_x&&placed.flip_y,"transfers OAM flips to the billboard UV mapping");
        check(placed.oam_index==5&&placed.priority==1,
              "transfers OAM identity and GBA priority to the render compositor");
        std::vector<PixelSprite> placed_sprites;
        check(instantiate_gba_sprites(catalog,mapping,&placed_sprites,&error),
              "converts every catalog sprite into a world-space texture instance");
        check(placed_sprites.size()==1&&placed_sprites.front().texture.texels.size()==4,
              "bulk sprite conversion preserves the source texture");
        ScreenWorldMapping invalid=mapping;
        invalid.world_per_screen_y={0.2f,0.0f,0.0f};
        check(!instantiate_gba_sprite(captured,invalid,&placed,&error),
              "rejects a degenerate screen-to-world calibration");
    }
    std::remove(path.c_str());

    const std::string trailing=temp_path("trailing");
    write_fixture(trailing,true);
    check(!load_gba_sprite_catalog(trailing,&catalog,&error),
          "rejects unexpected trailing catalog bytes");
    std::remove(trailing.c_str());

    const std::string truncated=temp_path("truncated");
    write_fixture(truncated);
    {
        std::ifstream in(truncated,std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(in)),{});
        bytes.resize(30);
        std::ofstream out(truncated,std::ios::binary|std::ios::trunc);
        out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    }
    check(!load_gba_sprite_catalog(truncated,&catalog,&error),
          "rejects truncated sprite data");
    std::remove(truncated.c_str());

    if(failures){std::cerr<<failures<<" GBA sprite catalog test(s) failed\n";return 1;}
    std::cout<<"All GBA sprite catalog tests passed\n";
    return 0;
}
