#include "software_renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>

namespace craftknight::remaster {
namespace {
constexpr float kPi=3.14159265358979323846f;
constexpr float kEpsilon=1.0e-6f;
constexpr std::uint32_t kMaxRenderDimension=4096;
constexpr std::uint64_t kMaxRenderPixels=16u*1024u*1024u;

Vec3 add(Vec3 a,Vec3 b) noexcept{return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec3 sub(Vec3 a,Vec3 b) noexcept{return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vec3 mul(Vec3 a,float s) noexcept{return {a.x*s,a.y*s,a.z*s};}
float dot(Vec3 a,Vec3 b) noexcept{return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec3 cross(Vec3 a,Vec3 b) noexcept{return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float length(Vec3 v) noexcept{return std::sqrt(dot(v,v));}
bool finite(Vec3 v) noexcept{return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
Vec3 normalize(Vec3 v) noexcept{const float n=length(v);return n>kEpsilon?mul(v,1.0f/n):Vec3{};}
Vec3 lerp(Vec3 a,Vec3 b,float t) noexcept{return add(a,mul(sub(b,a),t));}
float lerp(float a,float b,float t) noexcept{return a+(b-a)*t;}

struct CameraBasis{Vec3 right,up,forward;float focal=0,pixels_per_unit=0;};
struct Projected{float x=0,y=0,depth=0,inverse_depth=0;};
struct Vec2{float x=0,y=0;};

bool make_basis(const Camera& c,std::uint32_t width,std::uint32_t height,
                CameraBasis* b,std::string* error){
    if(!finite(c.position)||!finite(c.target)||!finite(c.world_up)||
       !std::isfinite(c.near_plane)||c.near_plane<=0.0f){
        if(error)*error="camera contains invalid values";
        return false;
    }
    const Vec3 forward=normalize(sub(c.target,c.position));
    const Vec3 right=normalize(cross(forward,c.world_up));
    const Vec3 up=normalize(cross(right,forward));
    if(length(forward)<0.99f||length(right)<0.99f||length(up)<0.99f){
        if(error)*error="camera basis is degenerate";
        return false;
    }
    b->right=right;b->up=up;b->forward=forward;
    if(c.projection==CameraProjection::Perspective){
        if(!std::isfinite(c.vertical_fov_degrees)||
           c.vertical_fov_degrees<=1.0f||c.vertical_fov_degrees>=175.0f){
            if(error)*error="perspective camera field of view is invalid";
            return false;
        }
        b->focal=0.5f*static_cast<float>(height)/
                 std::tan(c.vertical_fov_degrees*kPi/360.0f);
    }else{
        if(!std::isfinite(c.orthographic_height)||c.orthographic_height<=0.001f){
            if(error)*error="orthographic camera height must be positive";
            return false;
        }
        b->pixels_per_unit=static_cast<float>(height)/c.orthographic_height;
    }
    (void)width;
    return true;
}

bool project(const Camera& c,const CameraBasis& b,std::uint32_t width,
             std::uint32_t height,Vec3 world,Projected* out) noexcept{
    if(!finite(world))return false;
    const Vec3 relative=sub(world,c.position);
    const float depth=dot(relative,b.forward);
    if(!std::isfinite(depth)||depth<=c.near_plane)return false;
    const float view_x=dot(relative,b.right);
    const float view_y=dot(relative,b.up);
    if(c.projection==CameraProjection::Perspective){
        out->x=static_cast<float>(width)*0.5f+view_x*b.focal/depth;
        out->y=static_cast<float>(height)*0.5f-view_y*b.focal/depth;
    }else{
        out->x=static_cast<float>(width)*0.5f+view_x*b.pixels_per_unit;
        out->y=static_cast<float>(height)*0.5f-view_y*b.pixels_per_unit;
    }
    out->depth=depth;
    out->inverse_depth=1.0f/depth;
    return std::isfinite(out->x)&&std::isfinite(out->y);
}

std::uint8_t channel(float value) noexcept{
    return static_cast<std::uint8_t>(std::clamp(std::lround(value),0l,255l));
}
float edge(float ax,float ay,float bx,float by,float px,float py) noexcept{
    return (px-ax)*(by-ay)-(py-ay)*(bx-ax);
}
void blend_pixel(Rgba8* destination,Rgba8 source) noexcept{
    if(source.a==255){*destination=source;return;}
    if(source.a==0)return;
    const float alpha=static_cast<float>(source.a)/255.0f;
    const float inverse=1.0f-alpha;
    destination->r=channel(source.r*alpha+destination->r*inverse);
    destination->g=channel(source.g*alpha+destination->g*inverse);
    destination->b=channel(source.b*alpha+destination->b*inverse);
    destination->a=255;
}
bool valid_texture(const SpriteTexture& texture) noexcept{
    if(texture.width==0||texture.height==0)return false;
    const std::uint64_t count=static_cast<std::uint64_t>(texture.width)*texture.height;
    return count==texture.texels.size()&&count<=1024u*1024u;
}
bool valid_sprite(const PixelSprite& sprite) noexcept{
    return sprite.id!=0&&valid_texture(sprite.texture)&&finite(sprite.foot_position)&&
           std::isfinite(sprite.world_width)&&std::isfinite(sprite.world_height)&&
           sprite.world_width>0.001f&&sprite.world_width<=128.0f&&
           sprite.world_height>0.001f&&sprite.world_height<=128.0f&&
           sprite.priority<=3&&
           (sprite.oam_index==255||sprite.oam_index<128);
}
Rgba8 sample_nearest(const SpriteTexture& texture,float u,float v) noexcept{
    // Clamp to the last texel. UV interpolation never blends neighbouring colors.
    u=std::clamp(u,0.0f,1.0f);
    v=std::clamp(v,0.0f,1.0f);
    const float sx=u*static_cast<float>(texture.width);
    const float sy=v*static_cast<float>(texture.height);
    const std::uint32_t x=std::min<std::uint32_t>(static_cast<std::uint32_t>(texture.width)-1u,static_cast<std::uint32_t>(sx));
    const std::uint32_t y=std::min<std::uint32_t>(static_cast<std::uint32_t>(texture.height)-1u,static_cast<std::uint32_t>(sy));
    return texture.texels[static_cast<std::size_t>(y)*texture.width+x];
}

bool raster_material_triangle(
    const Camera& camera,const CameraBasis& basis,
    std::uint32_t width,std::uint32_t height,
    const Vertex& vertex0,const Vertex& vertex1,const Vertex& vertex2,
    Vec3 face_normal,const SurfaceMaterial& material,
    const SurfaceLighting& lighting,
    Image* image,std::vector<float>* depth_buffer,
    std::vector<std::uint32_t>* composition_buffer,
    std::uint32_t composition_order,
    std::uint64_t* shaded_fragments,bool* drawn,std::string* error) {
    // Clip the triangle against the camera near plane before projection.
    // Dropping a whole triangle when only one vertex is behind the camera
    // creates visible holes in walls and terrain crossing the camera.
    const std::array<Vertex,3> source={vertex0,vertex1,vertex2};
    std::array<Vertex,4> clipped{};
    std::size_t clipped_count=0;
    const float clip_depth=camera.near_plane+
        std::max(1.0e-4f,camera.near_plane*1.0e-4f);
    const auto vertex_depth=[&](const Vertex& vertex) noexcept {
        return dot(sub(vertex.position,camera.position),basis.forward);
    };
    const auto interpolate_vertex=[](
        const Vertex& left,const Vertex& right,float t) noexcept {
        Vertex result;
        result.position=lerp(left.position,right.position,t);
        result.normal=lerp(left.normal,right.normal,t);
        result.tangent=lerp(left.tangent,right.tangent,t);
        result.bitangent=lerp(left.bitangent,right.bitangent,t);
        result.u=lerp(left.u,right.u,t);
        result.v=lerp(left.v,right.v,t);
        return result;
    };
    bool clipped_any=false;
    for(std::size_t i=0;i<source.size();++i) {
        const Vertex& current=source[i];
        const Vertex& previous=source[(i+source.size()-1u)%source.size()];
        const float current_depth=vertex_depth(current);
        const float previous_depth=vertex_depth(previous);
        const bool current_inside=current_depth>=clip_depth;
        const bool previous_inside=previous_depth>=clip_depth;
        if(current_inside!=previous_inside) {
            const float denominator=current_depth-previous_depth;
            if(std::abs(denominator)>kEpsilon&&clipped_count<clipped.size()) {
                const float t=std::clamp(
                    (clip_depth-previous_depth)/denominator,0.0f,1.0f);
                clipped[clipped_count++]=interpolate_vertex(previous,current,t);
            }
            clipped_any=true;
        }
        if(current_inside) {
            if(clipped_count<clipped.size())clipped[clipped_count++]=current;
        } else {
            clipped_any=true;
        }
    }
    if(clipped_count<3u)return true;
    if(clipped_any) {
        // A clipped triangle becomes a triangle or quad. Fan triangulation
        // preserves winding and interpolated UV/normal data along cut edges.
        for(std::size_t i=1;i+1u<clipped_count;++i) {
            const Vec3 clipped_normal=cross(
                sub(clipped[i].position,clipped[0].position),
                sub(clipped[i+1u].position,clipped[0].position));
            if(length(clipped_normal)<kEpsilon)continue;
            if(!raster_material_triangle(
                camera,basis,width,height,clipped[0],clipped[i],clipped[i+1u],
                clipped_normal,material,lighting,image,depth_buffer,
                composition_buffer,composition_order,shaded_fragments,
                drawn,error))return false;
        }
        return true;
    }

    Projected a,b,c;
    if(!project(camera,basis,width,height,vertex0.position,&a)||
       !project(camera,basis,width,height,vertex1.position,&b)||
       !project(camera,basis,width,height,vertex2.position,&c))return true;
    const float area=edge(a.x,a.y,b.x,b.y,c.x,c.y);
    if(std::abs(area)<kEpsilon)return true;
    const float min_xf=std::min({a.x,b.x,c.x});
    const float max_xf=std::max({a.x,b.x,c.x});
    const float min_yf=std::min({a.y,b.y,c.y});
    const float max_yf=std::max({a.y,b.y,c.y});
    if(max_xf<0.0f||max_yf<0.0f||min_xf>=static_cast<float>(width)||min_yf>=static_cast<float>(height))return true;
    const int min_x=std::max(0,static_cast<int>(std::floor(min_xf)));
    const int max_x=std::min(static_cast<int>(width)-1,static_cast<int>(std::ceil(max_xf)));
    const int min_y=std::max(0,static_cast<int>(std::floor(min_yf)));
    const int max_y=std::min(static_cast<int>(height)-1,static_cast<int>(std::ceil(max_yf)));
    const float sign=area>0.0f?1.0f:-1.0f;
    const float abs_area=std::abs(area);
    const bool perspective=camera.projection==CameraProjection::Perspective;

    const Vec3 edge1=sub(vertex1.position,vertex0.position);
    const Vec3 edge2=sub(vertex2.position,vertex0.position);
    const float du1=vertex1.u-vertex0.u,dv1=vertex1.v-vertex0.v;
    const float du2=vertex2.u-vertex0.u,dv2=vertex2.v-vertex0.v;
    const float uv_determinant=du1*dv2-dv1*du2;
    Vec3 fallback_tangent{},fallback_bitangent{};
    if(std::abs(uv_determinant)>kEpsilon){
        fallback_tangent=normalize(mul(sub(mul(edge1,dv2),mul(edge2,dv1)),
                                       1.0f/uv_determinant));
        fallback_bitangent=normalize(mul(sub(mul(edge2,du1),mul(edge1,du2)),
                                          1.0f/uv_determinant));
    }
    if(length(fallback_tangent)<0.99f||length(fallback_bitangent)<0.99f){
        const Vec3 reference=std::abs(face_normal.z)<0.9f
            ? Vec3{0.0f,0.0f,1.0f} : Vec3{0.0f,1.0f,0.0f};
        fallback_tangent=normalize(cross(reference,face_normal));
        fallback_bitangent=normalize(cross(face_normal,fallback_tangent));
    }
    const Vec3 face=normalize(face_normal);
    const Vec3 normal0=length(vertex0.normal)>kEpsilon?normalize(vertex0.normal):face;
    const Vec3 normal1=length(vertex1.normal)>kEpsilon?normalize(vertex1.normal):face;
    const Vec3 normal2=length(vertex2.normal)>kEpsilon?normalize(vertex2.normal):face;
    const Vec3 tangent0=length(vertex0.tangent)>kEpsilon?normalize(vertex0.tangent):fallback_tangent;
    const Vec3 tangent1=length(vertex1.tangent)>kEpsilon?normalize(vertex1.tangent):fallback_tangent;
    const Vec3 tangent2=length(vertex2.tangent)>kEpsilon?normalize(vertex2.tangent):fallback_tangent;
    const Vec3 bitangent0=length(vertex0.bitangent)>kEpsilon?normalize(vertex0.bitangent):fallback_bitangent;
    const Vec3 bitangent1=length(vertex1.bitangent)>kEpsilon?normalize(vertex1.bitangent):fallback_bitangent;
    const Vec3 bitangent2=length(vertex2.bitangent)>kEpsilon?normalize(vertex2.bitangent):fallback_bitangent;

    for(int y=min_y;y<=max_y;++y)for(int x=min_x;x<=max_x;++x){
        const float px=static_cast<float>(x)+0.5f;
        const float py=static_cast<float>(y)+0.5f;
        const float wa=edge(b.x,b.y,c.x,c.y,px,py)*sign;
        const float wb=edge(c.x,c.y,a.x,a.y,px,py)*sign;
        const float wc=edge(a.x,a.y,b.x,b.y,px,py)*sign;
        if(wa<-kEpsilon||wb<-kEpsilon||wc<-kEpsilon)continue;
        const float w0=wa/abs_area,w1=wb/abs_area,w2=wc/abs_area;
        float denominator=1.0f;
        float depth=0.0f;
        if(perspective){
            denominator=w0*a.inverse_depth+w1*b.inverse_depth+w2*c.inverse_depth;
            if(denominator<=kEpsilon)continue;
            depth=1.0f/denominator;
        }else{
            depth=w0*a.depth+w1*b.depth+w2*c.depth;
        }
        const std::size_t index=static_cast<std::size_t>(y)*width+static_cast<std::size_t>(x);
        const float previous_depth=(*depth_buffer)[index];
        const bool nearer=depth<previous_depth-1.0e-7f;
        const bool equal_depth=std::abs(depth-previous_depth)<=1.0e-7f;
        if(!nearer&&!(equal_depth&&
             composition_order<(*composition_buffer)[index]))continue;

        const auto interpolate_vec3=[&](Vec3 v0,Vec3 v1,Vec3 v2) noexcept {
            if(perspective){
                return mul(add(add(mul(v0,w0*a.inverse_depth),
                                   mul(v1,w1*b.inverse_depth)),
                               mul(v2,w2*c.inverse_depth)),1.0f/denominator);
            }
            return add(add(mul(v0,w0),mul(v1,w1)),mul(v2,w2));
        };
        const auto interpolate_float=[&](float v0,float v1,float v2) noexcept {
            if(perspective){
                return (v0*w0*a.inverse_depth+v1*w1*b.inverse_depth+
                        v2*w2*c.inverse_depth)/denominator;
            }
            return v0*w0+v1*w1+v2*w2;
        };
        SurfaceFragment fragment;
        fragment.world_position=interpolate_vec3(vertex0.position,vertex1.position,vertex2.position);
        fragment.geometric_normal=normalize(interpolate_vec3(normal0,normal1,normal2));
        if(length(fragment.geometric_normal)<0.99f)fragment.geometric_normal=face;
        fragment.tangent=interpolate_vec3(tangent0,tangent1,tangent2);
        fragment.bitangent=interpolate_vec3(bitangent0,bitangent1,bitangent2);
        fragment.u=interpolate_float(vertex0.u,vertex1.u,vertex2.u);
        fragment.v=interpolate_float(vertex0.v,vertex1.v,vertex2.v);
        fragment.camera_depth=depth;

        Rgba8 shaded{};
        if(!shade_surface_fragment(material,lighting,fragment,&shaded,error))return false;
        if(shaded.a==0)continue;
        blend_pixel(&image->pixels[index],shaded);
        (*depth_buffer)[index]=depth;
        (*composition_buffer)[index]=composition_order;
        *drawn=true;
        ++(*shaded_fragments);
    }
    return true;
}

bool raster_textured_triangle(const Camera& camera,const CameraBasis& basis,
                              std::uint32_t width,std::uint32_t height,
                              Vec3 p0,Vec3 p1,Vec3 p2,
                              Vec2 uv0,Vec2 uv1,Vec2 uv2,
                              const SpriteTexture& texture,
                              Image* image,std::vector<float>* depth_buffer,
                              std::vector<std::uint32_t>* composition_buffer,
                              std::uint32_t composition_order,
                              std::uint64_t* fragments,bool* visible){
    Projected a,b,c;
    if(!project(camera,basis,width,height,p0,&a)||
       !project(camera,basis,width,height,p1,&b)||
       !project(camera,basis,width,height,p2,&c))return true;
    const float area=edge(a.x,a.y,b.x,b.y,c.x,c.y);
    if(std::abs(area)<kEpsilon)return true;
    const float min_xf=std::min({a.x,b.x,c.x}),max_xf=std::max({a.x,b.x,c.x});
    const float min_yf=std::min({a.y,b.y,c.y}),max_yf=std::max({a.y,b.y,c.y});
    if(max_xf<0.0f||max_yf<0.0f||min_xf>=width||min_yf>=height)return true;
    const int min_x=std::max(0,static_cast<int>(std::floor(min_xf)));
    const int max_x=std::min(static_cast<int>(width)-1,static_cast<int>(std::ceil(max_xf)));
    const int min_y=std::max(0,static_cast<int>(std::floor(min_yf)));
    const int max_y=std::min(static_cast<int>(height)-1,static_cast<int>(std::ceil(max_yf)));
    const float sign=area>0.0f?1.0f:-1.0f;
    const float abs_area=std::abs(area);
    for(int y=min_y;y<=max_y;++y)for(int x=min_x;x<=max_x;++x){
        const float px=static_cast<float>(x)+0.5f;
        const float py=static_cast<float>(y)+0.5f;
        const float wa=edge(b.x,b.y,c.x,c.y,px,py)*sign;
        const float wb=edge(c.x,c.y,a.x,a.y,px,py)*sign;
        const float wc=edge(a.x,a.y,b.x,b.y,px,py)*sign;
        if(wa<-kEpsilon||wb<-kEpsilon||wc<-kEpsilon)continue;
        const float w0=wa/abs_area,w1=wb/abs_area,w2=wc/abs_area;
        float u=0.0f,v=0.0f,depth=0.0f;
        if(camera.projection==CameraProjection::Perspective){
            const float inverse_depth=w0*a.inverse_depth+w1*b.inverse_depth+w2*c.inverse_depth;
            if(inverse_depth<=kEpsilon)continue;
            u=(w0*uv0.x*a.inverse_depth+w1*uv1.x*b.inverse_depth+w2*uv2.x*c.inverse_depth)/inverse_depth;
            v=(w0*uv0.y*a.inverse_depth+w1*uv1.y*b.inverse_depth+w2*uv2.y*c.inverse_depth)/inverse_depth;
            depth=1.0f/inverse_depth;
        }else{
            u=w0*uv0.x+w1*uv1.x+w2*uv2.x;
            v=w0*uv0.y+w1*uv1.y+w2*uv2.y;
            depth=w0*a.depth+w1*b.depth+w2*c.depth;
        }
        const std::size_t index=static_cast<std::size_t>(y)*width+static_cast<std::size_t>(x);
        const float previous_depth=(*depth_buffer)[index];
        const bool nearer=depth<previous_depth-1.0e-7f;
        const bool equal_depth=std::abs(depth-previous_depth)<=1.0e-7f;
        if(!nearer&&!(equal_depth&&
             composition_order<(*composition_buffer)[index]))continue;
        const Rgba8 texel=sample_nearest(texture,u,v);
        if(texel.a==0)continue;
        blend_pixel(&image->pixels[index],texel);
        (*depth_buffer)[index]=depth;
        (*composition_buffer)[index]=composition_order;
        *visible=true;
        ++(*fragments);
    }
    return true;
}

}  // namespace

void configure_original_camera(Camera& camera,CameraProfile profile,
                               Vec3 target,float visible_world_height) noexcept{
    if(profile==CameraProfile::Custom)return;
    camera.target=target;
    camera.projection=CameraProjection::Orthographic;
    camera.orthographic_height=std::max(visible_world_height,0.1f);
    camera.near_plane=0.01f;
    if(profile==CameraProfile::OriginalOverworldTopDown){
        // Cardinal map alignment: screen X follows map X, screen-up follows map Y.
        // Mild elevation reveals wall depth without rotating the original map.
        camera.position=add(target,{0.0f,-9.0f,32.0f});
        camera.world_up={0.0f,1.0f,0.0f};
    }else if(profile==CameraProfile::OriginalBattleSideScroll){
        // Preserve the game's separate side-scrolling combat composition.
        camera.position=add(target,{0.0f,-32.0f,4.5f});
        camera.world_up={0.0f,0.0f,1.0f};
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

bool SoftwareRenderer::render(const Scene& scene,std::uint32_t width,std::uint32_t height,
                              Image* output,RenderStats* stats,std::string* error)const{
    if(!output){if(error)*error="output image pointer is null";return false;}
    if(width==0||height==0||width>kMaxRenderDimension||height>kMaxRenderDimension||
       static_cast<std::uint64_t>(width)*height>kMaxRenderPixels){
        if(error)*error="render dimensions exceed the supported limit";
        return false;
    }
    CameraBasis basis;
    if(!make_basis(scene.camera,width,height,&basis,error))return false;
    if(!validate_surface_lighting(scene.lighting,error))return false;
    for(const SurfaceMaterial& material:scene.materials){
        if(!validate_surface_material(material,error))return false;
    }
    Image frame;
    frame.width=width;frame.height=height;
    frame.pixels.assign(static_cast<std::size_t>(width)*height,scene.clear_color);
    std::vector<float> depth_buffer(frame.pixels.size(),std::numeric_limits<float>::infinity());
    std::vector<std::uint32_t> composition_buffer(
        frame.pixels.size(),kNoCompositionOrder);
    RenderStats local;
    for(const Mesh& mesh:scene.meshes)for(const Triangle& triangle:mesh.triangles){
        ++local.triangles_submitted;
        if(triangle.a>=mesh.vertices.size()||triangle.b>=mesh.vertices.size()||
           triangle.c>=mesh.vertices.size()){
            if(error)*error="mesh triangle references a missing vertex";
            return false;
        }
        const Vertex& v0=mesh.vertices[triangle.a];
        const Vertex& v1=mesh.vertices[triangle.b];
        const Vertex& v2=mesh.vertices[triangle.c];
        if(triangle.material_index!=kNoSurfaceMaterial&&
           triangle.material_index>=scene.materials.size()){
            if(error)*error="mesh triangle references a missing surface material";
            return false;
        }
        const Vec3 face_normal=cross(sub(v1.position,v0.position),
                                     sub(v2.position,v0.position));
        if(!finite(face_normal)||length(face_normal)<kEpsilon)continue;
        SurfaceMaterial flat_material;
        flat_material.tint=triangle.albedo;
        const SurfaceMaterial& material=triangle.material_index==kNoSurfaceMaterial
            ? flat_material : scene.materials[triangle.material_index];
        bool drawn=false;
        if(!raster_material_triangle(scene.camera,basis,width,height,v0,v1,v2,
             face_normal,material,scene.lighting,&frame,&depth_buffer,
             &composition_buffer,triangle.composition_order,
             &local.material_fragments_shaded,&drawn,error)){
            if(error&&error->empty())*error="failed to shade environment triangle";
            return false;
        }
        if(drawn)++local.triangles_drawn;
    }

    // The depth buffer is paired with a GBA composition-order buffer.
    // Camera depth wins first; at equal depth, smaller priority/order keys win:
    // OBJ before BG, then OAM index, or BG index. This mirrors hardware rules
    // without letting 2D priorities override genuine 3D wall/terrain occlusion.
    std::vector<const PixelSprite*> ordered_sprites;
    ordered_sprites.reserve(scene.sprites.size());
    for(const PixelSprite& sprite:scene.sprites)
        ordered_sprites.push_back(&sprite);
    std::stable_sort(
        ordered_sprites.begin(),ordered_sprites.end(),
        [](const PixelSprite* left,const PixelSprite* right) noexcept {
            const std::uint32_t left_order=gba_obj_composition_order(
                left->priority,left->oam_index);
            const std::uint32_t right_order=gba_obj_composition_order(
                right->priority,right->oam_index);
            if(left_order!=right_order)return left_order<right_order;
            return left->id<right->id;
        });

    // Each sprite is a textured plane in world space, anchored at its feet.
    // The plane faces the original camera; its texture is sampled nearest-only.
    for(const PixelSprite* sprite_pointer:ordered_sprites){
        const PixelSprite& sprite=*sprite_pointer;
        ++local.sprites_submitted;
        if(!valid_sprite(sprite)){
            if(error)*error="sprite texture or world-space dimensions are invalid";
            return false;
        }
        const Vec3 half_right=mul(basis.right,sprite.world_width*0.5f);
        const Vec3 full_up=mul(basis.up,sprite.world_height);
        const Vec3 bottom_left=sub(sprite.foot_position,half_right);
        const Vec3 bottom_right=add(sprite.foot_position,half_right);
        const Vec3 top_left=add(bottom_left,full_up);
        const Vec3 top_right=add(bottom_right,full_up);
        const float u0=sprite.flip_x?1.0f:0.0f;
        const float u1=sprite.flip_x?0.0f:1.0f;
        const float v0=sprite.flip_y?1.0f:0.0f;
        const float v1=sprite.flip_y?0.0f:1.0f;
        const Vec2 uv_bl{u0,v1},uv_br{u1,v1},uv_tr{u1,v0},uv_tl{u0,v0};
        bool visible=false;
        const std::uint32_t sprite_order=gba_obj_composition_order(
            sprite.priority,sprite.oam_index);
        if(!raster_textured_triangle(scene.camera,basis,width,height,
             bottom_left,bottom_right,top_right,uv_bl,uv_br,uv_tr,
             sprite.texture,&frame,&depth_buffer,&composition_buffer,sprite_order,
             &local.sprite_fragments_drawn,&visible)||
           !raster_textured_triangle(scene.camera,basis,width,height,
             bottom_left,top_right,top_left,uv_bl,uv_tr,uv_tl,
             sprite.texture,&frame,&depth_buffer,&composition_buffer,sprite_order,
             &local.sprite_fragments_drawn,&visible)){
            if(error)*error="failed to rasterize sprite texture";
            return false;
        }
        if(visible)++local.sprites_drawn;
    }
    *output=std::move(frame);
    if(stats)*stats=local;
    if(error)error->clear();
    return true;
}

bool SoftwareRenderer::write_ppm(const Image& image,const std::string& path,std::string* error){
    if(image.width==0||image.height==0||
       image.pixels.size()!=static_cast<std::size_t>(image.width)*image.height){
        if(error)*error="image buffer is invalid";
        return false;
    }
    std::FILE* file=std::fopen(path.c_str(),"wb");
    if(!file){if(error)*error="could not open output file";return false;}
    bool ok=std::fprintf(file,"P6\n%u %u\n255\n",image.width,image.height)>0;
    for(const Rgba8& pixel:image.pixels){
        const unsigned char rgb[3]={pixel.r,pixel.g,pixel.b};
        if(std::fwrite(rgb,1,3,file)!=3){ok=false;break;}
    }
    if(std::fclose(file)!=0)ok=false;
    if(!ok&&error)*error="failed while writing PPM output";
    return ok;
}

}  // namespace craftknight::remaster
