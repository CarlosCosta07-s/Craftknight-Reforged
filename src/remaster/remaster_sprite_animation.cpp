#include "remaster_sprite_animation.h"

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
constexpr std::uint16_t kMaximumTracks=128;
constexpr std::uint16_t kMaximumFramesPerTrack=120;
constexpr std::uint32_t kMaximumTotalFrames=4096;
constexpr std::uint64_t kMaximumPackBytes=64u*1024u*1024u;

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
bool finite(Vec3 value) noexcept {
    return std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z);
}
bool valid_frame(const RemasterSpriteAnimationFrame& frame) noexcept {
    if(frame.source_frame_index>=120||
       frame.duration_ms==0||frame.duration_ms>60000||
       frame.screen_x < -256||frame.screen_x > 255||
       frame.screen_y < -96||frame.screen_y > 159||
       frame.texture.width==0||frame.texture.width>64||
       frame.texture.height==0||frame.texture.height>64||
       frame.tile_number>1023||frame.priority>3)return false;
    if(frame.color_depth==4) {
        if(frame.palette_bank>15)return false;
    } else if(frame.color_depth==8) {
        if(frame.palette_bank!=255)return false;
    } else {
        return false;
    }
    const std::uint64_t pixel_count=
        static_cast<std::uint64_t>(frame.texture.width)*frame.texture.height;
    return pixel_count<=4096&&pixel_count==frame.texture.texels.size();
}
bool validate_track(const RemasterSpriteAnimationTrack& track,
                    std::uint64_t* total_duration) noexcept {
    if(track.oam_index>=128||track.segment==0||
       track.frames.size()<2||track.frames.size()>kMaximumFramesPerTrack)
        return false;
    std::uint64_t duration=0;
    std::uint16_t previous=0;
    bool first=true;
    for(const RemasterSpriteAnimationFrame& frame:track.frames) {
        if(!valid_frame(frame))return false;
        if(!first&&frame.source_frame_index!=static_cast<std::uint16_t>(previous+1u))
            return false;
        first=false;
        previous=frame.source_frame_index;
        if(duration>std::numeric_limits<std::uint64_t>::max()-frame.duration_ms)
            return false;
        duration+=frame.duration_ms;
    }
    if(duration==0)return false;
    if(total_duration)*total_duration=duration;
    return true;
}

constexpr std::size_t kMaximumActorClips=32;

bool valid_actor_clip_id(const std::string& id) noexcept {
    if(id.empty()||id.size()>64)return false;
    for(const char raw_character:id) {
        const unsigned char character=static_cast<unsigned char>(raw_character);
        const bool valid=(character>='a'&&character<='z')||
                         (character>='A'&&character<='Z')||
                         (character>='0'&&character<='9')||
                         character=='_'||character=='-'||character=='.';
        if(!valid)return false;
    }
    return true;
}

bool validate_actor_definition(
    const RemasterSpriteAnimationCatalog& catalog,
    const RemasterSpriteAnimationActorDefinition& definition,
    std::set<std::uint32_t>* sprite_ids,
    const RemasterSpriteAnimationTrack** reference_track_output,
    std::string* error) {
    if(catalog.source_rom_sha1!="cbc4382b1fff2e1b2d3112ae8fbf290aec662121"||
       definition.actor_id==0||definition.parts.empty()||
       definition.parts.size()>128) {
        set_error(error,"animated actor identity or part list is invalid");
        return false;
    }

    std::set<std::size_t> seen_track_indices;
    std::set<std::uint32_t> seen_sprite_ids;
    std::set<std::uint8_t> seen_oam_indices;
    const RemasterSpriteAnimationTrack* reference_track=nullptr;
    std::uint64_t shared_duration=0;
    for(const RemasterSpriteAnimationActorPart& part:definition.parts) {
        if(part.track_index>=catalog.tracks.size()||part.sprite_id==0||
           !seen_track_indices.insert(part.track_index).second||
           !seen_sprite_ids.insert(part.sprite_id).second) {
            set_error(error,"animated actor contains an invalid or duplicate track/sprite binding");
            return false;
        }
        const RemasterSpriteAnimationTrack& track=catalog.tracks[part.track_index];
        std::uint64_t track_duration=0;
        if(!validate_track(track,&track_duration)||
           !seen_oam_indices.insert(track.oam_index).second) {
            set_error(error,"animated actor references an invalid or duplicate OAM slot");
            return false;
        }
        if(reference_track==nullptr) {
            reference_track=&track;
            shared_duration=track_duration;
            continue;
        }
        if(track_duration!=shared_duration||
           track.frames.size()!=reference_track->frames.size()) {
            set_error(error,"animated actor parts do not share the same source timeline");
            return false;
        }
        for(std::size_t frame_index=0;frame_index<track.frames.size();++frame_index) {
            if(track.frames[frame_index].source_frame_index!=
                   reference_track->frames[frame_index].source_frame_index||
               track.frames[frame_index].duration_ms!=
                   reference_track->frames[frame_index].duration_ms) {
                set_error(error,"animated actor parts have mismatched source frames or durations");
                return false;
            }
        }
    }
    if(reference_track==nullptr) {
        set_error(error,"animated actor has no valid reference track");
        return false;
    }
    if(sprite_ids)*sprite_ids=std::move(seen_sprite_ids);
    if(reference_track_output)*reference_track_output=reference_track;
    return true;
}

