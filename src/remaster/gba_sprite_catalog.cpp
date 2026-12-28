#include "gba_sprite_catalog.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <utility>

namespace craftknight::remaster {
namespace {

constexpr char kMagic[8]={'S','N','O','B','J','T','X','1'};
constexpr std::uint16_t kVersion=1;
constexpr std::uint16_t kMaxSprites=128;
constexpr std::uint32_t kMaxSpriteBytes=64u*64u*4u;
constexpr std::uint64_t kMaxCatalogBytes=3u*1024u*1024u;

bool read_exact(std::istream& input,char* data,std::size_t size) {
    return size==0||static_cast<bool>(input.read(data,static_cast<std::streamsize>(size)));
}
bool read_u8(std::istream& input,std::uint8_t* value) {
    char raw=0;
    if(!read_exact(input,&raw,1))return false;
    *value=static_cast<std::uint8_t>(static_cast<unsigned char>(raw));
    return true;
}
bool read_u16(std::istream& input,std::uint16_t* value) {
    std::uint8_t a=0,b=0;
    if(!read_u8(input,&a)||!read_u8(input,&b))return false;
    *value=static_cast<std::uint16_t>(a|(static_cast<std::uint16_t>(b)<<8));
    return true;
}
bool read_i16(std::istream& input,std::int16_t* value) {
    std::uint16_t raw=0;
    if(!read_u16(input,&raw))return false;
    const std::int32_t signed_value=(raw&0x8000u)!=0
        ? static_cast<std::int32_t>(raw)-65536
        : static_cast<std::int32_t>(raw);
    *value=static_cast<std::int16_t>(signed_value);
    return true;
}
bool read_u32(std::istream& input,std::uint32_t* value) {
    std::uint16_t lo=0,hi=0;
    if(!read_u16(input,&lo)||!read_u16(input,&hi))return false;
    *value=static_cast<std::uint32_t>(lo)|(static_cast<std::uint32_t>(hi)<<16);
    return true;
}
bool finite(Vec3 v) noexcept {
    return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
}
Vec3 add(Vec3 a,Vec3 b) noexcept {return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec3 mul(Vec3 a,float s) noexcept {return {a.x*s,a.y*s,a.z*s};}
float dot(Vec3 a,Vec3 b) noexcept {return a.x*b.x+a.y*b.y+a.z*b.z;}
float length(Vec3 v) noexcept {return std::sqrt(dot(v,v));}
float cross_length(Vec3 a,Vec3 b) noexcept {
    const Vec3 c{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    return length(c);
}
void set_error(std::string* error,const char* message) {
    if(error)*error=message;
}
}  // namespace

bool validate_screen_world_mapping(const ScreenWorldMapping& mapping,
                                   std::string* error) noexcept {
    const Vec3 x=mapping.world_per_screen_x;
    const Vec3 y=mapping.world_per_screen_y;
    const float scale=mapping.world_units_per_texture_texel;
    const float x_length=length(x);
    const float y_length=length(y);
    const bool valid=finite(mapping.world_at_screen_origin)&&finite(x)&&finite(y)&&
        std::isfinite(scale)&&scale>0.0f&&scale<=2.0f&&
        std::isfinite(x_length)&&std::isfinite(y_length)&&
        x_length>1.0e-8f&&y_length>1.0e-8f&&
        cross_length(x,y)>x_length*y_length*1.0e-3f;
    if(!valid&&error)*error=
        "screen-to-ground basis must be finite, nonzero and non-collinear; "
        "sprite texel scale is a separate positive value";
    else if(valid&&error)error->clear();
    return valid;
}

bool load_gba_sprite_catalog(const std::string& path,
                             GbaSpriteCatalog* output,
                             std::string* error) {
    if(output==nullptr) {
        set_error(error,"output catalog pointer is null");
        return false;
    }
    std::ifstream input(path,std::ios::binary);
    if(!input) {
        set_error(error,"could not open OBJ texture catalog");
        return false;
    }
    input.seekg(0,std::ios::end);
    const std::streamoff size=input.tellg();
    if(size<16||static_cast<std::uint64_t>(size)>kMaxCatalogBytes) {
        set_error(error,"OBJ texture catalog size is invalid");
        return false;
    }
    input.seekg(0,std::ios::beg);

    char magic[8]{};
    if(!read_exact(input,magic,sizeof(magic))||std::memcmp(magic,kMagic,sizeof(kMagic))!=0) {
        set_error(error,"OBJ texture catalog magic is invalid");
        return false;
    }
    std::uint16_t version=0,count=0,screen_width=0,screen_height=0;
    if(!read_u16(input,&version)||!read_u16(input,&count)||
       !read_u16(input,&screen_width)||!read_u16(input,&screen_height)) {
        set_error(error,"OBJ texture catalog header is truncated");
        return false;
    }
    if(version!=kVersion||count>kMaxSprites||screen_width==0||screen_height==0||
       screen_width>512||screen_height>512) {
        set_error(error,"OBJ texture catalog header contains unsupported values");
        return false;
    }

    GbaSpriteCatalog parsed;
    parsed.screen_width=screen_width;
    parsed.screen_height=screen_height;
    parsed.sprites.reserve(count);
    bool seen_oam[kMaxSprites]{};

    for(std::uint16_t n=0;n<count;++n) {
        CapturedGbaSprite captured;
        std::uint16_t width=0,height=0;
        std::uint8_t flags=0;
        std::uint32_t pixel_bytes=0;
        if(!read_u16(input,&captured.oam_index)||
           !read_i16(input,&captured.screen_x)||
           !read_i16(input,&captured.screen_y)||
           !read_u16(input,&width)||!read_u16(input,&height)||
           !read_u16(input,&captured.tile_number)||
           !read_u8(input,&captured.object_mode)||
           !read_u8(input,&captured.priority)||
           !read_u8(input,&captured.color_depth)||
           !read_u8(input,&captured.palette_bank)||
           !read_u8(input,&flags)||
           !read_u32(input,&pixel_bytes)) {
            set_error(error,"OBJ texture catalog sprite record is truncated");
            return false;
        }
        if(captured.oam_index>=kMaxSprites||seen_oam[captured.oam_index]||
           width==0||height==0||width>64||height>64||
           (captured.color_depth!=4&&captured.color_depth!=8)||
           captured.object_mode!=0||(flags&~std::uint8_t{3})!=0||
           (captured.color_depth==4&&captured.palette_bank>15)||
           (captured.color_depth==8&&captured.palette_bank!=255)) {
            set_error(error,"OBJ texture catalog sprite metadata is invalid");
            return false;
        }
        const std::uint32_t expected=static_cast<std::uint32_t>(width)*height*4u;
        if(pixel_bytes!=expected||pixel_bytes>kMaxSpriteBytes) {
            set_error(error,"OBJ texture catalog sprite pixel size is invalid");
            return false;
        }

        captured.hflip=(flags&1u)!=0;
        captured.vflip=(flags&2u)!=0;
        captured.sprite.id=static_cast<std::uint32_t>(captured.oam_index)+1u;
        captured.sprite.texture.width=width;
        captured.sprite.texture.height=height;
        captured.sprite.texture.texels.resize(static_cast<std::size_t>(width)*height);
        for(Rgba8& texel:captured.sprite.texture.texels) {
            std::uint8_t rgba[4]{};
            if(!read_u8(input,&rgba[0])||!read_u8(input,&rgba[1])||
               !read_u8(input,&rgba[2])||!read_u8(input,&rgba[3])) {
                set_error(error,"OBJ texture catalog RGBA pixels are truncated");
                return false;
            }
            texel={rgba[0],rgba[1],rgba[2],rgba[3]};
        }
        captured.sprite.flip_x=captured.hflip;
        captured.sprite.flip_y=captured.vflip;
        seen_oam[captured.oam_index]=true;
        parsed.sprites.push_back(std::move(captured));
    }
    if(input.peek()!=std::char_traits<char>::eof()) {
        set_error(error,"OBJ texture catalog contains unexpected trailing bytes");
        return false;
    }
    *output=std::move(parsed);
    if(error)error->clear();
    return true;
}

bool instantiate_gba_sprite(const CapturedGbaSprite& captured,
                            const ScreenWorldMapping& mapping,
                            PixelSprite* output,
                            std::string* error) {
    if(output==nullptr) {
        set_error(error,"output sprite pointer is null");
        return false;
    }
    if(!validate_screen_world_mapping(mapping,error))return false;

    PixelSprite placed=captured.sprite;
    const float foot_x=static_cast<float>(captured.screen_x)+
                       static_cast<float>(captured.sprite.texture.width)*0.5f;
    const float foot_y=static_cast<float>(captured.screen_y)+
                       static_cast<float>(captured.sprite.texture.height);
    placed.foot_position=add(
        mapping.world_at_screen_origin,
        add(mul(mapping.world_per_screen_x,foot_x),
            mul(mapping.world_per_screen_y,foot_y)));
    placed.world_width=static_cast<float>(placed.texture.width)*
                       mapping.world_units_per_texture_texel;
    placed.world_height=static_cast<float>(placed.texture.height)*
                        mapping.world_units_per_texture_texel;
    placed.priority=captured.priority;
    placed.oam_index=captured.oam_index;
    placed.flip_x=captured.hflip;
    placed.flip_y=captured.vflip;
    if(!finite(placed.foot_position)||!std::isfinite(placed.world_width)||
       !std::isfinite(placed.world_height)) {
        set_error(error,"mapped sprite transform is not finite");
        return false;
    }
    *output=std::move(placed);
    if(error)error->clear();
    return true;
}


bool instantiate_gba_sprites(const GbaSpriteCatalog& catalog,
                             const ScreenWorldMapping& mapping,
                             std::vector<PixelSprite>* output,
                             std::string* error) {
    if(output==nullptr) {
        set_error(error,"output sprite vector pointer is null");
        return false;
    }
    std::vector<PixelSprite> placed;
    placed.reserve(catalog.sprites.size());
    for(const CapturedGbaSprite& captured:catalog.sprites) {
        PixelSprite sprite;
        if(!instantiate_gba_sprite(captured,mapping,&sprite,error))
            return false;
        placed.push_back(std::move(sprite));
    }
    *output=std::move(placed);
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
