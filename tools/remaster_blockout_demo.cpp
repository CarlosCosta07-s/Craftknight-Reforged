#include "software_renderer.h"

#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
using namespace craftknight::remaster;

namespace {
void quad(Mesh& mesh,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Rgba8 color){
    const auto n=static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({a});mesh.vertices.push_back({b});
    mesh.vertices.push_back({c});mesh.vertices.push_back({d});
    mesh.triangles.push_back({n,n+1,n+2,color});
    mesh.triangles.push_back({n,n+2,n+3,color});
}
void box(Mesh& mesh,float x0,float y0,float z0,float x1,float y1,float z1,
         Rgba8 front,Rgba8 side,Rgba8 top){
    quad(mesh,{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},{x0,y0,z1},front);
    quad(mesh,{x1,y0,z0},{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},side);
    quad(mesh,{x0,y1,z0},{x1,y1,z0},{x1,y1,z1},{x0,y1,z1},side);
    quad(mesh,{x0,y0,z0},{x0,y1,z0},{x0,y1,z1},{x0,y0,z1},front);
    quad(mesh,{x0,y0,z1},{x1,y0,z1},{x1,y1,z1},{x0,y1,z1},top);
}
void tile(Mesh& mesh,float x,float y,Rgba8 color){
    quad(mesh,{x,y,0},{x+1,y,0},{x+1,y+1,0},{x,y+1,0},color);
}
void roof(Mesh& mesh,float x0,float y0,float x1,float y1,float z,Rgba8 a,Rgba8 b){
    const float mid=(y0+y1)*0.5f;
    quad(mesh,{x0,y0,z-0.5f},{x1,y0,z-0.5f},{x1,mid,z},{x0,mid,z},a);
    quad(mesh,{x0,mid,z},{x1,mid,z},{x1,y1,z-0.5f},{x0,y1,z-0.5f},b);
    box(mesh,x0-0.12f,y0-0.10f,z-0.58f,x1+0.12f,y0+0.04f,z-0.40f,
        {139,71,49,255},{111,56,42,255},{174,91,59,255});
}
void tree(Mesh& mesh,float x,float y,float scale){
    box(mesh,x-scale*0.12f,y-scale*0.12f,0,x+scale*0.12f,y+scale*0.12f,scale*0.8f,
        {101,71,48,255},{82,59,43,255},{119,84,50,255});
    box(mesh,x-scale*0.48f,y-scale*0.42f,scale*0.55f,
        x+scale*0.48f,y+scale*0.42f,scale*1.45f,
        {54,135,75,255},{39,112,63,255},{89,169,83,255});
    box(mesh,x-scale*0.32f,y-scale*0.30f,scale*1.35f,
        x+scale*0.32f,y+scale*0.30f,scale*1.78f,
        {72,158,82,255},{48,128,71,255},{105,184,93,255});
}
PixelSprite make_debug_texture(std::uint32_t id,Vec3 foot,Rgba8 tunic,Rgba8 hair){
    // Temporary debug texture only. This is not a Summon Night character asset.
    constexpr std::uint16_t width=12,height=16;
    PixelSprite sprite;
    sprite.id=id;
    sprite.texture.width=width;
    sprite.texture.height=height;
    sprite.texture.texels.resize(width*height,{0,0,0,0});
    sprite.foot_position=foot;
    sprite.world_width=0.9f;
    sprite.world_height=1.25f;
    const Rgba8 outline{32,36,43,255},skin{238,184,139,255},boots{64,49,43,255};
    auto set=[&](int x,int y,Rgba8 value){
        sprite.texture.texels[static_cast<std::size_t>(y)*width+static_cast<std::size_t>(x)]=value;
    };
    for(int y=1;y<=6;++y)for(int x=3;x<=8;++x)set(x,y,outline);
    for(int y=2;y<=5;++y)for(int x=4;x<=7;++x)set(x,y,skin);
    for(int x=3;x<=8;++x)set(x,1,hair);
    for(int x=3;x<=4;++x)set(x,2,hair);
    for(int x=7;x<=8;++x)set(x,2,hair);
    set(5,4,outline);set(7,4,outline);
    for(int y=7;y<=12;++y)for(int x=2;x<=9;++x)set(x,y,outline);
    for(int y=7;y<=11;++y)for(int x=3;x<=8;++x)set(x,y,tunic);
    for(int y=12;y<=14;++y){
        set(3,y,boots);set(4,y,boots);set(7,y,boots);set(8,y,boots);
    }
    return sprite;
}
}

