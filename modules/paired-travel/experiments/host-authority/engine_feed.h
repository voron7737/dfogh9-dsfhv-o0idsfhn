#pragma once
#include "world_authority.h"
// Engine-facing seam. Caller runs on host gameplay thread (not transport
// callback); lifetime tokens MUST be generated at actual authoritative create,
// not inferred from a reusable u16 engine ID.
namespace ha {
struct EngineObject {
    std::uint16_t engine_id=0xffff;
    std::uint64_t incarnation=0;
    Entity state; // state.id ignored: authority allocates its own lifetime ID
    bool valid()const{return engine_id!=0xffff && incarnation;}
};
class HostFeed {
    struct Bound {std::uint64_t incarnation,host_id;};
    HostWorld world_;
    std::map<std::uint16_t,Bound> bound_;
    std::map<std::uint16_t,std::uint64_t> last_; // monotonically issued incarnation per engine ID
public:
    explicit HostFeed(Scope s):world_(s){}
    const HostWorld& world()const{return world_;}

    std::optional<Bytes> created(const EngineObject& o) {
        if(!o.valid() || bound_.count(o.engine_id))return {};
        auto last=last_.find(o.engine_id);
        if(last!=last_.end() && o.incarnation<=last->second)return {};
        std::uint64_t id=0; auto b=world_.spawn(o.state,id);
        if(b){bound_.emplace(o.engine_id,Bound{o.incarnation,id});last_[o.engine_id]=o.incarnation;}
        return b;
    }
    std::optional<Bytes> changed(const EngineObject& o) {
        auto it=bound_.find(o.engine_id);
        if(!o.valid() || it==bound_.end() || it->second.incarnation!=o.incarnation)return {};
        Entity e=o.state;e.id=it->second.host_id;return world_.update(e);
    }
    std::optional<Bytes> destroyed(std::uint16_t id,std::uint64_t incarnation) {
        auto it=bound_.find(id);
        if(it==bound_.end() || it->second.incarnation!=incarnation)return {};
        auto b=world_.erase(it->second.host_id);if(b)bound_.erase(it);return b;
    }
    bool next_generation(Scope s) {
        if(!world_.next_generation(s))return false;
        bound_.clear();last_.clear();return true;
    }
};
// The transport does not get a HostFeed, guest receives a separate read-only
// render view with no host-world mutator. 'frame' must be delivered ONLY from
// the authenticated host and called on guest/render thread. On link failure or
// scope change, suspend rendering until complete atomic snapshot committed.
class GuestFeed {
    Replica replica_;
public:
    bool joined(Scope s,std::uint32_t loaded_level){return replica_.attach(s,loaded_level);}
    void disconnected(){replica_.disconnect();}
    Result frame(const Bytes& b){return replica_.receive_host(b);}
    const Registry* render_view()const{return replica_.ready()?&replica_.view():nullptr;}
    std::uint64_t revision()const{return replica_.revision();}
};
}
