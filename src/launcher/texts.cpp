// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The core's own messages. The key is the English text, so a missing translation is still readable.
#include "re/launcher/launcher.h"

namespace re::launcher {

Texts::Texts() {
    static const char* const kGerman[][2] = {
        {"%1: line breaks are not allowed.", "%1: Zeilenumbrüche sind nicht erlaubt."},
        {"%1: \"%2\" is not a number.", "%1: „%2“ ist keine Zahl."},
        {"%1: \"%2\" is out of range (%3).", "%1: „%2“ liegt außerhalb des Bereichs (%3)."},
        {"%1: \"%2\" is not one of the choices.", "%1: „%2“ steht nicht zur Auswahl."},
        {"%1: too long.", "%1: zu lang."},
        {"%1: these characters are not allowed: %3", "%1: diese Zeichen sind nicht erlaubt: %3"},
        {"%1: quotation marks are not allowed.", "%1: Anführungszeichen sind nicht erlaubt."},
        {"%1: at most %3 keys.", "%1: höchstens %3 Tasten."},
        {"%1: no key is called \"%3\".", "%1: eine Taste „%3“ gibt es nicht."},
        {"%1: \"%2\" is not a size (width x height).", "%1: „%2“ ist keine Größe (Breite x Höhe)."},
        {"%1: \"%2\" has characters the game cannot read.",
         "%1: „%2“ enthält Zeichen, die das Spiel nicht lesen kann."},
        {"The game cannot read this path: %1", "Das Spiel kann diesen Pfad nicht lesen: %1"},
        {"The game program is missing: %1", "Das Spielprogramm fehlt: %1"},
        {"The game could not be started: %1", "Das Spiel konnte nicht gestartet werden: %1"},
        {"The game did not end in time.", "Das Spiel wurde nicht rechtzeitig beendet."},
        {"No game folder selected.", "Kein Spielordner gewählt."},
        {"This folder does not exist: %1", "Diesen Ordner gibt es nicht: %1"},
        {"Ready to play.", "Bereit zum Spielen."},
        {"Could not save %1.", "%1 konnte nicht gespeichert werden."},
        {"Saved to %1 instead.", "Stattdessen in %1 gespeichert."},
        {"Save the changes?", "Änderungen speichern?"},
        {"Save", "Speichern"},
        {"Discard", "Verwerfen"},
        {"Cancel", "Abbrechen"},
        {"Overwrite", "Überschreiben"},
        {"The mod folder \"%1\" already exists. Overwrite?", "Der Mod-Ordner „%1“ ist schon da. Überschreiben?"},
        {"The mod could not be installed: %1", "Der Mod konnte nicht installiert werden: %1"},
        {"Mod installed: %1", "Mod installiert: %1"},
        {"Mod \"%1\": %2", "Mod „%1“: %2"},
        {"%1 is used twice: %2 and %3.", "%1 ist doppelt belegt: %2 und %3."},
        {"Unknown switch: %1", "Unbekannter Schalter: %1"},
        {"Unknown setting: %1", "Unbekannte Einstellung: %1"},
        {"%1 needs a value.", "%1 braucht einen Wert."},
        // re/launcher/performance.h
        {"Performance display", "Leistungsanzeige"},
        {"Corner of the display", "Ecke der Anzeige"},
        {"Off", "Aus"},
        {"Small", "Klein"},
        {"Detailed", "Ausführlich"},
        {"Top left", "Oben links"},
        {"Top right", "Oben rechts"},
        {"Bottom left", "Unten links"},
        {"Bottom right", "Unten rechts"},
        {"The display is off", "Die Anzeige ist aus"},
        {"Frames per second and latency. Ctrl+F11 switches it in the game.",
         "Bilder pro Sekunde und Latenz. Strg+F11 schaltet sie im Spiel um."},
        {"Match report", "Spielbericht"},
        {"Send an anonymous match report", "Anonymen Spielbericht senden"},
        {"Help us find problems: after a network game, send a small anonymous report (ping, lost packets, how the "
         "game ended). Off unless you tick it.",
         "Hilf uns, Fehler zu finden: Nach einem Netzwerkspiel wird ein kleiner anonymer Bericht gesendet (Ping, "
         "verlorene Pakete, wie das Spiel endete). Aus, solange du es nicht ankreuzt."},
        {"This is what a report looks like", "So sieht ein Bericht aus"},
        {"What we collect and why", "Was wir erfassen und warum"},
    };
    for (const auto& pair : kGerman) add("de", pair[0], pair[1]);
}

void Texts::add(const std::string& lang, const std::string& english, const std::string& translated) {
    texts_[lang][english] = translated;
}

std::string Texts::operator()(const std::string& english) const {
    const auto lang = texts_.find(language);
    if (lang == texts_.end()) return english;
    const auto found = lang->second.find(english);
    return found == lang->second.end() ? english : found->second;
}

}  // namespace re::launcher
