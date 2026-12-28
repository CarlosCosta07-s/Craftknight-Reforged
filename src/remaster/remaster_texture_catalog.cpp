#include "remaster_texture_catalog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>
#include <tuple>
#include <utility>

namespace craftknight::remaster {
namespace {

constexpr std::array<std::uint8_t,20> kExpectedRomSha1{{
    0xCB,0xC4,0x38,0x2B,0x1F,0xF2,0xE1,0xB2,0xD3,0x11,
    0x2A,0xE8,0xFB,0xF2,0x90,0xAE,0xCA,0x66,0x21,0x21
}};
constexpr std::uint16_t kMaxCatalogAssets=4u+128u+4u*4096u;
constexpr std::uint16_t kMaxAssetIdBytes=64;
constexpr std::uint16_t kMaxSourceTiles=1024;
constexpr std::uint64_t kMaxCatalogBytes=64u*1024u*1024u;
constexpr std::uint64_t kMaxTexturePixels=512u*512u;

void set_error(std::string* error,const char* message) {
    if(error)*error=message;
}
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
    std::uint8_t lo=0,hi=0;
    if(!read_u8(input,&lo)||!read_u8(input,&hi))return false;
    *value=static_cast<std::uint16_t>(lo|(static_cast<std::uint16_t>(hi)<<8));
    return true;
}
bool read_u32(std::istream& input,std::uint32_t* value) {
    std::uint16_t lo=0,hi=0;
    if(!read_u16(input,&lo)||!read_u16(input,&hi))return false;
    *value=static_cast<std::uint32_t>(lo)|(static_cast<std::uint32_t>(hi)<<16);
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
bool valid_id(const std::string& id) {
    if(id.empty()||id.size()>kMaxAssetIdBytes)return false;
    for(const unsigned char ch:id) {
        const bool alpha=(ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z');
        const bool digit=ch>='0'&&ch<='9';
        if(!alpha&&!digit&&ch!='.'&&ch!='_'&&ch!='-')return false;
    }
    const unsigned char first=static_cast<unsigned char>(id.front());
    return (first>='A'&&first<='Z')||(first>='a'&&first<='z')||
           (first>='0'&&first<='9');
}
bool finite(Vec3 v) noexcept {
    return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
}
float dot(Vec3 a,Vec3 b) noexcept {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}
float length(Vec3 value) noexcept {
    return std::sqrt(dot(value,value));
}
bool valid_asset_metadata(const RemasterTextureAsset& asset) {
    if(!valid_id(asset.id)||asset.texture.width==0||asset.texture.height==0)
        return false;
    const std::uint64_t pixels=
        static_cast<std::uint64_t>(asset.texture.width)*asset.texture.height;
    if(pixels>kMaxTexturePixels||pixels!=asset.texture.pixels.size())
        return false;
    if(asset.source_tile_numbers.empty()||
       asset.source_tile_numbers.size()>kMaxSourceTiles)
        return false;
    std::set<std::uint16_t> unique_tiles(asset.source_tile_numbers.begin(),
                                         asset.source_tile_numbers.end());
    if(unique_tiles.size()!=asset.source_tile_numbers.size())return false;

    if(asset.kind==RemasterTextureKind::EnvironmentAlbedo) {
        return asset.source_index<=3&&asset.texture.width<=512&&
               asset.texture.height<=512&&asset.color_depth==0&&
               asset.palette_bank==255&&asset.priority==255&&
               asset.screen_x==0&&asset.screen_y==0&&
               !asset.flip_x&&!asset.flip_y;
    }
    if(asset.kind==RemasterTextureKind::BackgroundTile) {
        if(asset.source_index>3||asset.texture.width!=8||
           asset.texture.height!=8||asset.priority!=255||
           asset.screen_x!=0||asset.screen_y!=0||
           asset.flip_x||asset.flip_y||asset.source_tile_numbers.size()!=1)
            return false;
        if(asset.color_depth==4)return asset.palette_bank<=15;
        if(asset.color_depth==8)return asset.palette_bank==255;
        return false;
    }
    if(asset.kind==RemasterTextureKind::Sprite) {
        if(asset.source_index>=128||asset.texture.width>64||
           asset.texture.height>64||asset.priority>3||
           asset.screen_x < -256||asset.screen_x > 255||
           asset.screen_y < -96||asset.screen_y > 159)return false;
        if(asset.color_depth==4)return asset.palette_bank<=15;
        if(asset.color_depth==8)return asset.palette_bank==255;
        return false;
    }
    return false;
}

}  // namespace

bool load_remaster_texture_catalog(const std::string& path,
                                   RemasterTextureCatalog* output,
                                   std::string* error) {
    if(output==nullptr) {
        set_error(error,"output texture catalog pointer is null");
        return false;
    }
    std::ifstream input(path,std::ios::binary);
    if(!input) {
        set_error(error,"could not open remaster texture catalog");
        return false;
    }
    input.seekg(0,std::ios::end);
    const std::streamoff file_size=input.tellg();
    if(file_size<32||static_cast<std::uint64_t>(file_size)>kMaxCatalogBytes) {
        set_error(error,"remaster texture catalog size is invalid");
        return false;
    }
    input.seekg(0,std::ios::beg);

    char magic[8]{};
    std::uint16_t version=0,count=0;
    if(!read_exact(input,magic,sizeof(magic))||
       std::memcmp(magic,kRemasterTextureCatalogMagic,sizeof(magic))!=0||
       !read_u16(input,&version)||!read_u16(input,&count)) {
        set_error(error,"remaster texture catalog header is invalid");
        return false;
    }
    if(version!=kRemasterTextureCatalogVersion||count==0||
       count>kMaxCatalogAssets) {
        set_error(error,"remaster texture catalog version or asset count is unsupported");
        return false;
    }

    std::array<std::uint8_t,20> rom_sha1{};
    char digest_bytes[20]{};
    if(!read_exact(input,digest_bytes,sizeof(digest_bytes))) {
        set_error(error,"remaster texture catalog ROM identity is truncated");
        return false;
    }
    for(std::size_t index=0;index<rom_sha1.size();++index) {
        rom_sha1[index]=static_cast<std::uint8_t>(
            static_cast<unsigned char>(digest_bytes[index]));
    }
    if(rom_sha1!=kExpectedRomSha1) {
        set_error(error,"remaster texture catalog belongs to a different ROM");
        return false;
    }

    RemasterTextureCatalog parsed;
    parsed.source_rom_sha1="cbc4382b1fff2e1b2d3112ae8fbf290aec662121";
    parsed.assets.reserve(count);
    std::set<std::string> seen_ids;
    std::set<std::tuple<std::uint8_t,std::uint8_t,std::uint16_t,std::uint8_t>> seen_sources;

    for(std::uint16_t record=0;record<count;++record) {
        std::uint16_t id_length=0,width=0,height=0,tile_count=0;
        std::uint8_t kind=0,source_index=0,color_depth=0,palette_bank=0;
        std::int16_t screen_x=0,screen_y=0;
        std::uint8_t priority=0,flags=0;
        std::uint32_t pixel_bytes=0;
        if(!read_u16(input,&id_length)||!read_u8(input,&kind)||
           !read_u8(input,&source_index)||!read_i16(input,&screen_x)||
           !read_i16(input,&screen_y)||!read_u16(input,&width)||
           !read_u16(input,&height)||!read_u8(input,&color_depth)||
           !read_u8(input,&palette_bank)||!read_u8(input,&priority)||
           !read_u8(input,&flags)||!read_u16(input,&tile_count)||
           !read_u32(input,&pixel_bytes)) {
            set_error(error,"remaster texture catalog record header is truncated");
            return false;
        }
        if(id_length==0||id_length>kMaxAssetIdBytes||width==0||height==0||
           tile_count==0||tile_count>kMaxSourceTiles||(flags&~std::uint8_t{3})!=0) {
            set_error(error,"remaster texture catalog record metadata is invalid");
            return false;
        }
        const std::uint64_t pixels=static_cast<std::uint64_t>(width)*height;
        const std::uint64_t expected_bytes=pixels*4u;
        if(pixels>kMaxTexturePixels||expected_bytes!=pixel_bytes||
           pixel_bytes>kMaxTexturePixels*4u) {
            set_error(error,"remaster texture catalog pixel buffer size is invalid");
            return false;
        }

        RemasterTextureAsset asset;
        asset.kind=kind==1?RemasterTextureKind::EnvironmentAlbedo:
                   kind==2?RemasterTextureKind::Sprite:
                           static_cast<RemasterTextureKind>(kind);
        asset.source_index=source_index;
        asset.screen_x=screen_x;
        asset.screen_y=screen_y;
        asset.color_depth=color_depth;
        asset.palette_bank=palette_bank;
        asset.priority=priority;
        asset.flip_x=(flags&1u)!=0;
        asset.flip_y=(flags&2u)!=0;

        asset.id.resize(id_length);
        if(!read_exact(input,asset.id.data(),asset.id.size())) {
            set_error(error,"remaster texture catalog asset id is truncated");
            return false;
        }
        asset.source_tile_numbers.resize(tile_count);
        for(std::uint16_t& tile:asset.source_tile_numbers) {
            if(!read_u16(input,&tile)) {
                set_error(error,"remaster texture catalog source tile list is truncated");
                return false;
            }
        }
        asset.texture.width=width;
        asset.texture.height=height;
        asset.texture.pixels.resize(static_cast<std::size_t>(pixels));
        for(Rgba8& pixel:asset.texture.pixels) {
            std::uint8_t rgba[4]{};
            if(!read_u8(input,&rgba[0])||!read_u8(input,&rgba[1])||
               !read_u8(input,&rgba[2])||!read_u8(input,&rgba[3])) {
                set_error(error,"remaster texture catalog RGBA payload is truncated");
                return false;
            }
            pixel={rgba[0],rgba[1],rgba[2],rgba[3]};
        }

        std::uint16_t source_tile=0;
        std::uint8_t source_palette=255;
        if(asset.kind==RemasterTextureKind::BackgroundTile) {
            source_tile=asset.source_tile_numbers.front();
            source_palette=asset.palette_bank;
        }
        if(!valid_asset_metadata(asset)||!seen_ids.insert(asset.id).second||
           !seen_sources.insert({kind,source_index,source_tile,source_palette}).second) {
            set_error(error,"remaster texture catalog contains invalid or duplicate assets");
            return false;
        }
        parsed.assets.push_back(std::move(asset));
    }

    if(input.peek()!=std::char_traits<char>::eof()) {
        set_error(error,"remaster texture catalog contains unexpected trailing bytes");
        return false;
    }
    *output=std::move(parsed);
    if(error)error->clear();
    return true;
}

bool make_environment_surface_material(const RemasterTextureAsset& asset,
                                       SurfaceMaterial* output,
                                       std::string* error) {
    if(output==nullptr) {
        set_error(error,"surface material output pointer is null");
        return false;
    }
    if((asset.kind!=RemasterTextureKind::EnvironmentAlbedo&&
        asset.kind!=RemasterTextureKind::BackgroundTile)||
       !valid_asset_metadata(asset)) {
        set_error(error,"texture asset is not a valid environment albedo");
        return false;
    }
    SurfaceMaterial material;
    material.albedo=asset.texture;
    *output=std::move(material);
    if(error)error->clear();
    return true;
}

bool instantiate_remaster_sprite_from_capture(
    const RemasterTextureAsset& asset,
    std::uint32_t sprite_id,
    const ScreenWorldMapping& mapping,
    PixelSprite* output,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"pixel sprite output pointer is null");
        return false;
    }
    const Vec3 x=mapping.world_per_screen_x;
    const Vec3 y=mapping.world_per_screen_y;
    const Vec3 cross_xy{
        x.y*y.z-x.z*y.y,
        x.z*y.x-x.x*y.z,
        x.x*y.y-x.y*y.x
    };
    const float cross_magnitude=length(cross_xy);
    const float scale=mapping.world_units_per_texture_texel;
    const float tolerance=std::max(1.0e-5f,scale*1.0e-3f);
    const bool calibrated=finite(mapping.world_at_screen_origin)&&
        finite(x)&&finite(y)&&std::isfinite(scale)&&scale>0.0f&&scale<=2.0f&&
        std::abs(length(x)-scale)<=tolerance&&
        std::abs(length(y)-scale)<=tolerance&&
        std::abs(dot(x,y))<=scale*scale*1.0e-3f&&
        cross_magnitude>=scale*scale*0.999f;
    if(!calibrated||asset.kind!=RemasterTextureKind::Sprite||
       !valid_asset_metadata(asset)) {
        set_error(error,"sprite capture mapping or source metadata is invalid");
        return false;
    }
    const float foot_x=static_cast<float>(asset.screen_x)+
                       static_cast<float>(asset.texture.width)*0.5f;
    const float foot_y=static_cast<float>(asset.screen_y)+
                       static_cast<float>(asset.texture.height);
    const Vec3 foot_position{
        mapping.world_at_screen_origin.x+x.x*foot_x+y.x*foot_y,
        mapping.world_at_screen_origin.y+x.y*foot_x+y.y*foot_y,
        mapping.world_at_screen_origin.z+x.z*foot_x+y.z*foot_y
    };
    if(!finite(foot_position)) {
        set_error(error,"calibrated sprite world foot position is not finite");
        return false;
    }
    return instantiate_remaster_sprite(
        asset,sprite_id,foot_position,
        mapping.world_units_per_texture_texel,output,error);
}

