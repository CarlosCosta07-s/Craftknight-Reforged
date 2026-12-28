#include "software_renderer.h"
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
using namespace craftknight::remaster;
namespace {
void quad(Mesh& m,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Rgba8 color){const auto n=static_cast<std::uint32_t>(m.vertices.size());m.vertices.push_back({a});m.vertices.push_back({b});m.vertices.push_back({c});m.vertices.push_back({d});m.triangles.push_back({n,n+1,n+2,color});m.triangles.push_back({n,n+2,n+3,color});}
void box(Mesh& m,float x0,float y0,float z0,float x1,float y1,float z1,Rgba8 front,Rgba8 side,Rgba8 top){
quad(m,{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},{x0,y0,z1},front);quad(m,{x1,y0,z0},{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},side);
quad(m,{x0,y1,z0},{x1,y1,z0},{x1,y1,z1},{x0,y1,z1},side);quad(m,{x0,y0,z0},{x0,y1,z0},{x0,y1,z1},{x0,y0,z1},front);
quad(m,{x0,y0,z1},{x1,y0,z1},{x1,y1,z1},{x0,y1,z1},top);}
void tile(Mesh& m,float x,float y,Rgba8 color){quad(m,{x,y,0},{x+1,y,0},{x+1,y+1,0},{x,y+1,0},color);}
void roof(Mesh& m,float x0,float y0,float x1,float y1,float z,Rgba8 a,Rgba8 b){float mid=(y0+y1)*.5f;
quad(m,{x0,y0,z-.5f},{x1,y0,z-.5f},{x1,mid,z},{x0,mid,z},a);quad(m,{x0,mid,z},{x1,mid,z},{x1,y1,z-.5f},{x0,y1,z-.5f},b);
box(m,x0-.12f,y0-.1f,z-.58f,x1+.12f,y0+.04f,z-.4f,{139,71,49,255},{111,56,42,255},{174,91,59,255});}
void tree(Mesh& m,float x,float y,float s){
box(m,x-s*.12f,y-s*.12f,0,x+s*.12f,y+s*.12f,s*.8f,{101,71,48,255},{82,59,43,255},{119,84,50,255});
box(m,x-s*.48f,y-s*.42f,s*.55f,x+s*.48f,y+s*.42f,s*1.45f,{54,135,75,255},{39,112,63,255},{89,169,83,255});
box(m,x-s*.32f,y-s*.3f,s*1.35f,x+s*.32f,y+s*.3f,s*1.78f,{72,158,82,255},{48,128,71,255},{105,184,93,255});}
PixelSprite character(std::uint32_t id,Vec3 foot,Rgba8 tunic,Rgba8 hair){
constexpr std::uint16_t w=12,h=16;PixelSprite s;s.id=id;s.width=w;s.height=h;s.pixel_scale=3;s.foot_position=foot;s.pixels.resize(w*h,{0,0,0,0});
const Rgba8 line{32,36,43,255},skin{238,184,139,255},boots{64,49,43,255};auto set=[&](int x,int y,Rgba8 v){s.pixels[static_cast<std::size_t>(y)*w+x]=v;};
for(int y=1;y<=6;++y)for(int x=3;x<=8;++x)set(x,y,line);for(int y=2;y<=5;++y)for(int x=4;x<=7;++x)set(x,y,skin);
for(int x=3;x<=8;++x)set(x,1,hair);for(int x=3;x<=4;++x)set(x,2,hair);for(int x=7;x<=8;++x)set(x,2,hair);set(5,4,line);set(7,4,line);
for(int y=7;y<=12;++y)for(int x=2;x<=9;++x)set(x,y,line);for(int y=7;y<=11;++y)for(int x=3;x<=8;++x)set(x,y,tunic);
for(int y=12;y<=14;++y){set(3,y,boots);set(4,y,boots);set(7,y,boots);set(8,y,boots);}return s;}
}
int main(int argc,char** argv){const std::string output=argc>1?argv[1]:"remaster-blockout.ppm";Scene scene;
scene.camera.projection=CameraProjection::Orthographic;scene.camera.position={-6.5f,-13.5f,15.5f};scene.camera.target={0,1.2f,0};scene.camera.orthographic_height=14.0f;
scene.light.direction={-.45f,-.55f,1};scene.light.ambient=.48f;scene.light.diffuse=.62f;scene.clear_color={117,169,191,255};Mesh town;
for(int y=-5;y<8;++y)for(int x=-9;x<9;++x){const bool path=(y>=-1&&y<=1)||(x>=-1&&x<=1&&y<3);const bool variation=((x*7+y*11)&3)==0;
tile(town,float(x),float(y),path?(variation?Rgba8{190,174,139,255}:Rgba8{207,191,156,255}):(variation?Rgba8{88,164,93,255}:Rgba8{101,177,99,255}));}
box(town,-7.2f,3,0,-3.3f,5.7f,2.15f,{205,194,160,255},{161,150,126,255},{116,132,137,255});
box(town,-6.9f,2.94f,.14f,-6.15f,3.02f,1.15f,{62,94,112,255},{43,73,93,255},{83,123,143,255});
box(town,-4.9f,2.94f,.55f,-4.1f,3.02f,1.25f,{99,151,164,255},{58,108,124,255},{119,174,186,255});
roof(town,-7.45f,2.75f,-3.05f,5.95f,2.95f,{177,100,65,255},{153,79,55,255});
box(town,3.3f,3.15f,0,7.2f,5.65f,2,{196,186,154,255},{150,143,121,255},{115,130,136,255});
box(town,4.8f,3.08f,.05f,5.65f,3.17f,1.15f,{59,87,103,255},{42,65,83,255},{87,121,141,255});
box(town,6.1f,3.08f,.72f,6.75f,3.17f,1.25f,{104,155,169,255},{57,105,120,255},{123,177,190,255});
roof(town,3.05f,2.9f,7.45f,5.9f,2.82f,{182,105,68,255},{154,80,55,255});
box(town,-2.2f,4.1f,0,2.2f,4.32f,.9f,{167,156,128,255},{138,129,107,255},{190,179,147,255});
box(town,-2,3.94f,.2f,-1.45f,4,.92f,{63,92,111,255},{44,69,84,255},{87,126,143,255});box(town,1.2f,3.94f,.2f,1.75f,4,.92f,{63,92,111,255},{44,69,84,255},{87,126,143,255});
tree(town,-8,6.5f,1.1f);tree(town,-5.8f,6.8f,.9f);tree(town,5.5f,6.8f,1);tree(town,8,6.3f,1.1f);
box(town,-1.5f,-4,0,1.5f,-2.2f,.18f,{125,135,131,255},{95,112,115,255},{159,166,148,255});
quad(town,{-1.25f,-3.8f,.2f},{1.25f,-3.8f,.2f},{1.25f,-2.4f,.2f},{-1.25f,-2.4f,.2f},{59,145,193,255});
scene.meshes.push_back(std::move(town));scene.sprites.push_back(character(1,{-.1f,-.3f,.02f},{61,126,168,255},{72,57,46,255}));
scene.sprites.push_back(character(2,{2,-1.2f,.02f},{162,78,68,255},{125,74,60,255}));scene.sprites.push_back(character(3,{-3,1.2f,.02f},{79,146,86,255},{218,216,207,255}));
SoftwareRenderer r;Image im;RenderStats stats;std::string error;if(!r.render(scene,960,540,&im,&stats,&error)){std::cerr<<error<<'\n';return 1;}
if(!SoftwareRenderer::write_ppm(im,output,&error)){std::cerr<<error<<'\n';return 1;}
std::cout<<"Orthographic 3/4 blockout: "<<stats.triangles_drawn<<"/"<<stats.triangles_submitted<<" triangles, "<<stats.sprites_drawn<<" sprites\n";return 0;}
