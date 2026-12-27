#pragma once
// Single owner-thread dispatcher. Never perform blocking I/O inside a Sink.
// Sink accepts an entire owned batch atomically into a bounded transport mailbox,
// or returns false (caller must close that connection). No callbacks may reenter.
// Destroy this dispatcher before its capture; recreate on scope change.
#include "../../ogsr_engine/xrGame/zft_host_capture.h"
#include <functional>
#include <utility>
namespace ha {
class CaptureFanout {
public:
    using Batch=std::vector<Bytes>;
    using Sink=std::function<bool(Batch)>;
private:
    struct Peer { Sink sink; std::uint64_t revision; };
    zft::HostCapture& capture_;
    std::map<std::uint64_t,Peer> peers_;
    static bool deliver(Peer& peer,const Batch& frames) {
        try { return peer.sink(frames); } catch (...) { return false; }
    }
    bool reset_all() {
        Batch frames;
        if(!capture_.resync(frames) || frames.empty()) {peers_.clear();return false;}
        const auto first=decode(frames.front());
        if(!first || first->mode!=Mode::snapshot) {peers_.clear();return false;}
        for(auto it=peers_.begin();it!=peers_.end();) {
            if(first->revision==it->second.revision){++it;continue;} // late join already queued this complete snapshot
            if(first->revision<it->second.revision || !deliver(it->second,frames)) it=peers_.erase(it);
            else {it->second.revision=first->revision;++it;}
        }
        return true;
    }
public:
    explicit CaptureFanout(zft::HostCapture& capture):capture_(capture){}
    bool contains(std::uint64_t id)const{return peers_.count(id)!=0;}
    std::size_t count()const{return peers_.size();}
    void remove(std::uint64_t id){peers_.erase(id);}
    // Call only AFTER host/peer negotiation and local map verification.
    // Late join does not drain existing peers' pending deltas.
    bool add(std::uint64_t id,Sink sink) {
        if(!id || !sink || contains(id) || peers_.size()>=4 || !capture_.world())return false;
        const auto* world=capture_.world();
        auto snapshot=world->snapshot();if(!snapshot || snapshot->empty())return false;
        Peer p{std::move(sink),world->revision()};
        if(!deliver(p,*snapshot))return false;
        peers_.emplace(id,std::move(p));return true;
    }
    // Drains the common ordered capture stream to all peers. Failed mailboxes
    // lose their subscription only; a slow peer never stalls another peer.
    bool pump() {
        if(!capture_.world()){peers_.clear();return false;}
        if(capture_.needsSnapshot())return reset_all();
        Bytes frame;
        while(capture_.pop(frame)) {
            auto d=decode(frame);
            if(!d || d->mode!=Mode::delta){peers_.clear();return false;}
            Batch batch{std::move(frame)};
            for(auto it=peers_.begin();it!=peers_.end();) {
                auto& peer=it->second;
                if(d->revision<=peer.revision){++it;continue;} // late join already included it
                if(d->revision!=peer.revision+1 || !deliver(peer,batch))it=peers_.erase(it);
                else {peer.revision=d->revision;++it;}
            }
        }
        if(!capture_.world()){peers_.clear();return false;}
        return capture_.needsSnapshot()?reset_all():true;
    }
};
} // namespace ha
