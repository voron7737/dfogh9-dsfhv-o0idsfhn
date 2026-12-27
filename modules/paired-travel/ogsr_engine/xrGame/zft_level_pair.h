#pragma once
#include "zft_pair.h"
#include <memory>
#include <mutex>
#include <thread>

namespace zft::pairing {
// Process lifetime: M_CHANGE_LEVEL destroys both xrServer and CLevel.
// Only the session owner may access the host or consume the offer.
class LevelPair {
    std::mutex guard;
    std::thread::id owner;
    std::unique_ptr<Host> session;
    Bytes pending;
    bool changing=false;
public:
    Host* begin(Scope initial,Digest build)
    {
        std::lock_guard<std::mutex> lock(guard);
        if(session || !initial.valid() || initial.level>255 || !ha::join::valid_digest(build)) return nullptr;
        session=std::make_unique<Host>(initial,build);
        owner=std::this_thread::get_id();
        return session.get();
    }
    bool end()
    {
        std::lock_guard<std::mutex> lock(guard);
        if(owner!=std::this_thread::get_id() || changing) return false;
        session.reset();pending.clear();owner={};return true;
    }
    Bytes takeOffer()
    {
        std::lock_guard<std::mutex> lock(guard);
        Bytes offer;
        if(owner==std::this_thread::get_id() && !changing) offer.swap(pending);
        return offer;
    }
    void disconnected()
    {
        std::lock_guard<std::mutex> lock(guard);
        if(owner==std::this_thread::get_id() && session) {session->disconnect();pending.clear();}
    }
    // Read a stock, host-local NET_Packet only. Never decode a peer's bytes here.
    template<class Packet,class Lookup,class Stock>
    bool change(Packet& packet,Lookup lookup,Stock stock)
    {
        {
            std::unique_lock<std::mutex> lock(guard);
            if(!session) {lock.unlock();return stock();}
            if(owner!=std::this_thread::get_id() || changing || !session->running() || !pending.empty())
                return false;
            changing=true;
        }
        struct Reset {bool& flag; ~Reset(){flag=false;}} reset{changing};
        // u16 game vertex, u32 level vertex, two Fvectors.
        if(packet.r_elapsed()!=sizeof(std::uint16_t)+sizeof(std::uint32_t)+6*sizeof(float)) return false;
        auto cursor=packet.r_tell();
        std::uint16_t vertex;
        packet.r(&vertex,sizeof(vertex));
        packet.r_seek(cursor);
        auto level=lookup(session->target(),vertex);
        return session->stockTravel(level,stock,pending);
    }
};
inline LevelPair& levelPair() {static LevelPair pair;return pair;}
}