bool instantiate_remaster_sprite(const RemasterTextureAsset& asset,
                                 std::uint32_t sprite_id,
                                 Vec3 calibrated_foot_position,
                                 float world_units_per_texel,
                                 PixelSprite* output,
                                 std::string* error) {
    if(output==nullptr) {
        set_error(error,"pixel sprite output pointer is null");
        return false;
    }
    if(asset.kind!=RemasterTextureKind::Sprite||!valid_asset_metadata(asset)||
       sprite_id==0||!finite(calibrated_foot_position)||
       !std::isfinite(world_units_per_texel)||world_units_per_texel<=0.0f||
       world_units_per_texel>2.0f) {
        set_error(error,"sprite asset or calibrated world transform is invalid");
        return false;
    }
    PixelSprite sprite;
    sprite.id=sprite_id;
    sprite.texture.width=asset.texture.width;
    sprite.texture.height=asset.texture.height;
    sprite.texture.texels=asset.texture.pixels;
    sprite.foot_position=calibrated_foot_position;
    sprite.world_width=static_cast<float>(asset.texture.width)*world_units_per_texel;
    sprite.world_height=static_cast<float>(asset.texture.height)*world_units_per_texel;
    sprite.priority=asset.priority;
    sprite.oam_index=asset.source_index;
    sprite.flip_x=asset.flip_x;
    sprite.flip_y=asset.flip_y;
    if(!std::isfinite(sprite.world_width)||!std::isfinite(sprite.world_height)||
       sprite.world_width>128.0f||sprite.world_height>128.0f) {
        set_error(error,"sprite world dimensions exceed the supported bounds");
        return false;
    }
    *output=std::move(sprite);
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