bool validate_actor_clip_library(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint32_t actor_id,
    std::string* error) {
    if(actor_id==0||clips.empty()||clips.size()>kMaximumActorClips) {
        set_error(error,"actor clip library identity or clip count is invalid");
        return false;
    }
    std::set<std::string> seen_clip_ids;
    std::set<std::uint32_t> stable_sprite_ids;
    bool first_clip=true;
    for(const RemasterSpriteAnimationActorClip& clip:clips) {
        if(!valid_actor_clip_id(clip.id)||!clip.catalog||
           clip.actor.actor_id!=actor_id||
           !seen_clip_ids.insert(clip.id).second) {
            set_error(error,"actor clip library contains an invalid or duplicate clip binding");
            return false;
        }
        std::set<std::uint32_t> clip_sprite_ids;
        if(!validate_actor_definition(
               *clip.catalog,clip.actor,&clip_sprite_ids,nullptr,error))return false;
        if(first_clip) {
            stable_sprite_ids=std::move(clip_sprite_ids);
            first_clip=false;
        } else if(clip_sprite_ids!=stable_sprite_ids) {
            set_error(error,"actor clips must preserve the same stable sprite IDs");
            return false;
        }
    }
    return true;
}

}  // namespace

bool load_remaster_sprite_animation_catalog(
    const std::string& path,
    RemasterSpriteAnimationCatalog* output,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"sprite animation catalog output pointer is null");
        return false;
    }
    std::ifstream input(path,std::ios::binary);
    if(!input) {
        set_error(error,"could not open sprite animation catalog");
        return false;
    }
    input.seekg(0,std::ios::end);
    const std::streamoff file_size=input.tellg();
    if(file_size<32||static_cast<std::uint64_t>(file_size)>kMaximumPackBytes) {
        set_error(error,"sprite animation catalog size is invalid");
        return false;
    }
    input.seekg(0,std::ios::beg);

    char magic[8]{};
    std::uint16_t version=0,track_count=0;
    if(!read_exact(input,magic,sizeof(magic))||
       std::memcmp(magic,kRemasterSpriteAnimationMagic,sizeof(magic))!=0||
       !read_u16(input,&version)||!read_u16(input,&track_count)) {
        set_error(error,"sprite animation catalog header is invalid");
        return false;
    }
    if(version!=kRemasterSpriteAnimationVersion||track_count==0||
       track_count>kMaximumTracks) {
        set_error(error,"sprite animation catalog version or track count is unsupported");
        return false;
    }

    std::array<std::uint8_t,20> rom_sha1{};
    char digest[20]{};
    if(!read_exact(input,digest,sizeof(digest))) {
        set_error(error,"sprite animation catalog ROM identity is truncated");
        return false;
    }
    for(std::size_t index=0;index<rom_sha1.size();++index) {
        rom_sha1[index]=static_cast<std::uint8_t>(
            static_cast<unsigned char>(digest[index]));
    }
    if(rom_sha1!=kExpectedRomSha1) {
        set_error(error,"sprite animation catalog belongs to a different ROM");
        return false;
    }

    RemasterSpriteAnimationCatalog parsed;
    parsed.source_rom_sha1="cbc4382b1fff2e1b2d3112ae8fbf290aec662121";
    parsed.tracks.reserve(track_count);
    std::set<std::pair<std::uint8_t,std::uint8_t>> seen_tracks;
    std::uint32_t total_frames=0;

    for(std::uint16_t track_index=0;track_index<track_count;++track_index) {
        std::uint8_t oam_index=0,segment=0;
        std::uint16_t frame_count=0;
        if(!read_u8(input,&oam_index)||!read_u8(input,&segment)||
           !read_u16(input,&frame_count)) {
            set_error(error,"sprite animation track header is truncated");
            return false;
        }
        if(oam_index>=128||segment==0||frame_count<2||
           frame_count>kMaximumFramesPerTrack||
           !seen_tracks.insert({oam_index,segment}).second||
           total_frames>kMaximumTotalFrames-frame_count) {
            set_error(error,"sprite animation track metadata is invalid or duplicated");
            return false;
        }
        total_frames+=frame_count;
        RemasterSpriteAnimationTrack track;
        track.oam_index=oam_index;
        track.segment=segment;
        track.frames.reserve(frame_count);

        for(std::uint16_t frame_index=0;frame_index<frame_count;++frame_index) {
            RemasterSpriteAnimationFrame frame;
            std::uint8_t flags=0;
            std::uint32_t pixel_bytes=0;
            if(!read_u16(input,&frame.source_frame_index)||
               !read_u32(input,&frame.duration_ms)||
               !read_i16(input,&frame.screen_x)||
               !read_i16(input,&frame.screen_y)||
               !read_u16(input,&frame.texture.width)||
               !read_u16(input,&frame.texture.height)||
               !read_u16(input,&frame.tile_number)||
               !read_u8(input,&frame.priority)||
               !read_u8(input,&frame.color_depth)||
               !read_u8(input,&frame.palette_bank)||
               !read_u8(input,&flags)||
               !read_u32(input,&pixel_bytes)) {
                set_error(error,"sprite animation frame header is truncated");
                return false;
            }
            if((flags&~std::uint8_t{3})!=0) {
                set_error(error,"sprite animation frame contains unknown flip flags");
                return false;
            }
            frame.flip_x=(flags&1u)!=0;
            frame.flip_y=(flags&2u)!=0;
            const std::uint64_t pixels=
                static_cast<std::uint64_t>(frame.texture.width)*frame.texture.height;
            if(pixels==0||pixels>4096||pixel_bytes!=pixels*4u) {
                set_error(error,"sprite animation frame RGBA byte count is invalid");
                return false;
            }
            frame.texture.texels.resize(static_cast<std::size_t>(pixels));
            for(Rgba8& pixel:frame.texture.texels) {
                std::uint8_t rgba[4]{};
                if(!read_u8(input,&rgba[0])||!read_u8(input,&rgba[1])||
                   !read_u8(input,&rgba[2])||!read_u8(input,&rgba[3])) {
                    set_error(error,"sprite animation frame RGBA payload is truncated");
                    return false;
                }
                pixel={rgba[0],rgba[1],rgba[2],rgba[3]};
            }
            if(!valid_frame(frame)) {
                set_error(error,"sprite animation frame metadata is invalid");
                return false;
            }
            if(!track.frames.empty()&&
               frame.source_frame_index!=static_cast<std::uint16_t>(
                   track.frames.back().source_frame_index+1u)) {
                set_error(error,"sprite animation source frames are not consecutive");
                return false;
            }
            track.total_duration_ms+=frame.duration_ms;
            track.frames.push_back(std::move(frame));
        }
        std::uint64_t validated_duration=0;
        if(!validate_track(track,&validated_duration)||
           validated_duration!=track.total_duration_ms) {
            set_error(error,"sprite animation track duration or frame order is invalid");
            return false;
        }
        parsed.tracks.push_back(std::move(track));
    }

    if(input.peek()!=std::char_traits<char>::eof()) {
        set_error(error,"sprite animation catalog contains unexpected trailing bytes");
        return false;
    }
    *output=std::move(parsed);
    if(error)error->clear();
    return true;
}

