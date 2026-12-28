#include "software_renderer.h"
#include <cstdlib>
#include <iostream>
using namespace craftknight::remaster;
namespace {
int failures=0;
void check(bool ok,const char* name){if(!ok){std::cerr<<"FAIL: "<<name<<'\n';++failures;}}
PixelSprite sprite4(){PixelSprite s;s.id=1;s.width=2;s.height=2;s.pixel_scale=3;s.foot_position={0,1,0};
s.pixels={{255,0,0,255},{0,255,0,255},{0,0,255,255},{255,255,255,255}};return s;}
std::size_t count(const Image& im,Rgba8 c){std::size_t n=0;for(const auto&p:im.pixels)if(p.r==c.r&&p.g==c.g&&p.b==c.b&&p.a==c.a)++n;return n;}
Mesh wall(){Mesh m;m.vertices={{{-5,0,0}},{{5,0,0}},{{5,0,4}},{{-5,0,4}}};
m.triangles={{0,1,2,{160,160,160,255}},{0,2,3,{160,160,160,255}}};return m;}
}
int main(){SoftwareRenderer r;Image im;RenderStats st;std::string err;Scene s;s.sprites.push_back(sprite4());
check(r.render(s,320,240,&im,&st,&err),"renders sprite-only scene");
check(st.sprites_submitted==1&&st.sprites_drawn==1,"sprite visible");
check(count(im,{255,0,0,255})==9,"red texel expands to 3x3");
check(count(im,{0,255,0,255})==9,"green texel expands to 3x3");
check(count(im,{0,0,255,255})==9&&count(im,{255,255,255,255})==9,"texel colors stay exact");
Scene o;o.sprites.push_back(sprite4());o.meshes.push_back(wall());
check(r.render(o,320,240,&im,&st,&err),"renders wall and sprite");
check(st.sprites_drawn==0,"near wall occludes rear sprite");
Scene bad;Mesh m;m.vertices={{{0,0,0}}};m.triangles={{0,2,0,{255,0,0,255}}};bad.meshes.push_back(m);
check(!r.render(bad,320,240,&im,&st,&err),"rejects invalid mesh index");
check(!err.empty(),"reports invalid mesh");
Scene cam;cam.camera.target=cam.camera.position;
check(!r.render(cam,320,240,&im,&st,&err),"rejects degenerate camera");
check(!r.render(s,0,240,&im,&st,&err),"rejects zero-size target");
check(!r.render(s,4097,240,&im,&st,&err),"rejects oversized target");
if(failures){std::cerr<<failures<<" renderer tests failed\n";return EXIT_FAILURE;}
std::cout<<"All software renderer tests passed\n";return EXIT_SUCCESS;}
