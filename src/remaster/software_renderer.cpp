#include "software_renderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>
namespace craftknight::remaster {
namespace {
constexpr float kPi=3.14159265358979323846f,kEpsilon=1.0e-6f;
constexpr std::uint32_t kMaxRenderDimension=4096;
constexpr std::uint64_t kMaxRenderPixels=16u*1024u*1024u;
Vec3 sub(Vec3 a,Vec3 b) noexcept{return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vec3 mul(Vec3 a,float s) noexcept{return {a.x*s,a.y*s,a.z*s};}
float dot(Vec3 a,Vec3 b) noexcept{return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec3 cross(Vec3 a,Vec3 b) noexcept{return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float length(Vec3 v) noexcept{return std::sqrt(dot(v,v));}
bool finite(Vec3 v) noexcept{return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
Vec3 normalize(Vec3 v) noexcept{const float n=length(v);return n>kEpsilon?mul(v,1.0f/n):Vec3{};}
struct CameraBasis{Vec3 right,up,forward;float focal=0,pixels_per_unit=0;};
struct Projected{float x=0,y=0,depth=0,inverse_depth=0;};
bool make_basis(const Camera& c,std::uint32_t width,std::uint32_t height,CameraBasis* b,std::string* e){
    if(!finite(c.position)||!finite(c.target)||!finite(c.world_up)||!std::isfinite(c.near_plane)||c.near_plane<=0.0f){
        if(e)*e="camera contains invalid values";
        return false;
    }
    const Vec3 f=normalize(sub(c.target,c.position)),r=normalize(cross(f,c.world_up)),u=normalize(cross(r,f));
    if(length(f)<0.99f||length(r)<0.99f||length(u)<0.99f){
        if(e)*e="camera basis is degenerate";
        return false;
    }
    b->right=r;b->up=u;b->forward=f;
    if(c.projection==CameraProjection::Perspective){
        if(!std::isfinite(c.vertical_fov_degrees)||c.vertical_fov_degrees<=1.0f||c.vertical_fov_degrees>=175.0f){
            if(e)*e="perspective camera field of view is invalid";
            return false;
        }
        b->focal=0.5f*static_cast<float>(height)/std::tan(c.vertical_fov_degrees*kPi/360.0f);
    }else{
        if(!std::isfinite(c.orthographic_height)||c.orthographic_height<=0.001f){
            if(e)*e="orthographic camera height must be positive";
            return false;
        }
        b->pixels_per_unit=static_cast<float>(height)/c.orthographic_height;
    }
    (void)width;return true;
}
bool project(const Camera& c,const CameraBasis& b,std::uint32_t w,std::uint32_t h,Vec3 p,Projected* out) noexcept{
    if(!finite(p))return false;
    const Vec3 d=sub(p,c.position);const float z=dot(d,b.forward);
    if(!std::isfinite(z)||z<=c.near_plane)return false;
    const float vx=dot(d,b.right),vy=dot(d,b.up);
    if(c.projection==CameraProjection::Perspective){
        out->x=static_cast<float>(w)*0.5f+vx*b.focal/z;
        out->y=static_cast<float>(h)*0.5f-vy*b.focal/z;
    }else{
        out->x=static_cast<float>(w)*0.5f+vx*b.pixels_per_unit;
        out->y=static_cast<float>(h)*0.5f-vy*b.pixels_per_unit;
    }
    out->depth=z;out->inverse_depth=1.0f/z;
    return std::isfinite(out->x)&&std::isfinite(out->y);
}
std::uint8_t channel(float v) noexcept{return static_cast<std::uint8_t>(std::clamp(std::lround(v),0l,255l));}
Rgba8 shade(Rgba8 a,Vec3 n,const DirectionalLight& l) noexcept{
    const float d=std::max(0.0f,dot(normalize(n),normalize(l.direction)));
    const float k=std::clamp(l.ambient+l.diffuse*d,0.0f,1.8f);
    return {channel(a.r*k),channel(a.g*k),channel(a.b*k),a.a};
}
float edge(float ax,float ay,float bx,float by,float px,float py) noexcept{return (px-ax)*(by-ay)-(py-ay)*(bx-ax);}
void blend_pixel(Rgba8* d,Rgba8 s) noexcept{
    if(s.a==255){*d=s;return;}if(s.a==0)return;
    const float a=static_cast<float>(s.a)/255.0f,ia=1-a;
    d->r=channel(s.r*a+d->r*ia);d->g=channel(s.g*a+d->g*ia);d->b=channel(s.b*a+d->b*ia);d->a=255;
}
bool valid_sprite(const PixelSprite& s) noexcept{
    if(!s.id||!s.width||!s.height||!s.pixel_scale||s.pixel_scale>16||!finite(s.foot_position))return false;
    const std::uint64_t n=static_cast<std::uint64_t>(s.width)*s.height;
    return n==s.pixels.size()&&n<=1024u*1024u;
}
bool draw_triangle(const Camera& c,const CameraBasis& basis,std::uint32_t w,std::uint32_t h,
 const Vertex& va,const Vertex& vb,const Vertex& vc,Rgba8 color,Image* im,std::vector<float>* zbuf){
    Projected a,b,d;
    if(!project(c,basis,w,h,va.position,&a)||!project(c,basis,w,h,vb.position,&b)||!project(c,basis,w,h,vc.position,&d))return false;
    const float area=edge(a.x,a.y,b.x,b.y,d.x,d.y);if(std::abs(area)<kEpsilon)return false;
    const float minxf=std::min({a.x,b.x,d.x}),maxxf=std::max({a.x,b.x,d.x});
    const float minyf=std::min({a.y,b.y,d.y}),maxyf=std::max({a.y,b.y,d.y});
    if(maxxf<0||maxyf<0||minxf>=w||minyf>=h)return false;
    const int x0=std::max(0,static_cast<int>(std::floor(minxf)));
    const int x1=std::min(static_cast<int>(w)-1,static_cast<int>(std::ceil(maxxf)));
    const int y0=std::max(0,static_cast<int>(std::floor(minyf)));
    const int y1=std::min(static_cast<int>(h)-1,static_cast<int>(std::ceil(maxyf)));
    const float sign=area>0?1.0f:-1.0f,absarea=std::abs(area);bool drawn=false;
    for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
        const float px=x+0.5f,py=y+0.5f;
        const float wa=edge(b.x,b.y,d.x,d.y,px,py)*sign;
        const float wb=edge(d.x,d.y,a.x,a.y,px,py)*sign;
        const float wc=edge(a.x,a.y,b.x,b.y,px,py)*sign;
        if(wa<-kEpsilon||wb<-kEpsilon||wc<-kEpsilon)continue;
        float z=0.0f;
        if(c.projection==CameraProjection::Perspective){
            const float iz=(wa*a.inverse_depth+wb*b.inverse_depth+wc*d.inverse_depth)/absarea;
            if(iz<=kEpsilon)continue;
            z=1.0f/iz;
        }else z=(wa*a.depth+wb*b.depth+wc*d.depth)/absarea;
        const std::size_t i=static_cast<std::size_t>(y)*w+static_cast<std::size_t>(x);
        if(z>=(*zbuf)[i]-1.0e-7f)continue;
        (*zbuf)[i]=z;im->pixels[i]=color;drawn=true;
    }return drawn;
}
}
const Rgba8* Image::pixel(std::uint32_t x,std::uint32_t y)const noexcept{
    if(x>=width||y>=height||pixels.size()!=static_cast<std::size_t>(width)*height)return nullptr;
    return &pixels[static_cast<std::size_t>(y)*width+x];
}
Rgba8* Image::pixel(std::uint32_t x,std::uint32_t y)noexcept{
    if(x>=width||y>=height||pixels.size()!=static_cast<std::size_t>(width)*height)return nullptr;
    return &pixels[static_cast<std::size_t>(y)*width+x];
}
bool SoftwareRenderer::render(const Scene& s,std::uint32_t w,std::uint32_t h,Image* out,RenderStats* stats,std::string* error)const{
    if(!out){if(error)*error="output image pointer is null";return false;}
    if(!w||!h||w>kMaxRenderDimension||h>kMaxRenderDimension||static_cast<std::uint64_t>(w)*h>kMaxRenderPixels){
        if(error)*error="render dimensions exceed the supported limit";return false;}
    CameraBasis basis;if(!make_basis(s.camera,w,h,&basis,error))return false;
    if(!finite(s.light.direction)||!std::isfinite(s.light.ambient)||!std::isfinite(s.light.diffuse)||s.light.ambient<0||s.light.diffuse<0){
        if(error)*error="directional light contains invalid values";return false;}
    Image frame;frame.width=w;frame.height=h;frame.pixels.assign(static_cast<std::size_t>(w)*h,s.clear_color);
    std::vector<float> zbuf(frame.pixels.size(),std::numeric_limits<float>::infinity());RenderStats local;
    for(const Mesh& mesh:s.meshes)for(const Triangle& t:mesh.triangles){
        ++local.triangles_submitted;
        if(t.a>=mesh.vertices.size()||t.b>=mesh.vertices.size()||t.c>=mesh.vertices.size()){
            if(error)*error="mesh triangle references a missing vertex";return false;}
        const Vec3 a=mesh.vertices[t.a].position,b=mesh.vertices[t.b].position,c=mesh.vertices[t.c].position;
        const Vec3 n=cross(sub(b,a),sub(c,a));if(!finite(n)||length(n)<kEpsilon)continue;
        if(draw_triangle(s.camera,basis,w,h,mesh.vertices[t.a],mesh.vertices[t.b],mesh.vertices[t.c],
                         shade(t.albedo,n,s.light),&frame,&zbuf))++local.triangles_drawn;
    }
    // Sprite texels stay in square integer blocks and depth-test against geometry.
    for(const PixelSprite& sp:s.sprites){
        ++local.sprites_submitted;if(!valid_sprite(sp)){if(error)*error="sprite metadata or pixel buffer is invalid";return false;}
        Projected foot;if(!project(s.camera,basis,w,h,sp.foot_position,&foot))continue;
        const int scale=sp.pixel_scale,dw=static_cast<int>(sp.width)*scale,dh=static_cast<int>(sp.height)*scale;
        const int left=static_cast<int>(std::lround(foot.x))-dw/2,top=static_cast<int>(std::lround(foot.y))-dh;
        const int xl=std::max(0,left),yt=std::max(0,top),xr=std::min(static_cast<int>(w),left+dw),yb=std::min(static_cast<int>(h),top+dh);
        bool visible=false;
        for(int y=yt;y<yb;++y){const int sy=(y-top)/scale;
            for(int x=xl;x<xr;++x){const int sx=(x-left)/scale;
                const Rgba8 src=sp.pixels[static_cast<std::size_t>(sy)*sp.width+static_cast<std::size_t>(sx)];
                if(!src.a)continue;const std::size_t i=static_cast<std::size_t>(y)*w+static_cast<std::size_t>(x);
                if(foot.depth>=zbuf[i]-1.0e-7f)continue;
                blend_pixel(&frame.pixels[i],src);zbuf[i]=foot.depth;visible=true;++local.sprite_texels_drawn;
            }}
        if(visible)++local.sprites_drawn;
    }
    *out=std::move(frame);if(stats)*stats=local;if(error)error->clear();return true;
}
bool SoftwareRenderer::write_ppm(const Image& im,const std::string& path,std::string* error){
    if(!im.width||!im.height||im.pixels.size()!=static_cast<std::size_t>(im.width)*im.height){
        if(error)*error="image buffer is invalid";return false;}
    std::FILE* f=std::fopen(path.c_str(),"wb");if(!f){if(error)*error="could not open output file";return false;}
    bool ok=std::fprintf(f,"P6\n%u %u\n255\n",im.width,im.height)>0;
    for(const Rgba8& p:im.pixels){const unsigned char rgb[3]={p.r,p.g,p.b};if(std::fwrite(rgb,1,3,f)!=3){ok=false;break;}}
    if(std::fclose(f)!=0)ok=false;if(!ok&&error)*error="failed while writing PPM output";return ok;
}
}  // namespace craftknight::remaster
