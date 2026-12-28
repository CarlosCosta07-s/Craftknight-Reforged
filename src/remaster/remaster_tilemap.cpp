#include "remaster_tilemap.h"

#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace craftknight::remaster {
namespace {

constexpr std::array<std::uint8_t,20> kExpectedRomSha1{{
    0xCB,0xC4,0x38,0x2B,0x1F,0xF2,0xE1,0xB2,0xD3,0x11,
    0x2A,0xE8,0xFB,0xF2,0x90,0xAE,0xCA,0x66,0x21,0x21
}};
constexpr std::uint64_t kMaxTilemapCatalogBytes=1024u*1024u;
constexpr std::uint16_t kMaxTilemapCount=4;
constexpr std::uint16_t kMaxMapDimension=64;
constexpr std::uint32_t kMaxTilemapCells=4096;
constexpr float kEpsilon=1.0e-6f;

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
Vec3 add(Vec3 a,Vec3 b) noexcept {
    return {a.x+b.x,a.y+b.y,a.z+b.z};
}
Vec3 sub(Vec3 a,Vec3 b) noexcept {
    return {a.x-b.x,a.y-b.y,a.z-b.z};
}
Vec3 mul(Vec3 a,float scale) noexcept {
    return {a.x*scale,a.y*scale,a.z*scale};
}
float dot(Vec3 a,Vec3 b) noexcept {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}
Vec3 cross(Vec3 a,Vec3 b) noexcept {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
float length(Vec3 v) noexcept {
    return std::sqrt(dot(v,v));
}
bool finite(Vec3 v) noexcept {
    return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
}
Vec3 normalize(Vec3 v) noexcept {
    const float magnitude=length(v);
    return magnitude>kEpsilon?mul(v,1.0f/magnitude):Vec3{};
}

bool valid_tilemap(const RemasterTilemap& tilemap) {
    if(tilemap.background_index>3||
       (tilemap.color_depth!=4&&tilemap.color_depth!=8)||
       tilemap.priority>3||tilemap.width_tiles==0||tilemap.height_tiles==0||
       tilemap.width_tiles>kMaxMapDimension||
       tilemap.height_tiles>kMaxMapDimension||
       tilemap.scroll_x>511||tilemap.scroll_y>511)
        return false;
    const std::uint32_t expected=
        static_cast<std::uint32_t>(tilemap.width_tiles)*tilemap.height_tiles;
    if(expected>kMaxTilemapCells||tilemap.cells.size()!=expected)return false;
    for(const RemasterTileCell& cell:tilemap.cells) {
        if(cell.tile_number>1023)return false;
        if(tilemap.color_depth==4) {
            if(cell.palette_bank>15)return false;
        } else if(cell.palette_bank!=255) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool load_remaster_tilemap_catalog(
    const std::string& path,
    const RemasterTextureCatalog& textures,
    RemasterTilemapCatalog* output,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"tilemap catalog output pointer is null");
        return false;
    }
    if(textures.source_rom_sha1!="cbc4382b1fff2e1b2d3112ae8fbf290aec662121") {
        set_error(error,"texture catalog ROM identity is not the pinned USA source");
        return false;
    }
    std::ifstream input(path,std::ios::binary);
    if(!input) {
        set_error(error,"could not open remaster tilemap catalog");
        return false;
    }
    input.seekg(0,std::ios::end);
    const std::streamoff file_size=input.tellg();
    if(file_size<32||static_cast<std::uint64_t>(file_size)>kMaxTilemapCatalogBytes) {
        set_error(error,"remaster tilemap catalog size is invalid");
        return false;
    }
    input.seekg(0,std::ios::beg);

    char magic[8]{};
    std::uint16_t version=0,count=0;
    if(!read_exact(input,magic,sizeof(magic))||
       std::memcmp(magic,"SNTMAP01",8)!=0||
       !read_u16(input,&version)||!read_u16(input,&count)) {
        set_error(error,"remaster tilemap catalog header is invalid");
        return false;
    }
    if(version!=2||count==0||count>kMaxTilemapCount) {
        set_error(error,"remaster tilemap catalog version or map count is unsupported");
        return false;
    }

    char digest_bytes[20]{};
    if(!read_exact(input,digest_bytes,sizeof(digest_bytes))) {
        set_error(error,"remaster tilemap catalog ROM identity is truncated");
        return false;
    }
    for(std::size_t i=0;i<kExpectedRomSha1.size();++i) {
        if(static_cast<std::uint8_t>(static_cast<unsigned char>(digest_bytes[i]))!=
           kExpectedRomSha1[i]) {
            set_error(error,"remaster tilemap catalog belongs to a different ROM");
            return false;
        }
    }

    RemasterTilemapCatalog parsed;
    parsed.source_rom_sha1=textures.source_rom_sha1;
    parsed.tilemaps.reserve(count);
    std::set<std::uint8_t> seen_backgrounds;
    std::set<std::uint16_t> used_tile_assets;

    for(std::uint16_t map_index=0;map_index<count;++map_index) {
        RemasterTilemap tilemap;
        std::uint8_t depth=0,priority=0,reserved=0;
        std::uint32_t cell_count=0;
        if(!read_u8(input,&tilemap.background_index)||
           !read_u8(input,&depth)||!read_u8(input,&priority)||
           !read_u8(input,&reserved)||
           !read_u16(input,&tilemap.width_tiles)||
           !read_u16(input,&tilemap.height_tiles)||
           !read_u16(input,&tilemap.scroll_x)||
           !read_u16(input,&tilemap.scroll_y)||
           !read_u32(input,&tilemap.char_base)||
           !read_u32(input,&tilemap.screen_base)||
           !read_u32(input,&cell_count)) {
            set_error(error,"remaster tilemap record header is truncated");
            return false;
        }
        tilemap.color_depth=depth;
        tilemap.priority=priority;
        if(tilemap.background_index>3||!seen_backgrounds.insert(tilemap.background_index).second||
           (depth!=4&&depth!=8)||priority>3||reserved!=0||tilemap.width_tiles==0||
           tilemap.height_tiles==0||tilemap.width_tiles>kMaxMapDimension||
           tilemap.height_tiles>kMaxMapDimension||tilemap.scroll_x>511||
           tilemap.scroll_y>511||
           cell_count!=static_cast<std::uint32_t>(tilemap.width_tiles)*tilemap.height_tiles||
           cell_count>kMaxTilemapCells) {
            set_error(error,"remaster tilemap dimensions or BG metadata are invalid");
            return false;
        }

        tilemap.cells.reserve(cell_count);
        for(std::uint32_t cell_index=0;cell_index<cell_count;++cell_index) {
            RemasterTileCell cell;
            std::uint8_t flags=0;
            if(!read_u16(input,&cell.tile_number)||
               !read_u8(input,&cell.palette_bank)||
               !read_u8(input,&flags)||
               !read_u16(input,&cell.texture_asset_index)) {
                set_error(error,"remaster tilemap cell payload is truncated");
                return false;
            }
            if(cell.tile_number>1023||(flags&~std::uint8_t{3})!=0||
               (depth==4&&cell.palette_bank>15)||
               (depth==8&&cell.palette_bank!=255)) {
                set_error(error,"remaster tilemap cell source metadata is invalid");
                return false;
            }
            cell.flip_x=(flags&1u)!=0;
            cell.flip_y=(flags&2u)!=0;
            if(cell.texture_asset_index!=kNoRemasterTileTexture) {
                if(cell.texture_asset_index>=textures.assets.size()) {
                    set_error(error,"remaster tilemap cell references a missing texture asset");
                    return false;
                }
                const RemasterTextureAsset& asset=textures.assets[cell.texture_asset_index];
                if(asset.kind!=RemasterTextureKind::BackgroundTile||
                   asset.source_index!=tilemap.background_index||
                   asset.source_tile_numbers.size()!=1||
                   asset.source_tile_numbers[0]!=cell.tile_number||
                   asset.color_depth!=depth||
                   asset.palette_bank!=cell.palette_bank) {
                    set_error(error,"remaster tilemap cell does not match its packed BG tile asset");
                    return false;
                }
                used_tile_assets.insert(cell.texture_asset_index);
            }
            tilemap.cells.push_back(cell);
        }
        if(!valid_tilemap(tilemap)) {
            set_error(error,"remaster tilemap failed structural validation");
            return false;
        }
        parsed.tilemaps.push_back(std::move(tilemap));
    }

    for(std::size_t i=0;i<textures.assets.size();++i) {
        if(textures.assets[i].kind==RemasterTextureKind::BackgroundTile&&
           used_tile_assets.find(static_cast<std::uint16_t>(i))==used_tile_assets.end()) {
            set_error(error,"texture catalog contains a BG tile not used by its tilemaps");
            return false;
        }
    }
    if(input.peek()!=std::char_traits<char>::eof()) {
        set_error(error,"remaster tilemap catalog contains unexpected trailing bytes");
        return false;
    }
    *output=std::move(parsed);
    if(error)error->clear();
    return true;
}

bool build_remaster_tilemap_mesh(
    const RemasterTilemap& tilemap,
    const RemasterTextureCatalog& textures,
    const TilemapWorldMapping& mapping,
    Mesh* output_mesh,
    std::vector<SurfaceMaterial>* output_materials,
    std::string* error) {
    if(output_mesh==nullptr||output_materials==nullptr) {
        set_error(error,"tilemap mesh/material output pointer is null");
        return false;
    }
    if(!valid_tilemap(tilemap)||
       !finite(mapping.world_origin)||!finite(mapping.world_per_tile_x)||
       !finite(mapping.world_per_tile_y)||!finite(mapping.front_normal)) {
        set_error(error,"tilemap or calibrated world mapping is invalid");
        return false;
    }
    const Vec3 cross_xy=cross(mapping.world_per_tile_x,mapping.world_per_tile_y);
    const Vec3 normal=normalize(mapping.front_normal);
    if(length(cross_xy)<kEpsilon||length(normal)<0.99f||
       std::abs(dot(normalize(cross_xy),normal))<0.99f) {
        set_error(error,"tilemap world basis is degenerate or its front normal is not aligned");
        return false;
    }

    Mesh mesh;
    std::vector<SurfaceMaterial> materials;
    std::map<std::uint16_t,std::uint32_t> material_indices;
    std::set<std::uint16_t> required_assets;
    for(const RemasterTileCell& cell:tilemap.cells) {
        if(cell.texture_asset_index==kNoRemasterTileTexture)continue;
        if(cell.texture_asset_index>=textures.assets.size()) {
            set_error(error,"tilemap references a texture outside the loaded catalog");
            return false;
        }
        required_assets.insert(cell.texture_asset_index);
    }
    const std::uint64_t material_total=
        static_cast<std::uint64_t>(output_materials->size())+required_assets.size();
    const std::uint64_t maximum_vertices=
        static_cast<std::uint64_t>(output_mesh->vertices.size())+
        static_cast<std::uint64_t>(required_assets.empty()?0:tilemap.cells.size())*4u;
    if(material_total>std::numeric_limits<std::uint32_t>::max()||
       maximum_vertices>std::numeric_limits<std::uint32_t>::max()) {
        set_error(error,"tilemap would exceed renderer index limits");
        return false;
    }
    for(const std::uint16_t asset_index:required_assets) {
        const RemasterTextureAsset& asset=textures.assets[asset_index];
        if(asset.kind!=RemasterTextureKind::BackgroundTile||
           asset.source_index!=tilemap.background_index||
           asset.color_depth!=tilemap.color_depth) {
            set_error(error,"tilemap material is not an original tile from its BG layer");
            return false;
        }
        SurfaceMaterial material;
        if(!make_environment_surface_material(asset,&material,error))return false;
        const std::uint32_t index=static_cast<std::uint32_t>(
            output_materials->size()+materials.size());
        material_indices.emplace(asset_index,index);
        materials.push_back(std::move(material));
    }

    const Vec3 tangent=normalize(mapping.world_per_tile_x);
    const Vec3 bitangent=normalize(sub(
        mapping.world_per_tile_y,
        mul(normal,dot(mapping.world_per_tile_y,normal))));
    if(length(tangent)<0.99f||length(bitangent)<0.99f) {
        set_error(error,"tilemap world-space tangent frame is degenerate");
        return false;
    }
    const bool reverse_winding=dot(cross_xy,normal)<0.0f;
    mesh.vertices.reserve(required_assets.empty()?0:tilemap.cells.size()*4u);
    mesh.triangles.reserve(required_assets.empty()?0:tilemap.cells.size()*2u);

    for(std::uint16_t y=0;y<tilemap.height_tiles;++y) {
        for(std::uint16_t x=0;x<tilemap.width_tiles;++x) {
            const RemasterTileCell& cell=
                tilemap.cells[static_cast<std::size_t>(y)*tilemap.width_tiles+x];
            if(cell.texture_asset_index==kNoRemasterTileTexture)continue;
            const RemasterTextureAsset& source_asset=
                textures.assets[cell.texture_asset_index];
            if(source_asset.source_tile_numbers.size()!=1||
               source_asset.source_tile_numbers[0]!=cell.tile_number||
               source_asset.palette_bank!=cell.palette_bank||
               source_asset.color_depth!=tilemap.color_depth) {
                set_error(error,"tilemap cell does not match its referenced source tile");
                return false;
            }
            const auto material_it=material_indices.find(cell.texture_asset_index);
            if(material_it==material_indices.end()) {
                set_error(error,"tilemap material index was not resolved");
                return false;
            }
            const Vec3 cell_origin=add(
                mapping.world_origin,
                add(mul(mapping.world_per_tile_x,static_cast<float>(x)),
                    mul(mapping.world_per_tile_y,static_cast<float>(y))));
            const Vec3 p00=cell_origin;
            const Vec3 p10=add(cell_origin,mapping.world_per_tile_x);
            const Vec3 p01=add(cell_origin,mapping.world_per_tile_y);
            const Vec3 p11=add(p10,mapping.world_per_tile_y);
            const float u0=cell.flip_x?1.0f:0.0f;
            const float u1=cell.flip_x?0.0f:1.0f;
            const float v0=cell.flip_y?1.0f:0.0f;
            const float v1=cell.flip_y?0.0f:1.0f;
            const std::uint32_t base=static_cast<std::uint32_t>(
                output_mesh->vertices.size()+mesh.vertices.size());
            const auto make_vertex=[&](Vec3 position,float u,float v) {
                Vertex vertex;
                vertex.position=position;
                vertex.normal=normal;
                vertex.tangent=tangent;
                vertex.bitangent=bitangent;
                vertex.u=u;
                vertex.v=v;
                return vertex;
            };
            mesh.vertices.push_back(make_vertex(p00,u0,v0));
            mesh.vertices.push_back(make_vertex(p10,u1,v0));
            mesh.vertices.push_back(make_vertex(p11,u1,v1));
            mesh.vertices.push_back(make_vertex(p01,u0,v1));
            const std::uint32_t material_index=material_it->second;
            const std::uint32_t composition_order=gba_bg_composition_order(
                tilemap.priority,tilemap.background_index);
            if(reverse_winding) {
                mesh.triangles.push_back({base,base+2u,base+1u,{255,255,255,255},
                                          material_index,composition_order});
                mesh.triangles.push_back({base,base+3u,base+2u,{255,255,255,255},
                                          material_index,composition_order});
            } else {
                mesh.triangles.push_back({base,base+1u,base+2u,{255,255,255,255},
                                          material_index,composition_order});
                mesh.triangles.push_back({base,base+2u,base+3u,{255,255,255,255},
                                          material_index,composition_order});
            }
        }
    }

    output_mesh->vertices.insert(output_mesh->vertices.end(),
                                  mesh.vertices.begin(),mesh.vertices.end());
    output_mesh->triangles.insert(output_mesh->triangles.end(),
                                   mesh.triangles.begin(),mesh.triangles.end());
    output_materials->insert(output_materials->end(),
                             std::make_move_iterator(materials.begin()),
                             std::make_move_iterator(materials.end()));
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
