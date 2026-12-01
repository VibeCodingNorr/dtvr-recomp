// SPDX-License-Identifier: GPL-3.0-only
#include "local_input.hpp"

namespace dtvr {

CommandResult LocalInput::submit(CommandKind kind, int a, int b) {
    Command c;
    c.session = authority_.session();
    c.id = nextId_++;
    c.expectedRevision = authority_.revision();
    c.client = kHostClient;
    c.slot = Authority::actingSlot(authority_.game());
    c.kind = kind;
    c.a = a;
    c.b = b;
    return authority_.submit(c);
}

bool LocalInput::act(CommandKind kind, int a, int b) {
    const bool escape = kind == CommandKind::TakeOverComputer || kind == CommandKind::RequestDemoEnd;
    const Game& g = authority_.game();
    if (!escape && g.isComputer(Authority::actingSlot(g))) {
        Command c;
        c.kind = kind;
        c.a = a;
        c.b = b;
        return Authority::invoke(authority_.clockGame(), c);
    }
    const CommandResult r = submit(kind, a, b);
    return r.accepted && r.ruleResult;
}

} // namespace dtvr
