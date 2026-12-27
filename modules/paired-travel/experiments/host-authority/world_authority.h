#pragma once
// Experimental authority-only replication, not registered in the shipping game.
// Transport MUST authenticate the host and deliver complete ordered messages.
// This module is a game state codec, not an authentication/transport replacement.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <vector>

namespace ha {
constexpr std::size_t max_entities=4096, max_message=1200;
constexpr std::uint32_t magic=0x31415748; // HWA1, little endian
constexpr std::uint16_t wire_version=1;
constexpr std::size_t header_bytes=44, row_bytes=44;
constexpr std::size_t rows_per_message=(max_message-header_bytes)/row_bytes;
struct Scope {
    std::uint64_t session=0, generation=0;
    std::uint32_t level=0;
    bool valid() const { return session && generation && level; }
    bool operator==(const Scope& s) const {
        return session==s.session && generation==s.generation && level==s.level;
    }
};
struct Entity {
    std::uint64_t id=0; // host-issued lifetime identity; never a remote engine ID
    std::uint32_t kind=0; // negotiated catalogue key, not an arbitrary section name
    std::array<float,3> pos{}, angles{};
    float health=0; // kind-specific interpretation; client stores only
    bool valid() const {
        if(!id || !kind || !std::isfinite(health)) return false;
        for(float f:pos) if(!std::isfinite(f)) return false;
        for(float f:angles) if(!std::isfinite(f)) return false;
        return true;
    }
};
enum class Op:std::uint8_t { upsert=1, erase=2 };
struct Change { Op op=Op::upsert; Entity entity; };
enum class Mode:std::uint8_t { snapshot=1, delta=2 };
using Bytes=std::vector<std::uint8_t>;
using Registry=std::map<std::uint64_t,Entity>;
struct Frame {
    Scope scope;
    std::uint64_t revision=0;
    Mode mode=Mode::snapshot;
    std::uint16_t page=0, pages=1;
    std::uint16_t total=0;
    std::vector<Change> rows;
};
inline void u16(Bytes& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v)); b.push_back(static_cast<std::uint8_t>(v>>8));
}
inline void u32(Bytes& b, std::uint32_t v) {
    for(unsigned i=0;i<4;i++) b.push_back(static_cast<std::uint8_t>(v>>(8*i)));
}
inline void u64(Bytes& b, std::uint64_t v) {
    for(unsigned i=0;i<8;i++) b.push_back(static_cast<std::uint8_t>(v>>(8*i)));
}
inline void f32(Bytes& b,float v) {
    static_assert(sizeof(float)==sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559,
                  "wire requires finite IEEE-754 binary32");
    std::uint32_t bits; std::memcpy(&bits,&v,4); u32(b,bits);
}
struct Reader {
    const Bytes& b;
    std::size_t at=0;
    std::uint64_t n(unsigned k) {
        // Decoder validates full frame size before reading any rows.
        std::uint64_t v=0;
        for(unsigned i=0;i<k;i++) v|=std::uint64_t(b[at++])<<(8*i);
        return v;
    }
    float f() {
        auto bits=static_cast<std::uint32_t>(n(4)); float v;
        std::memcpy(&v,&bits,4); return v;
    }
};
inline std::uint16_t page_count(std::size_t n) {
    return static_cast<std::uint16_t>(std::max<std::size_t>(1,(n+rows_per_message-1)/rows_per_message));
}
inline bool frame_valid(const Frame& f) {
    if(!f.scope.valid() || f.total>max_entities || f.rows.size()>rows_per_message ||
       !f.pages || f.page>=f.pages) return false;
    if(f.mode==Mode::delta) {
        if(!f.revision || f.page || f.pages!=1 || f.total!=f.rows.size() || f.rows.empty()) return false;
    } else if(f.mode==Mode::snapshot) {
        if(f.pages!=page_count(f.total)) return false;
        const auto start=std::size_t(f.page)*rows_per_message;
        const auto expected=(std::min)(rows_per_message,std::size_t(f.total)-start);
        if(f.rows.size()!=expected) return false;
    } else return false;
    std::uint64_t previous=0;
    for(const auto& row:f.rows) {
        const auto& e=row.entity;
        if(!e.id || e.id<=previous) return false; // canonical ascending IDs, no duplicates
        previous=e.id;
        if(row.op==Op::upsert) { if(!e.valid()) return false; }
        else if(row.op==Op::erase && f.mode==Mode::delta) {
            // Canonical tombstone: no mutable state can hide in erase.
            if(e.kind || e.health!=0 || e.pos!=std::array<float,3>{} ||
               e.angles!=std::array<float,3>{}) return false;
        } else return false;
    }
    return true;
}
inline std::optional<Bytes> encode(const Frame& f) {
    if(!frame_valid(f)) return {};
    Bytes b; b.reserve(header_bytes+row_bytes*f.rows.size());
    u32(b,magic);u16(b,wire_version);b.push_back(static_cast<std::uint8_t>(f.mode));b.push_back(0);
    u64(b,f.scope.session);u64(b,f.scope.generation);u32(b,f.scope.level);
    u64(b,f.revision);u16(b,f.page);u16(b,f.pages);u16(b,f.total);
    u16(b,static_cast<std::uint16_t>(f.rows.size()));
    for(const auto& row:f.rows) {
        b.push_back(static_cast<std::uint8_t>(row.op)); b.push_back(0);u16(b,0);
        const auto& e=row.entity;u64(b,e.id);u32(b,e.kind);
        for(float v:e.pos) f32(b,v);
        for(float v:e.angles) f32(b,v);
        f32(b,e.health);
    }
    return b;
}
inline std::optional<Frame> decode(const Bytes& b) {
    if(b.size()<header_bytes || b.size()>max_message || (b.size()-header_bytes)%row_bytes) return {};
    Reader r{b}; if(r.n(4)!=magic || r.n(2)!=wire_version) return {};
    Frame f; f.mode=static_cast<Mode>(r.n(1)); if(r.n(1))return {};
    f.scope.session=r.n(8); f.scope.generation=r.n(8);f.scope.level=static_cast<std::uint32_t>(r.n(4));
    f.revision=r.n(8);f.page=static_cast<std::uint16_t>(r.n(2));f.pages=static_cast<std::uint16_t>(r.n(2));
    f.total=static_cast<std::uint16_t>(r.n(2));
    auto count=static_cast<std::size_t>(r.n(2));
    if(count!=(b.size()-header_bytes)/row_bytes || count>rows_per_message)return {};
    f.rows.reserve(count);
    for(std::size_t i=0;i<count;i++) {
        Change c; c.op=static_cast<Op>(r.n(1)); if(r.n(1)||r.n(2))return {};
        c.entity.id=r.n(8);c.entity.kind=static_cast<std::uint32_t>(r.n(4));
        for(auto& v:c.entity.pos)v=r.f();
        for(auto& v:c.entity.angles)v=r.f();
        c.entity.health=r.f();f.rows.push_back(c);
    }
    if(!frame_valid(f))return {};
    return f;
}
// The engine supplies scope and either spawn/despawn events or equivalent durable
// lifecycle callbacks. An ID is allocated once per lifetime and never recycled.
class HostWorld {
    Scope scope_;
    Registry entities_;
    std::uint64_t next_=1,rev_=0;
public:
    explicit HostWorld(Scope s):scope_(s){}
    const Registry& entities()const{return entities_;}
    std::uint64_t revision()const{return rev_;}
    // New host-world lineage on load/restart/map transition. Invalid/stale
    // transitions leave state untouched. Session replacement needs new object.
    bool next_generation(Scope s) {
        if(!s.valid() || s.session!=scope_.session || s.generation<=scope_.generation)return false;
        scope_=s;entities_.clear();next_=1;rev_=0;return true;
    }
    std::optional<Bytes> spawn(Entity e,std::uint64_t& issued) {
        issued=0;
        if(!scope_.valid() || entities_.size()>=max_entities ||
           next_==(std::numeric_limits<std::uint64_t>::max)() || rev_==(std::numeric_limits<std::uint64_t>::max)())return {};
        e.id=next_;
        if(!e.valid())return {};
        auto b=encode(Frame{scope_,rev_+1,Mode::delta,0,1,1,{{Op::upsert,e}}});
        if(!b)return {};
        entities_.emplace(e.id,e);issued=next_++;++rev_;
        return b;
    }
    std::optional<Bytes> update(Entity e) {
        auto it=entities_.find(e.id);
        if(it==entities_.end() || it->second.kind!=e.kind || !e.valid() ||
           rev_==(std::numeric_limits<std::uint64_t>::max)())return {};
        auto b=encode(Frame{scope_,rev_+1,Mode::delta,0,1,1,{{Op::upsert,e}}});
        if(!b)return {};
        it->second=e;++rev_;return b;
    }
    std::optional<Bytes> erase(std::uint64_t id) {
        if(!entities_.count(id) || rev_==(std::numeric_limits<std::uint64_t>::max)())return {};
        Entity e;e.id=id;
        auto b=encode(Frame{scope_,rev_+1,Mode::delta,0,1,1,{{Op::erase,e}}});
        if(!b)return {};
        entities_.erase(id);++rev_;return b;
    }
    // Must run on authoritative gameplay thread, atomically relative to edits.
    std::optional<std::vector<Bytes>> snapshot()const {
        if(!scope_.valid())return {};
        std::vector<Bytes> out;auto it=entities_.begin();
        const auto pages=page_count(entities_.size());
        for(std::uint16_t p=0;p<pages;++p) {
            Frame f{scope_,rev_,Mode::snapshot,p,pages,static_cast<std::uint16_t>(entities_.size()),{}};
            while(it!=entities_.end() && f.rows.size()<rows_per_message) {
                f.rows.push_back({Op::upsert,it->second});++it;
            }
            auto b=encode(f);if(!b)return {};out.push_back(std::move(*b));
        }
        return out;
    }
};
enum class Result { pending, committed, stale, rejected, need_snapshot };
class Replica {
    Scope scope_{};
    Registry current_,staged_;
    std::uint64_t rev_=0,pending_rev_=0,last_id_=0;
    std::uint16_t next_page_=0,pages_=0,total_=0;
    bool ready_=false,staging_=false;
    Result lost() { staged_.clear();staging_=false;ready_=false;return Result::need_snapshot; }
public:
    // Called only by engine's authenticated join/level transition, never by
    // network frame decoder. Same-level only for v1; host scope changes must
    // clear the render view and guest must load the matching map separately.
    bool attach(Scope s,std::uint32_t local_level) {
        if(!s.valid() || s.level!=local_level){lost();return false;}
        if(scope_.valid() && s.session==scope_.session && s.generation<scope_.generation){lost();return false;}
        if(scope_.valid() && s.session==scope_.session && s.generation==scope_.generation && !(s==scope_)){lost();return false;}
        if(s==scope_) { lost(); return true; } // reconnect retains revision floor
        scope_=s;current_.clear();rev_=0;lost();return true;
    }
    void disconnect(){lost();} // keep last snapshot for diagnostics, not gameplay
    bool ready()const{return ready_;}
    const Registry& view()const{return current_;}
    std::uint64_t revision()const{return rev_;}
    Result receive_host(const Bytes& b) {
        auto d=decode(b);if(!d)return Result::rejected;
        const auto& f=*d;
        if(!(f.scope==scope_))return Result::rejected;
        if(f.revision<rev_)return Result::stale;
        if(f.mode==Mode::snapshot) {
            if(f.page==0) {
                if(ready_ && f.revision==rev_)return Result::stale;
                if(staging_ && f.revision<=pending_rev_)return Result::stale;
                // Keep old view inert until all pages validated.
                ready_=false;staged_.clear();staging_=true;
                pending_rev_=f.revision;pages_=f.pages;total_=f.total;next_page_=0;last_id_=0;
            }
            if(!staging_)return Result::need_snapshot;
            if(f.revision!=pending_rev_ || f.pages!=pages_ || f.total!=total_)return lost();
            if(f.page<next_page_)return Result::stale;
            if(f.page!=next_page_)return lost();
            for(auto& c:f.rows) {
                if(c.entity.id<=last_id_)return lost();
                last_id_=c.entity.id;staged_.emplace(c.entity.id,c.entity);
            }
            if(++next_page_<pages_)return Result::pending;
            if(staged_.size()!=total_)return lost();
            current_.swap(staged_);staged_.clear();rev_=pending_rev_;staging_=false;ready_=true;
            return Result::committed;
        }
        if(f.revision<=rev_)return Result::stale;
        if(!ready_ || staging_ || rev_==(std::numeric_limits<std::uint64_t>::max)() || f.revision!=rev_+1)
            return lost();
        // Validate every row before applying any; no partial delta.
        std::size_t count=current_.size();
        for(auto& c:f.rows) {
            auto it=current_.find(c.entity.id);
            if(c.op==Op::erase) { if(it==current_.end())return lost();--count; }
            else if(it==current_.end())++count;
            else if(it->second.kind!=c.entity.kind)return lost();
        }
        if(count>max_entities)return lost();
        for(auto& c:f.rows) {
            if(c.op==Op::erase)current_.erase(c.entity.id);
            else current_[c.entity.id]=c.entity;
        }
        rev_=f.revision;return Result::committed;
    }
};
} // namespace ha