bool select_remaster_sprite_animation_frame(
    const RemasterSpriteAnimationTrack& track,
    std::uint64_t elapsed_ms,
    bool loop,
    std::size_t* frame_index,
    std::string* error) {
    if(frame_index==nullptr) {
        set_error(error,"sprite animation frame index output pointer is null");
        return false;
    }
    std::uint64_t total_duration=0;
    if(!validate_track(track,&total_duration)) {
        set_error(error,"sprite animation track is invalid");
        return false;
    }
    std::uint64_t position=elapsed_ms;
    if(loop) {
        position%=total_duration;
    } else if(position>=total_duration) {
        *frame_index=track.frames.size()-1u;
        if(error)error->clear();
        return true;
    }
    for(std::size_t index=0;index<track.frames.size();++index) {
        const std::uint64_t duration=track.frames[index].duration_ms;
        if(position<duration) {
            *frame_index=index;
            if(error)error->clear();
            return true;
        }
        position-=duration;
    }
    set_error(error,"sprite animation frame selection reached an invalid duration boundary");
    return false;
}

bool instantiate_remaster_animated_sprite(
    const RemasterSpriteAnimationTrack& track,
    std::uint32_t sprite_id,
    std::uint64_t elapsed_ms,
    bool loop,
    const ScreenWorldMapping& mapping,
    PixelSprite* output,
    std::uint16_t* source_frame_index,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"animated pixel sprite output pointer is null");
        return false;
    }
    if(sprite_id==0||!validate_screen_world_mapping(mapping,error)) {
        set_error(error,"animated sprite id or calibrated screen mapping is invalid");
        return false;
    }
    std::size_t selected=0;
    if(!select_remaster_sprite_animation_frame(
           track,elapsed_ms,loop,&selected,error))return false;
    const RemasterSpriteAnimationFrame& frame=track.frames[selected];
    const float foot_x=static_cast<float>(frame.screen_x)+
                       static_cast<float>(frame.texture.width)*0.5f;
    const float foot_y=static_cast<float>(frame.screen_y)+
                       static_cast<float>(frame.texture.height);
    const Vec3 x=mapping.world_per_screen_x;
    const Vec3 y=mapping.world_per_screen_y;
    const Vec3 foot{
        mapping.world_at_screen_origin.x+x.x*foot_x+y.x*foot_y,
        mapping.world_at_screen_origin.y+x.y*foot_x+y.y*foot_y,
        mapping.world_at_screen_origin.z+x.z*foot_x+y.z*foot_y
    };
    const float scale=mapping.world_units_per_texture_texel;
    const float world_width=static_cast<float>(frame.texture.width)*scale;
    const float world_height=static_cast<float>(frame.texture.height)*scale;
    if(!finite(foot)||!std::isfinite(scale)||scale<=0.0f||scale>2.0f||
       !std::isfinite(world_width)||!std::isfinite(world_height)||
       world_width>128.0f||world_height>128.0f) {
        set_error(error,"animated sprite world transform or dimensions are invalid");
        return false;
    }

    PixelSprite sprite;
    sprite.id=sprite_id;
    sprite.texture=frame.texture;
    sprite.foot_position=foot;
    sprite.world_width=world_width;
    sprite.world_height=world_height;
    sprite.priority=frame.priority;
    sprite.oam_index=track.oam_index;
    sprite.flip_x=frame.flip_x;
    sprite.flip_y=frame.flip_y;
    *output=std::move(sprite);
    if(source_frame_index)*source_frame_index=frame.source_frame_index;
    if(error)error->clear();
    return true;
}

