#pragma once
#include <cstdint>
#include <cstring>

namespace zft {
enum class Mode { single, host, guest, invalid };
struct Request {
    Mode mode;
    std::uint32_t level;
};

// CCC_Start supplies the first (...) as op_server and "localhost" as
// op_client. Reserve a distinct namespace; never parse normal map options.
inline Request classify(const char* server, const char* client)
{
    if (!server || std::strncmp(server, "zft:", 4) != 0)
        return {Mode::single, 0};
    constexpr Request invalid{Mode::invalid, 0};
    if (!client || std::strcmp(client, "localhost") != 0)
        return invalid;
    const char* p = server + 4;
    Mode role;
    if (std::strncmp(p, "guest:", 6) == 0) { role = Mode::guest; p += 6; }
    else if (std::strncmp(p, "host:", 5) == 0) { role = Mode::host; p += 5; }
    else return invalid;
    if (!*p || *p == '0') return invalid;
    std::uint32_t level = 0;
    for (; *p; ++p) {
        if (*p < '0' || *p > '9') return invalid;
        level = level * 10 + (*p - '0');
        if (level > 255) return invalid;
    }
    return {role, level};
}
} // namespace zft
