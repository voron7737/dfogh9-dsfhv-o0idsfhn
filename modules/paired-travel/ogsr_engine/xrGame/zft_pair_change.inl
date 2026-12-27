bool game_sv_Single::change_level(NET_Packet& net_packet, ClientID)
{
    static_assert(sizeof(GameGraph::_GRAPH_ID)==2 && sizeof(Fvector)==12);
    return zft::pairing::levelPair().change(net_packet,
        [](ha::Scope source, u16 vertex) -> u32 {
            if (!ai().get_alife() || !ai().get_game_graph() || !ai().get_level_graph() ||
                ai().level_graph().level_id()!=source.level || !ai().game_graph().valid_vertex_id(vertex))
                return 0;
            return ai().game_graph().vertex(vertex)->level_id();
        },
        [&] { return !ai().get_alife() || alife().change_level(net_packet); });
}