bool update_remaster_sprite_animation_actor(
    const RemasterSpriteAnimationCatalog& catalog,
    const RemasterSpriteAnimationActorDefinition& definition,
    std::uint64_t elapsed_ms,
    bool loop,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPose* output,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"animated actor pose output pointer is null");
        return false;
    }
    const RemasterSpriteAnimationTrack* reference_track=nullptr;
    if(!validate_actor_definition(
           catalog,definition,nullptr,&reference_track,error)||
       !validate_screen_world_mapping(mapping,error))return false;
    std::size_t selected_frame=0;
    if(!select_remaster_sprite_animation_frame(
           *reference_track,elapsed_ms,loop,&selected_frame,error))return false;

    RemasterSpriteAnimationActorPose pose;
    pose.actor_id=definition.actor_id;
    pose.source_frame_index=reference_track->frames[selected_frame].source_frame_index;
    pose.elapsed_ms=elapsed_ms;
    pose.sprites.reserve(definition.parts.size());
    for(const RemasterSpriteAnimationActorPart& part:definition.parts) {
        PixelSprite sprite;
        if(!instantiate_remaster_animated_sprite(
               catalog.tracks[part.track_index],part.sprite_id,
               elapsed_ms,loop,mapping,&sprite,nullptr,error))return false;
        pose.sprites.push_back(std::move(sprite));
    }

    *output=std::move(pose);
    if(error)error->clear();
    return true;
}


