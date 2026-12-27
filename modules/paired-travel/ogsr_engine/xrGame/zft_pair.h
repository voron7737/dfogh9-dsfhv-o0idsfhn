#pragma once
#include "zft_guest_stage.h"
#include "../../experiments/host-authority/join_wire.h"

namespace zft::pairing {
using ha::Bytes;
using ha::Scope;
using ha::join::Digest;
// One ordered, trusted stream per connection. Never interpret a peer's
// bytes as an engine packet, spawn coordinates or a raw destination.
enum class Tag : unsigned char { loaded=1, ready, resume, request };
inline Bytes control(Tag kind, Scope s, std::uint64_t value=0)
{
    Bytes b{'Z','P',1,static_cast<unsigned char>(kind)};
    ha::u64(b,s.session); ha::u64(b,s.generation); ha::u32(b,s.level); ha::u64(b,value);
    return b;
}

class Host {
    Scope scope;
    Digest digest;
    bool local=false, peer=false, sent=false, playing=false;
    std::uint64_t revision=0;
    Bytes hello;
public:
    Host(Scope initial, Digest build):scope(initial),digest(build){}
    Scope target() const { return scope; }
    bool running() const { return playing; }
    void disconnect() { peer=sent=playing=false;hello.clear(); }
    Bytes connect(const Bytes& data)
    {
        if (!hello.empty() || scope.level>255) return {};
        auto offer=ha::join::offer(data,digest,scope);
        if (!offer) return {};
        hello=data;
        return *offer;
    }
    bool loaded(Scope actual)
    {
        if (!actual.valid() || !(actual==scope)) {local=false;disconnect();return false;}
        local=true;return true;
    }
    bool confirm(const Bytes& msg)
    {
        if (hello.empty() || peer || msg!=control(Tag::loaded,scope)) return false;
        peer=true;return true;
    }
    bool canSnapshot() const {return local && peer && !sent;}
    // Called with the last frame of a successfully queued complete snapshot.
    bool queued(const Bytes& last)
    {
        auto f=ha::decode(last);
        if (!canSnapshot() || !f || !(f->scope==scope) || f->mode!=ha::Mode::snapshot ||
            f->page+1!=f->pages) return false;
        revision=f->revision;sent=true;return true;
    }
    template<class Send> bool ready(const Bytes& msg,Send send)
    {
        if (!sent || playing || msg!=control(Tag::ready,scope,revision)) return false;
        if (!send(control(Tag::resume,scope,revision))) {disconnect();return false;}
        playing=true;
        return true;
    }
    // The remote player can request a host-owned trigger, never a map.
    // Submission is not success: only the stock server can commit a move.
    template<class Submit> bool requestTravel(const Bytes& msg,Submit submit) const
    {
        if (!playing || msg.size()!=32 || scope.generation==UINT64_MAX) return false;
        ha::Reader r{msg};
        for(int i=0;i<3;++i) r.n(8);
        const auto trigger=r.n(8);
        return trigger && msg==control(Tag::request,scope,trigger) && submit(scope,trigger);
    }
    template<class Change> bool stockTravel(std::uint32_t level,Change change,Bytes& pending)
    {
        if (!playing || !pending.empty() || !level || level>255 || level==scope.level ||
            scope.generation==UINT64_MAX) return false;
        Scope next{scope.session,scope.generation+1,level};
        auto offer=ha::join::offer(hello,digest,next);
        if (!offer || !change()) return false;
        scope=next;local=peer=sent=playing=false;
        if (!hello.empty()) pending.swap(*offer);
        return true;
    }
};

class Guest {
    GuestStage stage;
    Digest digest;
    Scope scope{};
    bool linked=false, loaded=false, waiting=false, playing=false;
    std::uint64_t revision=0;
public:
    explicit Guest(Digest build):digest(build){}
    Scope target() const {return scope;}
    void disconnect() {stage.stop();linked=loaded=waiting=playing=false;}
    bool offer(const Bytes& msg)
    {
        auto next=ha::join::parse_offer(msg,digest);
        if (!next || next->level>255 || (scope.valid() && (next->session!=scope.session ||
            next->generation<scope.generation || (next->generation==scope.generation && next->level!=scope.level) ||
            (linked && (!playing || next->generation!=scope.generation+1 || next->level==scope.level)))))
            {disconnect();return false;}
        disconnect();
        if (!stage.begin({Mode::guest,next->level},*next)) return false;
        scope=*next;linked=true;return true;
    }
    Bytes request(std::uint64_t trigger) const {return playing && trigger ? control(Tag::request,scope,trigger) : Bytes{};}
    Bytes mapLoaded(std::uint32_t actual)
    {
        if (!linked || loaded || !stage.mapLoaded(actual)) {disconnect();return {};}
        loaded=true;return control(Tag::loaded,scope);
    }
    Bytes receive(const Bytes& data)
    {
        if (!loaded || waiting) {disconnect();return {};}
        auto result=stage.receive(data);
        if (result==ha::Result::rejected || result==ha::Result::need_snapshot) {disconnect();return {};}
        if (result!=ha::Result::committed || playing) return {};
        revision=ha::decode(data)->revision;
        waiting=true;
        return control(Tag::ready,scope,revision);
    }
    bool resume(const Bytes& msg)
    {
        if (!waiting || msg!=control(Tag::resume,scope,revision)) return false;
        waiting=false;playing=true;return true;
    }
    const ha::Registry* view() const {return playing ? stage.view() : nullptr;}
};
}
