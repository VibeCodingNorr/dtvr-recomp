// SPDX-License-Identifier: GPL-3.0-only
// The Spielanleitung page (recomp addition): every card has its own text in both
// languages, the German names match the card table and the groups the card kinds.
#include "cards.hpp"
#include "manual.hpp"

#include <cstdio>
#include <cstring>
#include <set>
#include <string>

using namespace dtvr;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// The card table spells umlauts as ae / oe / ue / ss.
static std::string ascii(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s.compare(i, 2, "ä") == 0) { out += "ae"; ++i; }
        else if (s.compare(i, 2, "ö") == 0) { out += "oe"; ++i; }
        else if (s.compare(i, 2, "ü") == 0) { out += "ue"; ++i; }
        else if (s.compare(i, 2, "ß") == 0) { out += "ss"; ++i; }
        else out += s[i];
    }
    return out;
}

int main() {
    CHECK(kManualCards == kCardTypes);
    CHECK(manualLanguage('d') == ManualLanguage::German && manualLanguage('e') == ManualLanguage::English);
    for (ManualLanguage lang : {ManualLanguage::German, ManualLanguage::English}) {
        std::set<std::string> names;
        for (int t = 0; t < kManualCards; ++t) {
            const ManualCard& c = manualCard(t, lang);
            CHECK(c.name && *c.name && c.group && *c.group && c.text && std::strlen(c.text) > 15);
            names.insert(c.name);
            // Groups follow the card table: 1-8 property, category 4 protection, movement cards.
            const std::string group = c.group;
            const bool english = lang == ManualLanguage::English;
            if (t >= 1 && t <= 8) CHECK(group.find(english ? "Property" : "Grundstück") != std::string::npos);
            if (cardTypes()[size_t(t)].category == 4) CHECK(group.find(english ? "Protection" : "Schutz") != std::string::npos);
            if (cardKind(t) == CardKind::Movement || t == 26)
                CHECK(group.find(english ? "Movement" : "Bewegung") != std::string::npos);
            const CardKind k = cardKind(t);
            if (k == CardKind::Fiskus || k == CardKind::Konto || k == CardKind::Schulden || k == CardKind::Zero)
                CHECK(group.find(english ? "Money" : "Geld") != std::string::npos);
        }
        CHECK(names.size() == size_t(kManualCards)); // no name twice
        const auto& fields = manualFields(lang);
        const auto& drago = manualDrago(lang);
        CHECK(fields.size() >= 5 && !drago.empty());
        for (const auto& e : fields) CHECK(*e.title && std::strlen(e.text) > 20);
        for (const auto& e : drago) CHECK(*e.title && std::strlen(e.text) > 20);
        const ManualLabels& l = manualLabels(lang);
        CHECK(*l.page && *l.tabs[0] && *l.tabs[1] && *l.tabs[2] && *l.hint);
    }
    // Both languages describe the same entries.
    CHECK(manualFields(ManualLanguage::German).size() == manualFields(ManualLanguage::English).size());
    CHECK(manualDrago(ManualLanguage::German).size() == manualDrago(ManualLanguage::English).size());
    for (size_t i = 0; i < manualFields(ManualLanguage::German).size(); ++i)
        CHECK(std::strcmp(manualFields(ManualLanguage::German)[i].icon, manualFields(ManualLanguage::English)[i].icon) == 0);
    // The German names are the card table's (umlauts spelt out there).
    for (int t = 0; t < kManualCards; ++t)
        CHECK(ascii(manualCard(t, ManualLanguage::German).name) == cardTypes()[size_t(t)].name);
    CHECK(manualCard(99, ManualLanguage::German).name == manualCard(0, ManualLanguage::German).name); // bounds

    // Navigation: an 8-column grid without wrap; lists up / down; Left leaves.
    ManualState s;
    CHECK(!s.move(-1, 0, 0) && s.card() == 0);
    CHECK(s.move(1, 0, 0) && s.card() == 1);
    CHECK(s.move(0, -1, 0) && s.card() == 1);              // the top edge
    s.selectCard(7);
    CHECK(s.move(1, 0, 0) && s.card() == 7);               // the row's end
    s.selectCard(40);
    CHECK(s.move(0, 1, 0) && s.card() == 40 && s.move(1, 0, 0) && s.card() == 40); // the last card
    CHECK(s.move(0, -1, 0) && s.card() == 32);
    s.nextTab(1);
    CHECK(s.tab() == ManualState::Tab::Fields && s.entry() == 0);
    CHECK(s.move(0, 1, 3) && s.entry() == 1 && s.move(0, 5, 3) && s.entry() == 2 && !s.move(-1, 0, 3));
    s.nextTab(1);
    CHECK(s.tab() == ManualState::Tab::Drago && s.entry() == 0);
    s.nextTab(1);
    CHECK(s.tab() == ManualState::Tab::Cards && s.card() == 32);
    s.nextTab(-1);
    CHECK(s.tab() == ManualState::Tab::Drago);
    s.selectEntry(9, 3); // out of range: ignored
    CHECK(s.entry() == 0);

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