bool prepare_remaster_sprite_animation_actor_clip_library(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint32_t actor_id,
    RemasterSpriteAnimationActorClipLibrary* output,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"actor animation clip library output pointer is null");
        return false;
    }
    if(!validate_actor_clip_library(clips,actor_id,error))return false;

    RemasterSpriteAnimationActorClipLibrary prepared;
    prepared.actor_id_=actor_id;
    prepared.clips_=clips;
    prepared.durations_ms_.reserve(clips.size());
    for(const RemasterSpriteAnimationActorClip& clip:clips) {
        const RemasterSpriteAnimationActorPart& first_part=clip.actor.parts.front();
        const RemasterSpriteAnimationTrack& reference_track=
            clip.catalog->tracks[first_part.track_index];
        std::uint64_t duration=0;
        for(const RemasterSpriteAnimationFrame& frame:reference_track.frames) {
            if(duration>std::numeric_limits<std::uint64_t>::max()-frame.duration_ms) {
                set_error(error,"actor animation clip duration overflows");
                return false;
            }
            duration+=frame.duration_ms;
        }
        if(duration==0) {
            set_error(error,"actor animation clip has zero duration");
            return false;
        }
        prepared.durations_ms_.push_back(duration);
    }
    *output=std::move(prepared);
    if(error)error->clear();
    return true;
}

bool select_remaster_sprite_animation_actor_clip(
    const RemasterSpriteAnimationActorClipLibrary& library,
    const std::string& clip_id,
    bool restart,
    RemasterSpriteAnimationActorPlayer* player,
    std::string* error) {
    if(player==nullptr) {
        set_error(error,"actor animation player pointer is null");
        return false;
    }
    if(library.actor_id_==0||library.clips_.empty()||
       library.clips_.size()!=library.durations_ms_.size()) {
        set_error(error,"prepared actor animation clip library is invalid or empty");
        return false;
    }
    if(!valid_actor_clip_id(clip_id)) {
        set_error(error,"requested actor animation clip ID is invalid");
        return false;
    }
    const auto selected=std::find_if(
        library.clips_.begin(),library.clips_.end(),
        [&clip_id](const RemasterSpriteAnimationActorClip& clip) {
            return clip.id==clip_id;
        });
    if(selected==library.clips_.end()) {
        set_error(error,"requested actor animation clip was not found");
        return false;
    }
    const bool same_clip=player->actor_id==library.actor_id_&&
                         player->active_clip_id==clip_id;
    if(!same_clip||restart) {
        player->actor_id=library.actor_id_;
        player->active_clip_id=clip_id;
        player->elapsed_ms=0;
        player->finished=false;
    }
    if(error)error->clear();
    return true;
}

bool advance_remaster_sprite_animation_actor_player(
    const RemasterSpriteAnimationActorClipLibrary& library,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    RemasterSpriteAnimationActorPose* output,
    std::string* error) {
    if(player==nullptr||output==nullptr) {
        set_error(error,"actor animation player or pose output pointer is null");
        return false;
    }
    if(library.actor_id_==0||library.clips_.empty()||
       library.clips_.size()!=library.durations_ms_.size()||
       player->actor_id!=library.actor_id_||player->active_clip_id.empty()) {
        set_error(error,"prepared actor animation library or playback selection is invalid");
        return false;
    }
    const auto selected=std::find_if(
        library.clips_.begin(),library.clips_.end(),
        [player](const RemasterSpriteAnimationActorClip& clip) {
            return clip.id==player->active_clip_id;
        });
    if(selected==library.clips_.end()) {
        set_error(error,"active actor animation clip no longer exists");
        return false;
    }
    const std::size_t clip_index=static_cast<std::size_t>(
        std::distance(library.clips_.begin(),selected));
    const RemasterSpriteAnimationActorClip& clip=*selected;
    const std::uint64_t duration=library.durations_ms_[clip_index];
    std::uint64_t next_elapsed=0;
    if(clip.loop) {
        const std::uint64_t current=player->elapsed_ms%duration;
        const std::uint64_t step=delta_ms%duration;
        next_elapsed=(current+step)%duration;
    } else {
        const std::uint64_t current=std::min(player->elapsed_ms,duration);
        next_elapsed=delta_ms>=duration-current?duration:current+delta_ms;
    }
    RemasterSpriteAnimationActorPose pose;
    if(!update_remaster_sprite_animation_actor(
           *clip.catalog,clip.actor,next_elapsed,clip.loop,mapping,&pose,error))
        return false;
    player->elapsed_ms=next_elapsed;
    player->finished=!clip.loop&&next_elapsed>=duration;
    *output=std::move(pose);
    if(error)error->clear();
    return true;
}

