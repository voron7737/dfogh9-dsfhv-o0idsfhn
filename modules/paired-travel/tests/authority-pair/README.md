# Paired map admission

Run run.ps1 with MSVC. One test process, two real loopback TCP endpoints, fixture objects, graph, ALife and trigger catalogue. No game, authentication or external listener.

Keep one Host and Guest across level changes. Trigger IDs are scoped to the current session, generation and level. The host resolves the request against the initiating player and its own trigger catalogue. Only an accepted host M_CHANGE_LEVEL can queue a new offer. Recreate capture and fanout per new scope. Flush old queues, confirm both graph levels, queue the entire snapshot, keep simulation paused until ready and enqueue resume before deltas. On failed delivery, timeout or protocol error close the stream, discard queued data and disconnect both endpoints. A successful send cannot establish remote delivery. Rejoin uses a fresh stream and complete snapshot of the retained host world. Never reuse session IDs after host restart.

The opt-in game_sv_Single::change_level implementation in zft_pair_change.inl is shared by this test and the ZFT_PAIR_TRAVEL build path. LevelPair::begin must be called by the session owner, takeOffer consumed once and end called on session exit, outside map restart. No active session delegates to stock. Acceptance means ALife returned true, not that the save is durable or the new level loaded.

Engine startup still gated. Validate trigger ownership, proximity, quest conditions and spawn placement. Guest must stage static assets without the stock solo reload and local simulation. Confirm actual level and actor placement before reporting loaded. Do not enable startup until these contracts and thread ownership are tested.
