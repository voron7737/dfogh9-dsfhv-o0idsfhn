#include "../../experiments/host-authority/loopback_transport.h"
#include "../../experiments/host-authority/capture_fanout.h"
#include "../../ogsr_engine/xrGame/zft_level_pair.h"
#include <cassert>
#include <cstdio>
namespace wire=zft::authority::wire;
using namespace zft::pairing;
using u16=std::uint16_t;
using u32=std::uint32_t;
using ClientID=int;
namespace GameGraph {using _GRAPH_ID=u16;}
struct Fvector {float x,y,z;};
struct NET_Packet {
    u32 count=32,pos=2;
    u16 dest=40;
    u32 r_elapsed() const{return count-pos;}
    u32 r_tell() const{return pos;}
    void r(void* out,u32 size){assert(size==2 && pos==2);std::memcpy(out,&dest,size);pos+=size;}
    void r_seek(u32 offset){pos=offset;}
};
struct Graph {
    u32 id=1;
    Graph* get_alife(){return this;}
    Graph* get_level_graph(){return this;}
    Graph* get_game_graph(){return this;}
    Graph& game_graph(){return *this;}
    Graph& level_graph(){return *this;}
    bool valid_vertex_id(u16 v){return v==40 || v==41;}
    Graph* vertex(u16 v){static Graph result;result.id=v==40?23:1;return &result;}
    u32 level_id()const{return id;}
};
Graph& ai(){static Graph graph;return graph;}
struct game_sv_Single {
    bool accept=true;
    int calls=0;
    struct Life {
        game_sv_Single& game;
        bool change_level(NET_Packet& p){
            assert(p.pos==2);
            ++game.calls;
            assert(!levelPair().end() && !game.change_level(p,0));
            return game.accept;
        }
    };
    Life alife(){return Life{*this};}
    bool change_level(NET_Packet&,ClientID);
};
#include "../../ogsr_engine/xrGame/zft_pair_change.inl"
struct Object {
    unsigned short ID=1,ID_Parent=0xffff;
    struct Vec {float x=1,y=2,z=3;} o_Position,o_Angle;
    const char* name()const{return "guard";}
};
Bytes pass(wire::Socket& from, wire::Socket& to,const Bytes& data)
{
    Bytes result;
    assert(wire::send_frame(from,data) && wire::recv_frame(to,result));
    return result;
}
int main()
{
    wire::Winsock net;
    auto listener=wire::listen_loopback();
    wire::Socket client,server;
    Digest digest{1};
    auto& bridge=levelPair();
    Host& h=*bridge.begin({44,1,1},digest);
    game_sv_Single game;
    NET_Packet packet;
    Guest g(digest);
    auto up=[&](const Bytes& b){return pass(client,server,b);};
    auto down=[&](const Bytes& b){return pass(server,client,b);};
    auto connectPair=[&]{
        client=wire::connect_loopback(listener.port);
        server=wire::accept_peer(listener);
        assert(g.offer(down(h.connect(up(*ha::join::hello(digest))))));
    };
    assert(h.connect(*ha::join::hello(Digest{2})).empty());
    connectPair();
    assert(g.mapLoaded(23).empty() && !g.view());
    h.disconnect();
    connectPair();
    Bytes stale;
    auto sync=[&](int interrupt){
        assert(!g.view() && !h.running() && g.target()==h.target());
        assert(h.loaded(h.target()) && !h.canSnapshot());
        assert(h.confirm(up(g.mapLoaded(h.target().level))) && h.canSnapshot());
        zft::HostCapture capture(h.target(),[](const char*)->std::uint32_t{return 10;});
        Object objs[40];
        unsigned short id=0;
        for(auto& o:objs){o.ID=++id;capture.spawned(o,0.75f);}
        ha::CaptureFanout fan(capture);
        std::vector<Bytes> batch;
        assert(fan.add(1,[&](std::vector<Bytes> b){batch=std::move(b);return true;}));
        assert(batch.size()>1 && h.queued(batch.back()));
        auto send=[&](const Bytes& b){return wire::send_frame(server,b);};
        assert(!h.ready(stale,send));
        Bytes ack;
        for(auto& page:batch){
            ack=g.receive(down(page));
            assert(!g.view() && !h.running());
            if(interrupt==1){
                assert(ack.empty());
                client.close();
                Bytes missing;
                assert(!wire::recv_frame(server,missing));
                g.disconnect();h.disconnect();return;
            }
        }
        if(interrupt==2){
            assert(!h.ready(up(ack),[](const Bytes&){return false;}));
            assert(!h.running() && !g.view());
            g.disconnect();return;
        }
        stale=ack;
        Bytes resume;
        assert(h.ready(up(ack),send) && wire::recv_frame(client,resume));
        assert(g.resume(resume) && h.running());
        assert(g.view() && g.view()->size()==40);
        capture.removing(objs[0]);
        assert(fan.pump() && batch.size()==1);
        assert(g.receive(down(batch.front())).empty() && g.view() && g.view()->size()==39);
    };
    sync(0);
    auto submit=[&](Scope source,std::uint64_t id){
        return source.level==1 && id==77 && game.change_level(packet,0);
    };
    assert(!h.requestTravel(up(g.request(99)),submit) && h.running());
    auto old=g.request(77);
    packet.count=31;
    assert(!game.change_level(packet,0));
    packet.count=32;packet.dest=99;
    assert(!game.change_level(packet,0));
    packet.dest=40;
    ai().id=23;
    assert(!game.change_level(packet,0));
    ai().id=1;
    std::thread wrong([&]{assert(!game.change_level(packet,0));});
    wrong.join();
    assert(game.calls==0);
    game.accept=false;
    assert(!h.requestTravel(up(old),submit) && h.running() && bridge.takeOffer().empty());
    game.accept=true;
    assert(h.requestTravel(up(old),submit));
    auto offer=bridge.takeOffer();
    assert(g.offer(down(offer)) && g.target().level==23 && g.request(77).empty());
    assert(!h.requestTravel(old,submit) && bridge.takeOffer().empty());
    ai().id=23;
    sync(1);
    connectPair();
    sync(2);
    connectPair();
    sync(0);
    assert(!h.requestTravel(old,submit));
    packet.dest=41;
    assert(game.change_level(packet,0));
    assert(g.offer(down(bridge.takeOffer())));
    ai().id=1;
    sync(0);
    assert(g.target().level==1 && g.target().generation==3);
    assert(!h.requestTravel(old,submit));
    assert(game.calls==3 && bridge.end());
    puts("PASS TCP pair + game_sv_Single: guest travel, reconnect, host return, stale controls, invalid packet/graph/thread, ALife refusal");
}
