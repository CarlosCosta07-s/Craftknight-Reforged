#include "remaster_scene_preview_config.h"
#include "remaster_texture_catalog.h"
#include "remaster_tilemap.h"
#include "software_renderer.h"

#include <filesystem>
#include <iostream>
#include <string>

using namespace craftknight::remaster;

namespace {
bool inside_build(const std::filesystem::path& input,
                  bool must_exist,
                  std::filesystem::path* resolved_output) {
    std::error_code error;
    const std::filesystem::path current=std::filesystem::current_path(error);
    if(error)return false;
    const std::filesystem::path build_root=
        std::filesystem::weakly_canonical(current/"build",error);
    if(error)return false;
    std::filesystem::path candidate=input.is_absolute()
        ? input : current/input;
    if(must_exist) {
        if(!std::filesystem::is_regular_file(candidate,error)||error)return false;
    } else {
        candidate=std::filesystem::weakly_canonical(candidate,error);
        if(error)return false;
    }
    candidate=std::filesystem::weakly_canonical(candidate,error);
    if(error)return false;
    auto root_it=build_root.begin();
    auto candidate_it=candidate.begin();
    for(;root_it!=build_root.end();++root_it,++candidate_it) {
        if(candidate_it==candidate.end()||*root_it!=*candidate_it)return false;
    }
    if(candidate==build_root)return false;
    if(resolved_output)*resolved_output=candidate;
    return true;
}
void usage() {
    std::cerr
        <<"Usage: CraftknightRemasterScenePreview --textures build/scene/textures.snrtx "
          "--tilemaps build/scene/tilemaps.sntm --config build/scene/preview.cfg "
          "--out build/scene/preview.ppm\n";
}
}

int main(int argc,char** argv) {
    std::filesystem::path textures_path,tilemaps_path,config_path,output_path;
    for(int index=1;index<argc;++index) {
        const std::string argument=argv[index];
        if(index+1>=argc) {
            usage();
            return 2;
        }
        const std::filesystem::path value=argv[++index];
        if(argument=="--textures")textures_path=value;
        else if(argument=="--tilemaps")tilemaps_path=value;
        else if(argument=="--config")config_path=value;
        else if(argument=="--out")output_path=value;
        else {
            std::cerr<<"Unknown argument: "<<argument<<'\n';
            usage();
            return 2;
        }
    }
    if(textures_path.empty()||tilemaps_path.empty()||
       config_path.empty()||output_path.empty()) {
        usage();
        return 2;
    }

    std::filesystem::path resolved_textures,resolved_tilemaps;
    std::filesystem::path resolved_config,resolved_output;
    if(!inside_build(textures_path,true,&resolved_textures)||
       !inside_build(tilemaps_path,true,&resolved_tilemaps)||
       !inside_build(config_path,true,&resolved_config)||
       !inside_build(output_path,false,&resolved_output)) {
        std::cerr<<"All preview inputs and output must resolve to files below ignored build/.\n";
        return 2;
    }
    if(std::filesystem::exists(resolved_output)) {
        std::cerr<<"Refusing to overwrite an existing preview: "<<resolved_output<<'\n';
        return 2;
    }
    std::error_code directory_error;
    std::filesystem::create_directories(
        resolved_output.parent_path(),directory_error);
    if(directory_error) {
        std::cerr<<"Could not create preview output directory: "
                 <<directory_error.message()<<'\n';
        return 2;
    }

    RemasterScenePreviewConfig config;
    std::string error;
    if(!load_remaster_scene_preview_config(
           resolved_config.string(),&config,&error)) {
        std::cerr<<"Invalid remaster scene calibration: "<<error<<'\n';
        return 2;
    }

    RemasterTextureCatalog textures;
    if(!load_remaster_texture_catalog(
           resolved_textures.string(),&textures,&error)) {
        std::cerr<<"Could not load original texture catalog: "<<error<<'\n';
        return 2;
    }
    RemasterTilemapCatalog tilemaps;
    if(!load_remaster_tilemap_catalog(
           resolved_tilemaps.string(),textures,&tilemaps,&error)) {
        std::cerr<<"Could not load captured BG tilemaps: "<<error<<'\n';
        return 2;
    }

    Scene scene;
    RemasterSceneBuildStats build_stats;
    if(!build_remaster_scene_from_catalogs(
           textures,tilemaps,config.scene,&scene,&build_stats,&error)) {
        std::cerr<<"Could not assemble calibrated preview scene: "<<error<<'\n';
        return 2;
    }

    SoftwareRenderer renderer;
    Image image;
    RenderStats render_stats;
    if(!renderer.render(
           scene,config.width,config.height,&image,&render_stats,&error)) {
        std::cerr<<"CPU remaster preview failed: "<<error<<'\n';
        return 2;
    }
    if(!SoftwareRenderer::write_ppm(image,resolved_output.string(),&error)) {
        std::cerr<<"Could not write scene preview: "<<error<<'\n';
        return 2;
    }

    std::cout<<"Rendered calibrated remaster scene preview.\n"
             <<"Output: "<<resolved_output.string()<<'\n'
             <<"BG layers: "<<build_stats.background_layers_built
             <<", visible BG tiles: "<<build_stats.textured_tile_cells
             <<", OBJ sprites: "<<build_stats.sprites_built<<'\n'
             <<"Triangles: "<<render_stats.triangles_submitted
             <<", sprite fragments: "<<render_stats.sprite_fragments_drawn<<'\n'
             <<"Renderer: isolated CPU reference (not game-window integration).\n";
    return 0;
}
