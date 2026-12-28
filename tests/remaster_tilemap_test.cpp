#include "remaster_tilemap.h"

#include <chrono>
#include <cmath>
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
std::string temporary_path() {
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    return (std::filesystem::temp_directory_path()/
        ("craftknight-remaster-map-"+std::to_string(stamp)+".sntm")).string();
}
void write_tilemap(
    const std::string& path,
    const std::vector<RemasterTilemap>& maps,
    bool valid_sha=true,
    bool append_trailing=false) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write("SNTMAP01",8);
    u16(out,2);
    u16(out,static_cast<std::uint16_t>(maps.size()));
    const std::uint8_t digest[20]={
        0xcb,0xc4,0x38,0x2b,0x1f,0xf2,0xe1,0xb2,0xd3,0x11,
        0x2a,0xe8,0xfb,0xf2,0x90,0xae,0xca,0x66,0x21,0x21
    };
    for(const std::uint8_t value:digest)u8(out,valid_sha?value:0);
    for(const RemasterTilemap& map:maps) {
        u8(out,map.background_index);
        u8(out,map.color_depth);
        u8(out,map.priority);
        u8(out,0);  // Reserved; must remain zero.
        u16(out,map.width_tiles);
        u16(out,map.height_tiles);
        u16(out,map.scroll_x);
        u16(out,map.scroll_y);
        u32(out,map.char_base);
        u32(out,map.screen_base);
        u32(out,static_cast<std::uint32_t>(map.cells.size()));
        for(const RemasterTileCell& cell:map.cells) {
            u16(out,cell.tile_number);
            u8(out,cell.palette_bank);
            const std::uint8_t flags=static_cast<std::uint8_t>(
                (cell.flip_x?1u:0u)|(cell.flip_y?2u:0u));
            u8(out,flags);
            u16(out,cell.texture_asset_index);
        }
    }
    if(append_trailing)u8(out,0x7f);
}
RemasterTextureAsset source_tile() {
    RemasterTextureAsset asset;
    asset.id="bg0_tile_0001_pal_02";
    asset.kind=RemasterTextureKind::BackgroundTile;
    asset.source_index=0;
    asset.color_depth=4;
    asset.palette_bank=2;
    asset.priority=255;
    asset.source_tile_numbers={1};
    asset.texture.width=8;
    asset.texture.height=8;
    asset.texture.pixels.assign(64,{40,80,120,255});
    return asset;
}
RemasterTextureCatalog source_catalog() {
    RemasterTextureCatalog textures;
    textures.source_rom_sha1="cbc4382b1fff2e1b2d3112ae8fbf290aec662121";
    textures.assets.push_back(source_tile());
    return textures;
}
RemasterTilemap sample_map() {
    RemasterTilemap map;
    map.background_index=0;
    map.color_depth=4;
    map.priority=2;
    map.width_tiles=2;
    map.height_tiles=1;
    map.scroll_x=3;
    map.scroll_y=5;
    map.char_base=0;
    map.screen_base=0x800;
    map.cells={
        {1,2,true,false,0},
        {0,2,false,false,kNoRemasterTileTexture}
    };
    return map;
}
bool close(float a,float b) {
    return std::abs(a-b)<1.0e-5f;
}
}

