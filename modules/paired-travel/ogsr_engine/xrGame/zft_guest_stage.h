#pragma once
#include "../xr_3da/zft_start.h"
#include "../../experiments/host-authority/engine_feed.h"

namespace zft {
// Gameplay thread only. Receives the already authenticated host's scope
// and records. Never instantiate an xrServer, actor or Lua binder here.
class GuestStage {
    ha::GuestFeed feed;
    bool connected = false;
    bool loaded = false;
    std::uint32_t level = 0;
public:
    void stop()
    {
        connected = loaded = false;
        level = 0;
        feed.disconnected();
    }
    bool begin(Request request, ha::Scope host)
    {
        stop();
        if (request.mode != Mode::guest || !host.valid() || request.level != host.level
            || request.level > 255 || !feed.joined(host, request.level))
            return false;
        level = request.level;
        connected = true;
        return true;
    }
    // Called after verifying the actual game-graph level (not the menu index).
    bool mapLoaded(std::uint32_t actual)
    {
        if (!connected || level != actual) { stop(); return false; }
        loaded = true;
        return true;
    }
    ha::Result receive(const ha::Bytes& data)
    {
        if (!connected) return ha::Result::rejected;
        const auto result = feed.frame(data);
        if (result == ha::Result::need_snapshot || result == ha::Result::rejected)
            stop();
        return result;
    }
    const ha::Registry* view() const
    {
        return connected && loaded ? feed.render_view() : nullptr;
    }
};
} // namespace zft
