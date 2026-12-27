#pragma once
#include "world_authority.h"
#include <array>
namespace ha::join {
using Digest = std::array<std::uint8_t,32>;
constexpr std::uint32_t magic = 0x314a5748; // HWJ1
constexpr std::uint16_t version = 1;
enum class Kind : std::uint8_t { hello=1, offer=2 };
constexpr std::size_t hello_bytes=40, offer_bytes=60;
inline bool valid_digest(const Digest& digest) { for(auto x:digest)if(x)return true; return false; }
inline void header(Bytes& b,Kind kind) {
    u32(b,magic);u16(b,version);b.push_back(static_cast<std::uint8_t>(kind));b.push_back(0);
}
inline bool valid_header(Reader& r,Kind kind){
    return r.n(4)==magic && r.n(2)==version && r.n(1)==static_cast<std::uint8_t>(kind) && r.n(1)==0;
}
inline void put_digest(Bytes& b,const Digest& digest){b.insert(b.end(),digest.begin(),digest.end());}
inline Digest get_digest(Reader& r){Digest d{};for(auto& byte:d)byte=static_cast<std::uint8_t>(r.n(1));return d;}
inline std::optional<Bytes> hello(const Digest& digest){
    if(!valid_digest(digest))return {};Bytes out;header(out,Kind::hello);put_digest(out,digest);return out;
}
inline std::optional<Digest> parse_hello(const Bytes& b){
    if(b.size()!=hello_bytes)return {};Reader r{b};if(!valid_header(r,Kind::hello))return {};
    auto d=get_digest(r);if(!valid_digest(d))return {};return d;
}
inline std::optional<Bytes> offer(const Bytes& guest_hello,const Digest& host_digest,Scope host_scope){
    const auto d=parse_hello(guest_hello);
    if(!d || *d!=host_digest || !host_scope.valid())return {};
    Bytes out;header(out,Kind::offer);u64(out,host_scope.session);u64(out,host_scope.generation);u32(out,host_scope.level);
    put_digest(out,host_digest);return out;
}
inline std::optional<Scope> parse_offer(const Bytes& b,const Digest& guest_digest){
    if(b.size()!=offer_bytes || !valid_digest(guest_digest)) return {};
    Reader r{b};if(!valid_header(r,Kind::offer))return {};
    Scope s{r.n(8),r.n(8),static_cast<std::uint32_t>(r.n(4))};
    const auto d=get_digest(r);if(d!=guest_digest || !s.valid())return {};
    return s;
}
} // namespace ha::join
