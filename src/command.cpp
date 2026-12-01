// SPDX-License-Identifier: GPL-3.0-only
#include "command.hpp"

namespace dtvr {

const char* commandKindName(CommandKind kind) {
    switch (kind) {
    case CommandKind::Roll: return "Roll";
    case CommandKind::CancelRoll: return "CancelRoll";
    case CommandKind::Step: return "Step";
    case CommandKind::PressReturn: return "PressReturn";
    case CommandKind::EndTurn: return "EndTurn";
    case CommandKind::AnswerObstacle: return "AnswerObstacle";
    case CommandKind::DiscardForCard: return "DiscardForCard";
    case CommandKind::PlayCard: return "PlayCard";
    case CommandKind::OpenCardWindow: return "OpenCardWindow";
    case CommandKind::Invest: return "Invest";
    case CommandKind::DeclineInvestment: return "DeclineInvestment";
    case CommandKind::BuyProperty: return "BuyProperty";
    case CommandKind::SellProperty: return "SellProperty";
    case CommandKind::ForcedSell: return "ForcedSell";
    case CommandKind::BuyCard: return "BuyCard";
    case CommandKind::SellCard: return "SellCard";
    case CommandKind::SwitchDriver: return "SwitchDriver";
    case CommandKind::RisikoPress: return "RisikoPress";
    case CommandKind::RisikoStop: return "RisikoStop";
    case CommandKind::CloseStatement: return "CloseStatement";
    case CommandKind::RequestDemoEnd: return "RequestDemoEnd";
    case CommandKind::TakeOverComputer: return "TakeOverComputer";
    }
    return "?";
}

const char* clockKindName(ClockKind kind) {
    static const char* const names[kClockKinds] = {
        "FinishSpin", "SettleLastField", "FlightReturn", "AutoEndTurn", "TimeLimitSecond", "RisikoTick",
        "ComputerAdvance", "RunComputerTurn", "PressComputerCard", "DropComputerCard", "PressComputerTown",
        "SkipComputerTown", "CloseComputerTown", "PressComputerShop", "SkipComputerShop", "CloseComputerShop",
        "PressComputerSale", "SkipComputerSale", "CloseComputerSale", "BalanceAnnounce", "BalanceSpeak",
        "BalanceClose", "BalanceFinish", "ComputerCall"};
    const int i = int(kind);
    return i >= 0 && i < kClockKinds ? names[i] : "?";
}

} // namespace dtvr
