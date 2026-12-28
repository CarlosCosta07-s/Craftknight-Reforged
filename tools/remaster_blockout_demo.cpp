#include "software_renderer.h"
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
using namespace craftknight::remaster;
namespace {
void quad(Mesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Rgba8 color){
    const auto n=static_cast<std::uint32_t>(m.vertices.size());
    m.vertices.push_back({a});m.vertices.push_back({b});m.vertices.push_back({c});m.vertices.push_back({d});
    m.triangles.push_back({n,n+1,n+2,color});m.triangles.push_back({n,n+2,n+3,color});
}
void box(Mesh& m,float x0,float y0,float z0,float x1,float y1,float z1,Rgba8 front,Rgba8 side,Rgba8 roof){
    quad(m,{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},{x0,y0,z1},front);
    quad(m,{x1,y0,z0},{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},side);
    quad(m,{x0,y1,z0},{x1,y1,z0},{x1,y1,z1},{x0,y1,z1},side);
    quad(m,{x0,y0,z0},{x0,y1,z0},{x0,y1,z1},{x0,y0,z1},front);
    quad(m,{x0,y0,z1},{x1,y0,z1},{x1,y1,z1},{x0,y1,z1},roof);
}
PixelSprite placeholder(std::uint32_t id,Vec3 foot,Rgba8 tunic){
    // Temporary debug sprite; not a game character or extracted art.
    constexpr std::uint16_t w=8,h=12;PixelSprite s;
    s.id=id;s.width=w;s.height=h;s.pixel_scale=3;s.foot_position=foot;
    s.pixels.resize(w*h,{0,0,0,0});
    const Rgba8 outline{30,32,39,255},skin{238,183,133,255},hair{73,53,43,255},boots{62,48,42,255};
    auto set=[&](int x,int y,Rgba8 c){s.pixels[static_cast<std::size_t>(y)*w+x]=c;};
    for(int y=1;y<=4;++y)for(int x=2;x<=5;++x)set(x,y,outline);
    for(int y=2;y<=3;++y)for(int x=3;x<=4;++x)set(x,y,skin);
    for(int x=2;x<=5;++x)set(x,1,hair);
    for(int y=5;y<=8;++y)for(int x=1;x<=6;++x)set(x,y,outline);
    for(int y=5;y<=7;++y)for(int x=2;x<=5;++x)set(x,y,tunic);
    set(3,8,boots);set(4,8,boots);for(int x=2;x<=5;++x)set(x,9,boots);
    return s;
}
}
int main(int argc,char** argv){
    const std::string output=argc>1?argv[1]:"remaster-blockout.ppm";
    Scene scene;scene.camera.position={0,-9.5f,7.2f};scene.camera.target={0,0.7f,0.8f};
    scene.camera.vertical_fov_degrees=42.0f;scene.light.direction={-0.45f,-0.65f,1.0f};
    scene.light.ambient=0.42f;scene.light.diffuse=0.72f;scene.clear_color={30,43,56,255};
    Mesh town;
    quad(town,{-6,-4,0},{6,-4,0},{6,7,0},{-6,7,0},{150,133,103,255});
    quad(town,{-1.5f,-4,0.012f},{1.5f,-4,0.012f},{1.5f,7,0.012f},{-1.5f,7,0.012f},{177,158,125,255});
    box(town,-3.6f,2,0,-0.3f,4,2.7f,{125,93,72,255},{102,77,64,255},{179,98,53,255});
    box(town,0.5f,2.5f,0,3.4f,4.4f,2.2f,{91,104,90,255},{73,86,77,255},{69,139,88,255});
    quad(town,{-2.5f,1.985f,0},{-1.5f,1.985f,0},{-1.5f,1.985f,1.7f},{-2.5f,1.985f,1.7f},{53,78,100,255});
    quad(town,{1.2f,2.48f,0},{2.1f,2.48f,0},{2.1f,2.48f,1.4f},{1.2f,2.48f,1.4f},{44,74,104,255});
    box(town,-4,1,0,-3.3f,1.6f,0.32f,{105,105,100,255},{90,91,86,255},{82,139,73,255});
    box(town,3.5f,1.2f,0,4.1f,1.8f,0.3f,{105,105,100,255},{90,91,86,255},{86,146,75,255});
    box(town,4.4f,-0.7f,0,4.52f,-0.58f,2.2f,{53,68,86,255},{43,57,73,255},{53,68,86,255});
    box(town,4.22f,-0.82f,2.1f,4.72f,-0.46f,2.45f,{204,188,139,255},{177,156,109,255},{231,218,174,255});
    scene.meshes.push_back(std::move(town));
    scene.sprites.push_back(placeholder(1,{-0.2f,-1.1f,0.02f},{58,109,157,255}));
    scene.sprites.push_back(placeholder(2,{1.0f,0.3f,0.02f},{157,78,62,255}));
    SoftwareRenderer renderer;Image image;RenderStats stats;std::string error;
    if(!renderer.render(scene,960,540,&image,&stats,&error)){std::cerr<<"Blockout render failed: "<<error<<'\n';return 1;}
    if(!SoftwareRenderer::write_ppm(image,output,&error)){std::cerr<<"Could not write preview: "<<error<<'\n';return 1;}
    std::cout<<"Experimental blockout rendered to "<<output<<"\n"
             <<"Triangles: "<<stats.triangles_drawn<<"/"<<stats.triangles_submitted
             <<", sprites: "<<stats.sprites_drawn<<"/"<<stats.sprites_submitted
             <<", visible sprite pixels: "<<stats.sprite_texels_drawn<<'\n';
    return 0;
}