bool select_remaster_sprite_animation_actor_clip(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint32_t actor_id,
    const std::string& clip_id,
    bool restart,
    RemasterSpriteAnimationActorPlayer* player,
    std::string* error) {
    RemasterSpriteAnimationActorClipLibrary prepared;
    if(!prepare_remaster_sprite_animation_actor_clip_library(
           clips,actor_id,&prepared,error))return false;
    return select_remaster_sprite_animation_actor_clip(
        prepared,clip_id,restart,player,error);
}

bool advance_remaster_sprite_animation_actor_player(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    RemasterSpriteAnimationActorPose* output,
    std::string* error) {
    if(player==nullptr) {
        set_error(error,"actor animation player pointer is null");
        return false;
    }
    RemasterSpriteAnimationActorClipLibrary prepared;
    if(!prepare_remaster_sprite_animation_actor_clip_library(
           clips,player->actor_id,&prepared,error))return false;
    return advance_remaster_sprite_animation_actor_player(
        prepared,delta_ms,mapping,player,output,error);
}


bool update_remaster_sprite_animation_actor_scene(
    const RemasterSpriteAnimationActorClipLibrary& library,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    Scene* scene,
    std::string* error) {
    if(player==nullptr||scene==nullptr) {
        set_error(error,"actor animation player or CPU scene pointer is null");
        return false;
    }
    RemasterSpriteAnimationActorPlayer next_player=*player;
    RemasterSpriteAnimationActorPose pose;
    if(!advance_remaster_sprite_animation_actor_player(
           library,delta_ms,mapping,&next_player,&pose,error))return false;
    if(!apply_remaster_sprite_animation_actor_pose(scene,pose,error))return false;
    *player=std::move(next_player);
    if(error)error->clear();
    return true;
}

bool update_remaster_sprite_animation_actor_scene(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    Scene* scene,
    std::string* error) {
    if(player==nullptr) {
        set_error(error,"actor animation player pointer is null");
        return false;
    }
    RemasterSpriteAnimationActorClipLibrary prepared;
    if(!prepare_remaster_sprite_animation_actor_clip_library(
           clips,player->actor_id,&prepared,error))return false;
    return update_remaster_sprite_animation_actor_scene(
        prepared,delta_ms,mapping,player,scene,error);
}


bool apply_remaster_sprite_animation_actor_pose(
    Scene* scene,
    const RemasterSpriteAnimationActorPose& pose,
    std::string* error) {
    if(scene==nullptr) {
        set_error(error,"animated actor scene pointer is null");
        return false;
    }
    if(pose.actor_id==0||pose.sprites.empty()||pose.sprites.size()>128) {
        set_error(error,"animated actor pose identity or sprite count is invalid");
        return false;
    }

    std::set<std::uint32_t> seen_pose_ids;
    for(const PixelSprite& sprite:pose.sprites) {
        const std::uint64_t pixels=
            static_cast<std::uint64_t>(sprite.texture.width)*sprite.texture.height;
        if(sprite.id==0||!seen_pose_ids.insert(sprite.id).second||
           sprite.texture.width==0||sprite.texture.height==0||
           pixels!=sprite.texture.texels.size()||pixels>4096||
           !finite(sprite.foot_position)||
           !std::isfinite(sprite.world_width)||!std::isfinite(sprite.world_height)||
           sprite.world_width<=0.001f||sprite.world_width>128.0f||
           sprite.world_height<=0.001f||sprite.world_height>128.0f||
           sprite.priority>3||(sprite.oam_index!=255&&sprite.oam_index>=128)) {
            set_error(error,"animated actor pose contains an invalid or duplicate pixel sprite");
            return false;
        }
    }

    std::set<std::uint32_t> existing_ids;
    for(const PixelSprite& sprite:scene->sprites) {
        if(!existing_ids.insert(sprite.id).second) {
            set_error(error,"CPU scene contains duplicate sprite IDs");
            return false;
        }
    }

    std::vector<PixelSprite> updated=scene->sprites;
    for(const PixelSprite& pose_sprite:pose.sprites) {
        const auto found=std::find_if(
            updated.begin(),updated.end(),
            [&](const PixelSprite& current) {
                return current.id==pose_sprite.id;
            });
        if(found==updated.end()) {
            updated.push_back(pose_sprite);
        } else {
            *found=pose_sprite;
        }
    }
    scene->sprites=std::move(updated);
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