int main(int argc,char** argv){
    const std::string output=argc>1?argv[1]:"remaster-blockout.ppm";
    Scene scene;
    // Original exploration is top-down with the map axes kept cardinal.
    configure_original_camera(scene.camera,CameraProfile::OriginalOverworldTopDown,
                              {0.0f,0.0f,0.0f},15.5f);
    scene.lighting.directional.direction={-0.45f,-0.55f,1.0f};
    scene.lighting.directional.ambient=0.48f;
    scene.lighting.directional.diffuse=0.62f;
    scene.clear_color={117,169,191,255};
    Mesh town;
    for(int y=-5;y<8;++y)for(int x=-9;x<9;++x){
        const bool path=(y>=-1&&y<=1)||(x>=-1&&x<=1&&y<3);
        const bool variation=((x*7+y*11)&3)==0;
        const Rgba8 color=path?
            (variation?Rgba8{190,174,139,255}:Rgba8{207,191,156,255}):
            (variation?Rgba8{88,164,93,255}:Rgba8{101,177,99,255});
        tile(town,static_cast<float>(x),static_cast<float>(y),color);
    }
    box(town,-7.2f,3.0f,0,-3.3f,5.7f,2.15f,
        {205,194,160,255},{161,150,126,255},{116,132,137,255});
    box(town,-6.9f,2.94f,0.14f,-6.15f,3.02f,1.15f,
        {62,94,112,255},{43,73,93,255},{83,123,143,255});
    box(town,-4.9f,2.94f,0.55f,-4.1f,3.02f,1.25f,
        {99,151,164,255},{58,108,124,255},{119,174,186,255});
    roof(town,-7.45f,2.75f,-3.05f,5.95f,2.95f,
         {177,100,65,255},{153,79,55,255});
    box(town,3.3f,3.15f,0,7.2f,5.65f,2.0f,
        {196,186,154,255},{150,143,121,255},{115,130,136,255});
    box(town,4.8f,3.08f,0.05f,5.65f,3.17f,1.15f,
        {59,87,103,255},{42,65,83,255},{87,121,141,255});
    box(town,6.1f,3.08f,0.72f,6.75f,3.17f,1.25f,
        {104,155,169,255},{57,105,120,255},{123,177,190,255});
    roof(town,3.05f,2.9f,7.45f,5.9f,2.82f,
         {182,105,68,255},{154,80,55,255});
    box(town,-2.2f,4.1f,0,2.2f,4.32f,0.9f,
        {167,156,128,255},{138,129,107,255},{190,179,147,255});
    tree(town,-8.0f,6.5f,1.1f);
    tree(town,-5.8f,6.8f,0.9f);
    tree(town,5.5f,6.8f,1.0f);
    tree(town,8.0f,6.3f,1.1f);
    box(town,-1.5f,-4.0f,0,1.5f,-2.2f,0.18f,
        {125,135,131,255},{95,112,115,255},{159,166,148,255});
    quad(town,{-1.25f,-3.8f,0.2f},{1.25f,-3.8f,0.2f},
         {1.25f,-2.4f,0.2f},{-1.25f,-2.4f,0.2f},{59,145,193,255});
    scene.meshes.push_back(std::move(town));
    scene.sprites.push_back(make_debug_texture(1,{-0.1f,-0.3f,0.03f},
                                               {61,126,168,255},{72,57,46,255}));
    scene.sprites.push_back(make_debug_texture(2,{2.0f,-1.2f,0.03f},
                                               {162,78,68,255},{125,74,60,255}));
    scene.sprites.push_back(make_debug_texture(3,{-3.0f,1.2f,0.03f},
                                               {79,146,86,255},{218,216,207,255}));
    SoftwareRenderer renderer;
    Image image;
    RenderStats stats;
    std::string error;
    if(!renderer.render(scene,960,540,&image,&stats,&error)){
        std::cerr<<"Blockout render failed: "<<error<<'\n';
        return 1;
    }
    if(!SoftwareRenderer::write_ppm(image,output,&error)){
        std::cerr<<"Could not write output: "<<error<<'\n';
        return 1;
    }
    std::cout<<"Original-top-down camera blockout rendered to "<<output<<"\n"
             <<"Triangles: "<<stats.triangles_drawn<<"/"<<stats.triangles_submitted
             <<", textured sprites: "<<stats.sprites_drawn<<"/"<<stats.sprites_submitted
             <<", sprite fragments: "<<stats.sprite_fragments_drawn<<'\n';
    return 0;
}
