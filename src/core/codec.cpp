// SPDX-License-Identifier: GPL-3.0-or-later
#include "codec.hpp"
#include <bit>

namespace deluge::core {
namespace {
using Code = CodecErrorCode;
auto error(Code c, std::optional<ValidationError> cause = {}) { return std::unexpected(CodecError{c,cause}); }
std::expected<std::size_t, CodecError> length(std::size_t n) {
    if (n > (std::numeric_limits<std::size_t>::max()-18)/21) return error(Code::LengthOverflow);
    return 18+21*n;
}
void put(std::vector<std::byte>& out, std::uint32_t v, unsigned width) {
    for(unsigned i=0;i<width;++i) out.push_back(static_cast<std::byte>((v>>(8*i))&255));
}
std::uint32_t get(std::span<const std::byte> in, std::size_t& pos, unsigned width) {
    std::uint32_t v=0;
    for(unsigned i=0;i<width;++i) v |= std::to_integer<std::uint32_t>(in[pos++])<<(8*i);
    return v;
}
}
std::expected<std::vector<std::byte>, CodecError> encodeClip(const Clip& clip, CodecLimits limits) {
    const auto n=clip.notes().size();
    if(n>limits.notes) return error(Code::NoteLimit);
    if(n>UINT32_MAX) return error(Code::LengthOverflow);
    auto size=length(n); if(!size) return std::unexpected(size.error());
    if(*size>limits.bytes) return error(Code::ByteLimit);
    std::vector<std::byte> out; out.reserve(*size);
    for(auto c: {'D','C','L','P'}) put(out,static_cast<std::uint32_t>(c),1);
    put(out,1,2); put(out,clip.id().value(),4); put(out,clip.loopLength().value(),4); put(out,static_cast<std::uint32_t>(n),4);
    for(const auto& note:clip.notes()) {
        put(out,note.id().value(),4); put(out,note.onset().value(),4);
        put(out,std::bit_cast<std::uint32_t>(note.pitch().value()),4); put(out,note.velocity().value(),1);
        const auto art=note.articulation(); const auto* gate=std::get_if<FiniteGate>(&art);
        put(out,gate?0U:1U,1); put(out,gate?gate->duration.value():0U,4);
        const auto condition=note.condition();
        std::visit([&](const auto& c) {
            using T=std::decay_t<decltype(c)>;
            if constexpr(std::is_same_v<T,Always>) { put(out,0,1); put(out,0,1); put(out,0,1); }
            else if constexpr(std::is_same_v<T,Iteration>) { put(out,3,1); put(out,c.numerator(),1); put(out,c.denominator(),1); }
            else { put(out,std::is_same_v<T,FreshPercent>?1U:2U,1); put(out,c.percent.value(),1); put(out,0,1); }
        },condition);
    }
    return out;
}
std::expected<Clip, CodecError> decodeClip(std::span<const std::byte> in, CodecLimits limits) {
    if(in.size()>limits.bytes) return error(Code::ByteLimit);
    if(in.size()<18) return error(Code::Truncated);
    std::size_t p=0;
    for(auto c: {'D','C','L','P'}) if(get(in,p,1)!=static_cast<std::uint32_t>(c)) return error(Code::BadMagic);
    if(get(in,p,2)!=1) return error(Code::UnsupportedVersion);
    const auto id=get(in,p,4), loop=get(in,p,4), count=get(in,p,4);
    if(count>limits.notes) return error(Code::NoteLimit);
    auto size=length(count); if(!size) return std::unexpected(size.error());
    if(*size>limits.bytes) return error(Code::ByteLimit);
    if(in.size()<*size) return error(Code::Truncated);
    if(in.size()>*size) return error(Code::TrailingBytes);
    const auto clipId=ClipId::create(id); const auto duration=TickDuration::create(loop);
    if(!clipId || !duration) return error(Code::InvalidComposition,ValidationError::OutOfRange);
    std::vector<Note> notes; notes.reserve(count);
    for(std::uint32_t i=0;i<count;++i) {
        const auto nid=NoteId::create(get(in,p,4)); const auto onset=TickPosition::create(get(in,p,4));
        const auto pitch=Pitch::create(std::bit_cast<std::int32_t>(get(in,p,4)));
        const auto velocity=Velocity::create(get(in,p,1));
        const auto tag=get(in,p,1), payload=get(in,p,4), ct=get(in,p,1), a=get(in,p,1), b=get(in,p,1);
        if(!nid || !onset || !pitch || !velocity) return error(Code::InvalidRecord,ValidationError::OutOfRange);
        Articulation art=SustainedLoop{};
        if(tag==0) { auto d=TickDuration::create(payload); if(!d) return error(Code::InvalidRecord,d.error()); art=FiniteGate{*d}; }
        else if(tag!=1 || payload!=0) return error(Code::InvalidRecord);
        Condition condition=Always{};
        if(ct==0) { if(a || b) return error(Code::InvalidRecord); }
        else if(ct==1 || ct==2) {
            if(b) return error(Code::InvalidRecord);
            auto percent=Percent::create(a); if(!percent) return error(Code::InvalidRecord,percent.error());
            if(ct==1) condition=FreshPercent{*percent}; else condition=LatchedPercent{*percent};
        } else if(ct==3) { auto iteration=Iteration::create(a,b); if(!iteration) return error(Code::InvalidRecord,iteration.error()); condition=*iteration; }
        else return error(Code::InvalidRecord);
        auto note=Note::create(*nid,*onset,*pitch,*velocity,art,condition);
        if(!note) return error(Code::InvalidRecord,note.error());
        notes.push_back(*note);
    }
    auto clip=Clip::create(*clipId,*duration,notes);
    if(!clip) return error(Code::InvalidComposition,clip.error());
    return std::move(*clip);
}
} // namespace deluge::core