int main() {
    std::string error;
    const std::string path=temporary_path();
    RemasterTextureCatalog textures=source_catalog();
    RemasterTilemapCatalog maps;

    write_tilemap(path,{sample_map()});
    check(load_remaster_tilemap_catalog(path,textures,&maps,&error),
          "loads a ROM-pinned original BG tilemap");
    check(maps.source_rom_sha1==textures.source_rom_sha1,
          "tilemap retains the verified ROM identity");
    check(maps.tilemaps.size()==1,"loads one captured BG tilemap");
    if(maps.tilemaps.size()==1) {
        const RemasterTilemap& map=maps.tilemaps[0];
        check(map.background_index==0&&map.priority==2&&
              map.width_tiles==2&&map.height_tiles==1,
              "keeps BG identity and the captured 2x1 tile grid");
        check(map.scroll_x==3&&map.scroll_y==5&&map.screen_base==0x800,
              "keeps hardware scroll and map-base metadata");
        check(map.cells[0].tile_number==1&&map.cells[0].flip_x&&
              map.cells[0].texture_asset_index==0,
              "resolves a cell to the exact palette-specific source tile");
        check(map.cells[1].texture_asset_index==kNoRemasterTileTexture,
              "preserves an empty/fully transparent tile cell");

        TilemapWorldMapping mapping;
        mapping.world_origin={10,20,0};
        mapping.world_per_tile_x={1,0,0};
        mapping.world_per_tile_y={0,-1,0};
        mapping.front_normal={0,0,1};
        Mesh mesh;
        std::vector<SurfaceMaterial> materials;
        check(build_remaster_tilemap_mesh(map,textures,mapping,&mesh,&materials,&error),
              "builds a flat mesh from the original captured tile grid");
        check(mesh.vertices.size()==4&&mesh.triangles.size()==2,
              "emits geometry only for the source cell with visible texture pixels");
        check(materials.size()==1&&materials[0].albedo.width==8,
              "creates one nearest-sampled surface material for the original tile");
        if(mesh.vertices.size()==4&&mesh.triangles.size()==2) {
            check(close(mesh.vertices[0].position.x,10)&&
                  close(mesh.vertices[0].position.y,20),
                  "places the first tile at the calibrated map origin");
            check(close(mesh.vertices[1].position.x,11)&&
                  close(mesh.vertices[1].position.y,20)&&
                  close(mesh.vertices[3].position.y,19),
                  "uses the explicit one-tile world basis for cell size and direction");
            check(close(mesh.vertices[0].u,1)&&close(mesh.vertices[1].u,0),
                  "maps the captured horizontal flip through UVs without altering pixels");
            const Triangle& tri=mesh.triangles[0];
            const Vec3 edge_a={
                mesh.vertices[tri.b].position.x-mesh.vertices[tri.a].position.x,
                mesh.vertices[tri.b].position.y-mesh.vertices[tri.a].position.y,
                mesh.vertices[tri.b].position.z-mesh.vertices[tri.a].position.z
            };
            const Vec3 edge_b={
                mesh.vertices[tri.c].position.x-mesh.vertices[tri.a].position.x,
                mesh.vertices[tri.c].position.y-mesh.vertices[tri.a].position.y,
                mesh.vertices[tri.c].position.z-mesh.vertices[tri.a].position.z
            };
            const float face_z=edge_a.x*edge_b.y-edge_a.y*edge_b.x;
            check(face_z>0.0f,"keeps tile surface winding aligned to its explicit front normal");
            check(mesh.triangles[0].material_index==0,
                  "assigns the tile geometry to its resolved original material");
        }

        Mesh appended;
        appended.vertices.push_back(Vertex{});
        std::vector<SurfaceMaterial> appended_materials;
        check(build_remaster_tilemap_mesh(
                  map,textures,mapping,&appended,&appended_materials,&error),
              "can append tilemap geometry to an existing scene mesh");
        check(appended.triangles.size()==2&&appended.triangles[0].a>=1,
              "appended triangle indices include the pre-existing vertex offset");
    }

    write_tilemap(path,{sample_map()},false);
    check(!load_remaster_tilemap_catalog(path,textures,&maps,&error),
          "rejects a tilemap catalog from a different ROM");

    write_tilemap(path,{sample_map()},true,true);
    check(!load_remaster_tilemap_catalog(path,textures,&maps,&error),
          "rejects trailing bytes in the tilemap catalog");

    RemasterTilemap wrong_tile=sample_map();
    wrong_tile.cells[0].tile_number=2;
    write_tilemap(path,{wrong_tile});
    check(!load_remaster_tilemap_catalog(path,textures,&maps,&error),
          "rejects a cell whose tile number does not match its original asset");

    RemasterTilemap bad_depth=sample_map();
    bad_depth.color_depth=8;
    write_tilemap(path,{bad_depth});
    check(!load_remaster_tilemap_catalog(path,textures,&maps,&error),
          "rejects invalid palette/depth metadata for a referenced tile");

    RemasterTilemap unreferenced=sample_map();
    unreferenced.cells[0].texture_asset_index=kNoRemasterTileTexture;
    write_tilemap(path,{unreferenced});
    check(!load_remaster_tilemap_catalog(path,textures,&maps,&error),
          "rejects a packed original BG tile that is not referenced by any cell");

    write_tilemap(path,{sample_map()});
    check(load_remaster_tilemap_catalog(path,textures,&maps,&error),
          "reloads a valid tilemap before mapping validation");
    if(maps.tilemaps.size()==1) {
        TilemapWorldMapping invalid_mapping;
        invalid_mapping.world_per_tile_y={0,0,0};
        Mesh mesh;
        std::vector<SurfaceMaterial> materials;
        check(!build_remaster_tilemap_mesh(
                  maps.tilemaps[0],textures,invalid_mapping,&mesh,&materials,&error),
              "rejects a degenerate/un-calibrated world grid");
    }

    std::remove(path.c_str());
    if(failures) {
        std::cerr<<failures<<" remaster tilemap test(s) failed\n";
        return 1;
    }
    std::cout<<"All remaster tilemap catalog and mesh tests passed\n";
    return 0;
}
