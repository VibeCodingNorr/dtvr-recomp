// SPDX-License-Identifier: GPL-3.0-only
// The texts of the Spielanleitung page: our own wording of the rules rebuilt in this
// project (docs/formats.md: card handlers, field actions, Dr. Drago). Amounts are given
// as rules (monthly tables, factors), never as text of the game or its printed manual.
#include "manual.hpp"

namespace dtvr {
namespace {

constexpr const char* kGProperty = "Grundstückskarte · nur im Stadtfenster";
constexpr const char* kGMoney = "Geldkarte · beendet den Zug";
constexpr const char* kGStatus = "Karte gegen einen Mitspieler";
constexpr const char* kGMove = "Bewegungskarte · statt des Würfelns";
constexpr const char* kGSpecial = "Sonderkarte";
constexpr const char* kGPassive = "Schutzkarte · nicht ausspielbar";

constexpr const char* kEProperty = "Property card · town window only";
constexpr const char* kEMoney = "Money card · ends your turn";
constexpr const char* kEStatus = "Card against another player";
constexpr const char* kEMove = "Movement card · instead of spinning";
constexpr const char* kESpecial = "Special card";
constexpr const char* kEPassive = "Protection card · not played";

const ManualCard kGerman[kManualCards] = {
    {"Weihnachten", kGSpecial,
     "Nur im Dezember: Hast du außer dieser Karte weniger als vier Karten (nach Verdoppeln zählt sie mit) und liegen noch Karten bereit, bekommst du die nächste Ereigniskarte geschenkt, "
     "sonst einen Geldbetrag (10.000 bis 19.000, mit Inflation). In den anderen Monaten verlierst du "
     "damit nur deinen Zug."},
    {"Verkaufen", kGProperty,
     "Bis zum Ende des Zuges verkaufst du deine Grundstücke im Stadtfenster für das Anderthalbfache "
     "ihres Werts."},
    {"Kaufen", kGProperty, "Bis zum Ende des Zuges kaufst du freie Grundstücke im Stadtfenster für drei Viertel ihres Werts."},
    {"Gold", kGProperty, "Bis zum Ende des Zuges kaufst du freie Grundstücke im Stadtfenster zum halben Preis."},
    {"Platin", kGProperty, "Bis zum Ende des Zuges kaufst du freie Grundstücke im Stadtfenster für ein Zehntel ihres Werts."},
    {"Mieten", kGProperty,
     "Du übernimmst im Stadtfenster ein Grundstück eines Mitspielers für zwölf Monate. Solange bekommst "
     "du seine Einnahmen, danach fällt es an den Besitzer zurück."},
    {"Nimm", kGProperty, "Du nimmst im Stadtfenster einem Mitspieler ein Grundstück weg, ohne zu bezahlen."},
    {"Abkaufen", kGProperty,
     "Du kaufst im Stadtfenster einem Mitspieler ein Grundstück zu seinem Wert ab; das Geld bekommt "
     "der bisherige Besitzer. Freie Grundstücke kaufst du damit wie sonst."},
    {"Kredit", kGProperty,
     "Du kaufst im Stadtfenster ein freies Grundstück, auch wenn dein Geld nicht reicht. Bezahlt wird "
     "erst am Ende des Jahres."},
    {"Fiskus", kGMoney, "Ein Mitspieler deiner Wahl zahlt ein Zehntel seines Vermögens (Geld und Grundstückswert) an das Finanzamt."},
    {"Konto", kGMoney, "Das Geld aller Spieler wird auf den Durchschnitt gesetzt: Reiche verlieren, Arme gewinnen."},
    {"Schulden", kGMoney,
     "Bist du im Minus, übernimmt ein Mitspieler deiner Wahl deine Schulden und dein Konto steht auf "
     "null. Ohne Schulden passiert nichts."},
    {"Zero", kGMoney, "Dein Kontostand wird auf null gesetzt. Gut, wenn du Schulden hast."},
    {"Steuerlos", kGStatus, "Im nächsten Zug des Mitspielers fährt der Computer für ihn. Danach würfelst du mit einer Walze."},
    {"Zucker", kGStatus, "Zucker im Tank: Der Mitspieler setzt einmal aus. Danach würfelst du mit einer Walze."},
    {"Blockieren", kGStatus,
     "Der Mitspieler kann bis zum Ende seines nächsten Zuges keine Karten spielen. Danach würfelst du "
     "mit einer Walze."},
    {"Schlafen", kGStatus, "Der Mitspieler verschläft und setzt einmal aus. Danach würfelst du mit einer Walze."},
    {"Erdbeben", kGSpecial,
     "Ein Erdbeben trifft die Stadt, in der du stehst: Wer dort Grundstücke ohne Versicherung hat, "
     "verliert sie. Außerhalb einer Stadt passiert nichts."},
    {"Nägel", kGSpecial,
     "Du streust Nägel ein kurzes Stück vor dir auf eine Straße in einer Richtung deiner Wahl. Sie "
     "sperren die Straße für einige Runden; Nägel weg räumt sie. Danach würfelst du mit einer Walze."},
    {"Tschüss", kGStatus,
     "Ein Spieler deiner Wahl (auch du selbst) wird davongetragen und landet auf einem zufälligen "
     "Feld außerhalb der Sicht."},
    {"Punch", kGStatus, "Steht ein Mitspieler auf deinem Feld, boxt du ihn vier Felder weit weg."},
    {"Konferenz", kGSpecial, "Alle Mitspieler kommen sofort auf dein Feld."},
    {"2 Walzen", kGMove, "Du würfelst mit zwei Walzen."},
    {"3 Walzen", kGMove, "Du würfelst mit drei Walzen."},
    {"4 Walzen", kGMove, "Du würfelst mit vier Walzen."},
    {"5 Walzen", kGMove, "Du würfelst mit fünf Walzen."},
    {"Risiko", kGMove,
     "Ein Reaktionsspiel: Drückst du, während die Lampe leuchtet, wächst deine Zugzahl, über "
     "mehrere Stufen; drückst du im Dunkeln, ist alles weg. Stopp behält, was du hast."},
    {"Flugzeug", kGSpecial,
     "Du fliegst in eine Stadt aus einer Liste (Moskau erst, wenn der Osten offen ist). Dort gilt "
     "das Feld der Stadt wie nach einer Fahrt."},
    {"1 oder 2", kGMove, "Eine Walze entscheidet: Du fährst ein oder zwei Felder."},
    {"1 Feld", kGMove, "Du fährst genau ein Feld."},
    {"2 Felder", kGMove, "Du fährst genau zwei Felder."},
    {"3 Felder", kGMove, "Du fährst genau drei Felder."},
    {"4 Felder", kGMove, "Du fährst genau vier Felder."},
    {"5 Felder", kGMove, "Du fährst genau fünf Felder."},
    {"6 Felder", kGMove, "Du fährst genau sechs Felder."},
    {"Hau ab", kGSpecial, "Fährt Dr. Drago bei dir mit, schickst du ihn zu einem zufälligen Mitspieler."},
    {"Schneepflug", kGPassive,
     "Räumt Schnee, Pfützen und Geröll weg, wenn du auf der Straße daran stößt: Du wirst gefragt, "
     "ob du sie einsetzt (der Computer tut es von selbst). Die Karte wird dabei verbraucht."},
    {"Versicherung", kGPassive,
     "Schützt deine Grundstücke einmal vor Schäden durch Sturm, Dürre, Hochwasser, Erdbeben oder "
     "Vulkan. Gegen Nessie hilft sie nicht."},
    {"Nägel weg", kGPassive, "Räumt Nägel von der Straße, wenn du daran stößt: Du wirst gefragt, ob du sie einsetzt (der "
     "Computer tut es von selbst). Die Karte wird dabei verbraucht."},
    {"Nessie", kGPassive, "Schützt deine Grundstücke einmal vor dem Schaden, den Nessie anrichtet."},
    {"Verdoppeln", kGSpecial, "Die nächste Karte, die du spielst, bleibt auf deiner Hand."},
};

const ManualCard kEnglish[kManualCards] = {
    {"Christmas", kESpecial,
     "December only: with fewer than four other cards (after Double this one counts too) and cards left in the deck you receive the next event card as a gift, otherwise "
     "a sum of money (10,000 to 19,000, with inflation). In any other month it just costs your turn."},
    {"Sell", kEProperty, "Until the end of your turn you sell your properties in the town window for one and a half times their value."},
    {"Buy", kEProperty, "Until the end of your turn you buy free properties in the town window for three quarters of their value."},
    {"Gold", kEProperty, "Until the end of your turn you buy free properties in the town window at half price."},
    {"Platinum", kEProperty, "Until the end of your turn you buy free properties in the town window for a tenth of their value."},
    {"Rent", kEProperty,
     "In the town window you take over another player's property for twelve months. Meanwhile its "
     "income is yours; afterwards it goes back to the owner."},
    {"Take", kEProperty, "In the town window you take a property from another player without paying."},
    {"Purchase", kEProperty,
     "In the town window you buy a property from another player at its value; the money goes to the "
     "former owner. Free properties are bought as usual."},
    {"Credit", kEProperty,
     "In the town window you buy a free property even if your money does not cover it. You pay at "
     "the end of the year."},
    {"Taxes", kEMoney, "A player of your choice pays a tenth of his wealth (money and property value) in tax."},
    {"Account", kEMoney, "Every player's money is set to the average: the rich lose, the poor gain."},
    {"Debts", kEMoney,
     "If you are in debt, a player of your choice takes over your debts and your account is set to "
     "zero. Without debts nothing happens."},
    {"Zero", kEMoney, "Your account is set to zero. Useful when you are in debt."},
    {"No Steering", kEStatus, "The computer drives that player's next turn. Then you spin one reel."},
    {"Sugar", kEStatus, "Sugar in the tank: the player misses one turn. Then you spin one reel."},
    {"Block", kEStatus, "The player cannot play cards until the end of his next turn. Then you spin one reel."},
    {"Sleep", kEStatus, "The player oversleeps and misses one turn. Then you spin one reel."},
    {"Earthquake", kESpecial,
     "An earthquake hits the town you stand in: whoever owns property there without insurance loses "
     "it. Outside a town nothing happens."},
    {"Nails", kESpecial,
     "You scatter nails on a road a short way ahead, in a direction of your choice. They block the "
     "road for a few rounds; Clear Nails removes them. Then you spin one reel."},
    {"Goodbye", kEStatus, "A player of your choice (you too) is carried off to a random space out of sight."},
    {"Punch", kEStatus, "If another player stands on your space, you punch him four spaces away."},
    {"Conference", kESpecial, "All other players come to your space at once."},
    {"2 Reels", kEMove, "You spin two reels."},
    {"3 Reels", kEMove, "You spin three reels."},
    {"4 Reels", kEMove, "You spin four reels."},
    {"5 Reels", kEMove, "You spin five reels."},
    {"Gamble", kEMove,
     "A reaction game: press while the lamp is lit and your move grows, over several levels; press "
     "in the dark and it is all gone. Stop keeps what you have."},
    {"Flight", kESpecial,
     "You fly to a town from a list (Moscow only once the East is open). There the town's space "
     "counts as if you had driven there."},
    {"1 or 2", kEMove, "One reel decides: you move one or two spaces."},
    {"1 Space", kEMove, "You move exactly one space."},
    {"2 Spaces", kEMove, "You move exactly two spaces."},
    {"3 Spaces", kEMove, "You move exactly three spaces."},
    {"4 Spaces", kEMove, "You move exactly four spaces."},
    {"5 Spaces", kEMove, "You move exactly five spaces."},
    {"6 Spaces", kEMove, "You move exactly six spaces."},
    {"Push Off", kESpecial, "If Dr. Drago rides with you, you send him to a random other player."},
    {"Snowplough", kEPassive, "Clears snow, puddles and rocks when you run into them on the road: you are asked whether to "
     "use it (a computer player uses it by itself). The card is used up."},
    {"Insurance", kEPassive,
     "Protects your properties once against damage by storm, drought, flood, earthquake or volcano. "
     "It does not help against Nessie."},
    {"Clear Nails", kEPassive, "Clears nails from the road when you run into them: you are asked whether to use it (a computer "
     "player uses it by itself). The card is used up."},
    {"Nessie", kEPassive, "Protects your properties once against the damage Nessie does."},
    {"Double", kESpecial, "The next card you play stays in your hand."},
};

const std::vector<ManualEntry> kGermanFields = {
    {"Gewinn-Feld", "BLAU",
     "Endet dein Zug hier, bekommst du Geld. Der Betrag hängt vom Monat ab: im Sommer am meisten "
     "(im Juli 9.000 bis 12.000), im Winter wenig (im Januar 900 bis 1.200), jeweils mal Inflation."},
    {"Verlust-Feld", "ROT",
     "Endet dein Zug hier, musst du zahlen. Im Winter am meisten (im Januar 14.700 bis 20.250), im "
     "Sommer am wenigsten (im Juli 2.475 bis 4.050), jeweils mal Inflation."},
    {"Karten-Feld", "GELB",
     "Du ziehst die nächste Ereigniskarte. Mehr als acht Karten darfst du nicht halten; mit voller Hand "
     "legst du erst eine ab."},
    {"Karte kaufen", "LILA",
     "Ein Kartenladen: Du kaufst Karten zu ihrem Kartenwert und verkaufst deine für die Hälfte."},
    {"Stadt", "",
     "Im Stadtfenster kaufst und verkaufst du Grundstücke. Sie bringen jeden Monat Einnahmen; gehört "
     "dir eine ganze Stadt, verdoppeln sie sich."},
    {"Zielstadt", "",
     "Wer die Zielstadt mit dem letzten Schritt erreicht, bekommt 100.000 mal Inflation, und eine "
     "neue Etappe beginnt. Das Ziel der letzten Etappe (Master-Rallye) bringt 300.000 mal Inflation "
     "und beendet das Spiel."},
    {"Zugende", "",
     "Ein Feld wirkt nur, wenn dein Zug dort endet: Alle Schritte sind gefahren und du bestätigst "
     "mit Enter. Unterwegs passiert nichts. Mit dem Gegenpfeil nimmst du einen Schritt zurück."},
    {"Hindernisse", "",
     "Schnee, Pfützen, Geröll und Nägel sperren Straßen eine Zeit lang. Schneepflug und Nägel weg "
     "räumen sie, sonst musst du umkehren."},
    {"Osteuropa", "",
     "Grenzen sperren den Osten. Bei einem Ereignis öffnen sie sich für alle, sobald der Grundbesitz "
     "aller Spieler zusammen je nach Spielerzahl 10 bis 24 Prozent vom Wert des Westens übersteigt, oder ab dem 42. Spieljahr."},
    {"Aussichtspunkte", "",
     "Mit der Option Informationen zeigt Enter auf einem Aussichtspunkt seine Sehenswürdigkeit; "
     "danach fährst du weiter."},
};

const std::vector<ManualEntry> kEnglishFields = {
    {"Gain space", "BLAU",
     "If your move ends here you receive money. The sum depends on the month: highest in summer "
     "(9,000 to 12,000 in July), low in winter (900 to 1,200 in January), times inflation."},
    {"Loss space", "ROT",
     "If your move ends here you pay. Highest in winter (14,700 to 20,250 in January), lowest in "
     "summer (2,475 to 4,050 in July), times inflation."},
    {"Card space", "GELB",
     "You draw the next event card. You may not hold more than eight cards; with a full hand you "
     "discard one first."},
    {"Card shop", "LILA", "A card shop: you buy cards at their card value and sell yours for half."},
    {"Town", "",
     "In the town window you buy and sell properties. They bring income every month; owning a whole "
     "town doubles it."},
    {"Destination", "",
     "Whoever reaches the destination with the last step receives 100,000 times inflation, and a "
     "new stage begins. The destination of the last stage (Master Rally) pays 300,000 times "
     "inflation and ends the game."},
    {"End of move", "",
     "A space only counts where your move ends: all steps are driven and you confirm with Enter. "
     "Nothing happens on the way. The opposite arrow takes a step back."},
    {"Obstacles", "",
     "Snow, puddles, rocks and nails block roads for a while. Snowplough and Clear Nails remove them; "
     "otherwise you have to turn back."},
    {"Eastern Europe", "",
     "Border barriers close the East. At an event they open for everyone once the property of all "
     "players together exceeds 10 to 24 percent of the West's value (by the number of players), or from the 42nd game year."},
    {"Viewpoints", "",
     "With the Information option, Enter on a viewpoint shows its sight; then you drive on."},
};

const std::vector<ManualEntry> kGermanDrago = {
    {"Wer ihn hat", "",
     "Die erste Etappe fährt ohne ihn. Ab der zweiten steigt Dr. Drago zu Beginn jeder Etappe bei dem "
     "Spieler ein, der am weitesten von der erreichten Zielstadt entfernt ist (zur Master-Rallye beim reichsten Spieler, Geld und Grundstücke zusammen). Er handelt nach jeder "
     "Feldaktion seines Fahrers."},
    {"Übergabe", "",
     "Erreicht oder überholt ein Mitspieler das Feld, auf dem Dr. Drago steht, steigt er um. Kommt sein "
     "Fahrer auf ein Feld mit einem Mitspieler, fährt er bei diesem weiter. Ein Schritt zurück gibt "
     "ihn zurück. Die Karte Hau ab schickt ihn zu einem zufälligen Mitspieler."},
    {"Fahrrad", "",
     "Auf dem Fahrrad gibt er immer Geld deines Kontos aus, so viel, wie ein Gewinn-Feld im selben "
     "Monat bringt."},
    {"Raketenauto", "",
     "Die zweite Stufe: Er gibt Geld aus oder verschenkt es an den Ärmsten, zerreißt eine Karte, "
     "verschenkt ein Grundstück oder kauft eines überteuert. Geldbeträge: doppelt so viel wie ein "
     "Gewinn-Feld im selben Monat."},
    {"Zeppelin", "",
     "Ab dem siebten Spieljahr möglich: wie das Auto, dazu lässt er dich aussetzen; Geldbeträge "
     "viermal so viel wie ein Gewinn-Feld im selben Monat."},
    {"Verwandlung", "",
     "Nach vier bis sieben Zügen seines Fahrers wechselt er die Stufe: Fahrrad und Zeppelin werden "
     "zum Auto, das Auto wird zum Fahrrad oder ab dem siebten Spieljahr meist zum Zeppelin."},
};

const std::vector<ManualEntry> kEnglishDrago = {
    {"Who has him", "",
     "The first stage runs without him. From the second on, Dr. Drago boards at the start of each "
     "stage with the player farthest from the destination just reached (at the Master Rally with the richest player, money and property together). He acts after every space action of his "
     "driver."},
    {"Handing over", "",
     "If another player reaches or overtakes the space Dr. Drago stands on, he changes vehicles. If "
     "his driver reaches a space with another player, he rides on with that one. A step back returns "
     "him. The Push Off card sends him to a random other player."},
    {"Bicycle", "",
     "On the bicycle he always spends money from your account, as much as a gain space brings in the "
     "same month."},
    {"Rocket car", "",
     "The second stage: he spends money or gives it to the poorest player, tears up a card, gives a "
     "property away or buys one at a steep price. Sums: twice what a gain space brings in the same "
     "month."},
    {"Zeppelin", "",
     "Possible from the seventh game year: like the car, and he can make you miss a turn; sums four "
     "times what a gain space brings in the same month."},
    {"Transformation", "",
     "After four to seven turns of his driver he changes stage: bicycle and zeppelin become the car, "
     "the car becomes the bicycle or, from the seventh game year, mostly the zeppelin."},
};

const ManualLabels kGermanLabels{
    "Spielanleitung", {"Karten", "Felder", "Dr. Drago"},
    "Karten, Felder und Dr. Drago, wie sie diese Umsetzung spielt. Bilder aus deiner Installation.",
    "%d / %d"};

const ManualLabels kEnglishLabels{
    "Manual", {"Cards", "Spaces", "Dr. Drago"},
    "Cards, spaces and Dr. Drago as this port plays them. Pictures from your installation.",
    "%d / %d"};

} // namespace

const ManualCard& manualCard(int type, ManualLanguage language) {
    if (type < 0 || type >= kManualCards) type = 0;
    return (language == ManualLanguage::English ? kEnglish : kGerman)[type];
}

const std::vector<ManualEntry>& manualFields(ManualLanguage language) {
    return language == ManualLanguage::English ? kEnglishFields : kGermanFields;
}

const std::vector<ManualEntry>& manualDrago(ManualLanguage language) {
    return language == ManualLanguage::English ? kEnglishDrago : kGermanDrago;
}

const ManualLabels& manualLabels(ManualLanguage language) {
    return language == ManualLanguage::English ? kEnglishLabels : kGermanLabels;
}

} // namespace dtvr
