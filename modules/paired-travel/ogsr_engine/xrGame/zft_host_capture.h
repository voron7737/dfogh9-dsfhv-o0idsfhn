#pragma once
#include <atomic>
#include <deque>
#include <thread>
#include "../../experiments/host-authority/engine_feed.h"

namespace zft {
// One capture per negotiated map generation. Synchronous host thread only.
// An engine pointer is an equality guard while registered, never a lifetime ID.
class HostCapture {
    struct Live { const void* instance; ha::EngineObject last; };
    ha::HostFeed feed;
    std::map<std::uint16_t, Live> live;
    std::uint64_t serial = 0;
    std::atomic<bool> healthy;
    const std::thread::id owner = std::this_thread::get_id();
    std::deque<ha::Bytes> queue;
    bool gap = false;
    void append(std::optional<ha::Bytes> frame)
    {
        if (!frame) return invalidate();
        if (gap) return;
        if (queue.size() >= 256) { queue.clear(); gap = true; return; }
        queue.push_back(std::move(*frame));
    }
    using Lookup = std::uint32_t (*)(const char*);
    Lookup lookup;
public:
    HostCapture(ha::Scope scope, Lookup catalogue)
        : feed(scope), healthy(scope.valid() && catalogue), lookup(catalogue) {}
    bool onOwner() const { return owner == std::this_thread::get_id(); }
    const ha::HostWorld* world() const { return onOwner() && healthy ? &feed.world() : nullptr; }
    bool writable()
    {
        if (!onOwner()) invalidate();
        return healthy;
    }
    bool needsSnapshot() const { return !world() || gap; }
    bool pop(ha::Bytes& frame)
    {
        frame.clear();
        if (needsSnapshot() || queue.empty()) return false;
        frame = std::move(queue.front());
        queue.pop_front();
        return true;
    }
    bool resync(std::vector<ha::Bytes>& pages)
    {
        pages.clear();
        if (!world()) return false;
        auto snapshot = feed.world().snapshot();
        if (!snapshot) return false;
        pages = std::move(*snapshot);
        queue.clear();
        gap = false;
        return true;
    }
    void invalidate() { healthy = false; }

    template<class Object>
    void spawned(const Object& obj, float health)
    {
        if (!writable() || obj.ID_Parent != 0xffff) return;
        const auto section = obj.name();
        const auto kind = section ? lookup(section) : 0;
        if (!kind) return; // not in the agreed allowlist
        if (obj.ID == 0xffff || live.count(obj.ID) || serial == UINT64_MAX)
            return invalidate();
        ha::EngineObject record{};
        record.engine_id = obj.ID;
        record.incarnation = ++serial;
        record.state.kind = kind;
        record.state.health = health;
        record.state.pos = {obj.o_Position.x, obj.o_Position.y, obj.o_Position.z};
        record.state.angles = {obj.o_Angle.x, obj.o_Angle.y, obj.o_Angle.z};
        append(feed.created(record));
        if (healthy) live.emplace(obj.ID, Live{&obj, record});
    }

    // Synchronous post-export only. Never queue a raw engine reference.
    template<class Creature>
    void exported(const void* base, const Creature& obj)
    {
        if (!writable()) return;
        const auto it = live.find(obj.ID);
        if (it == live.end() || it->second.instance != base) return;
        auto& last = it->second.last;
        auto next = last;
        next.state.pos = {obj.o_Position.x, obj.o_Position.y, obj.o_Position.z};
        next.state.angles = {obj.o_torso.pitch, obj.o_model, obj.o_torso.roll};
        next.state.health = obj.g_Health();
        if (next.state.pos == last.state.pos && next.state.angles == last.state.angles &&
            next.state.health == last.state.health) return;
        append(feed.changed(next));
        if (healthy) last = next;
    }

    template<class Object>
    void removing(const Object& obj)
    {
        if (!writable()) return;
        const auto it = live.find(obj.ID);
        if (it == live.end()) return;
        if (it->second.instance != &obj) return invalidate();
        append(feed.destroyed(obj.ID, it->second.last.incarnation));
        live.erase(it);
    }
};
} // namespace zft
