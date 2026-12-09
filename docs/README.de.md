# Critter Band (Deutsch)

Sing, summ oder beatboxe ins Mikrofon – deine DAW spielt es. Ein eigenständiges Windows-Programm, das neben
FL Studio läuft und sich dort wie ein MIDI-Keyboard verhält. Es hat drei
Tiere, jedes mit einer Rolle, jedes mit den Modi **Live** und **Edit Mode** (DE „Bearbeiten“; der Modus gilt für alle
Tiere). Im Edit Mode setzt man Noten von Hand (Klick in die Piano-Roll bzw. die Drum-Spuren, mit Undo) und kann
weiterhin aufnehmen; gesetzte Noten laufen wie aufgenommene in Wiedergabe und MIDI-Ausgabe.
Einstellungen liegen in `%APPDATA%\Faderhaus\Critter Band\` und werden beim ersten Start aus der Vorversion übernommen.

| Tier | Rolle | MIDI |
|---|---|---|
| **Hummingbird** (Kolibri) | Lead / Melodie: die gesungene Tonhöhe, optional eingerastet auf die Tonart (Retune in ms) | Kanal 1 |
| **Bee** (Biene) | Akkorde: zu jeder gesungenen Note ein Stufenakkord (3 oder 4 Töne inkl. Melodie, unter der Melodie); Palette „Tonart \| Alle“ hält einen Akkord | Kanal 2 |
| **Frog** (Frosch) | Drums: Beatbox wird Kick, Snare, Hi-Hat (36 · 38 · 42 wie GM/FPC, änderbar), mit Einlernen (jeden Laut 4×) | Kanal 10 |

- **Tonart:** Grundton und Tonleiter (Dur, Moll, Dorisch, Phrygisch, Lydisch, Mixolydisch, Harm. Moll, Dur- und
  Moll-Pentatonik, Chromatisch) gelten für alle Tiere.
- **Mikrofon:** Mikro-Knopf in der Kopfzeile (mit Pegel-LED). Das Popover zeigt den Pegel mit den Schwellen für
  Singen und Beatbox und kalibriert kurz: 2 s still sein, dann 3 s singen oder beatboxen. Daraus werden
  Empfindlichkeit (Singen, Beatbox) und Stimmlage gesetzt und gespeichert. Von Hand: Stimmlage, Empfindlichkeit,
  Ruhe, Beatbox-Empfindlichkeit und -Dynamik. Gilt für alle Tiere.
- **Instrumente:** Jedes Tier hat sein eigenes Instrument und seine eigene Lautstärke (eingebaut: Flöte,
  Waben-Pad, Teich-Kit; oder ein VST3). Klick auf den Instrument-Knopf in der Kopfzeile: Liste, „Nach VST3 suchen“,
  „Datei laden“, Fenster des Instruments (Symbol in der aktiven Zeile), Lautstärke.
- **Aufnehmen:** Hummingbird nimmt die Melodie auf (Noten rasten beim Analysieren auf die Tonart ein), Bee erzeugt
  von selbst einen Akkord pro gesungener Note (Akkordleiste über der Piano-Roll, Editor rechts: Grundton,
  Art, „Nur Tonart“, Löschen), Frog nimmt Beatbox als Drum-Spur auf (32 Schritte im 1/16-Raster, Klick setzt oder
  löscht). „In die DAW“ zieht alles als MIDI ins Projekt (Melodie Kanal 1, Akkorde Kanal 2, Drums Kanal 10).

## MIDI-Ausgang „Critter Band“

Critter Band legt über **Windows MIDI Services** (Windows 11 25H2 und neuer, ohne Zusatztreiber) einen eigenen
MIDI-Port **„Critter Band“** an (in der Vorversion hieß er „Hummingbird“). FL Studio und jedes andere Programm sehen
ihn als MIDI-Eingang. Die nötige Microsoft-Bibliothek `Windows.Devices.Midi2.dll` liegt neben `Critter Band.exe`
(NuGet-Paket, MIT-Lizenz), es muss nichts installiert werden. Statt des eigenen Ports kann man in den Einstellungen
(Zahnrad oben rechts) auch jeden vorhandenen MIDI-Ausgang wählen, z.B. einen loopMIDI-Port.

> **Nach dem Update auf Critter Band:** In FL Studio unter **Options → MIDI settings → Input** den neuen Eingang
> **„Critter Band“** aktivieren (Enable). Der alte Eingang „Hummingbird“ bekommt keine Noten mehr.

> **Bekannter Windows-Fehler (Stand Nov. 2026):** Schließt ein Programm ein virtuelles MIDI-Gerät, kann sich der
> Windows-MIDI-Dienst aufhängen (microsoft/MIDI #1047, #1236, #1348). Microsoft verteilt die Korrektur ab Ende
> November 2026 (bis zu 45 Tage). Hängt es („Öffne MIDI-Ausgang …“ bleibt stehen): Windows neu starten oder in
> einer Admin-PowerShell `Stop-Process -Name midisrv -Force; Start-Service midisrv` – oder vorübergehend loopMIDI wählen.

## In FL Studio benutzen

1. **Critter Band.exe** starten. Beim ersten Start in den Einstellungen (Zahnrad oben rechts) Mikrofon und
   Audio-Gerät wählen. Der MIDI-Ausgang steht auf „Critter Band“; davor zeigt ein Punkt, ob er offen ist.
2. FL Studio: **Options → MIDI settings → Input**. Dort erscheint **Critter Band**. Anklicken, **Enable** einschalten,
   Controller type „(generic controller)“.
3. Im Channel Rack ein Instrument wählen (z.B. FL Keys) und beim **Hummingbird** singen: die Melodie spielt das
   gewählte Instrument.
4. **Bee:** „Live“ einschalten, dann kommt zu jedem Ton ein Akkord auf Kanal 2. Damit er ein eigenes Instrument
   spielt, in FL die Kanal-Zuordnung (*MIDI settings → Input → Port*) nutzen – oder Melodie- und Akkord-Kanal in
   den Einstellungen gleich setzen, dann spielt das gewählte Instrument beides.
5. **Frog:** im Channel Rack **FPC** (oder ein anderes Drum-Instrument) auswählen und beatboxen.
6. Aufnehmen in FL wie mit einem Keyboard (Record, „Notes“).

„In der App hören“ (Einstellungen) lässt Critter Band selbst mitspielen (die Instrumente der Tiere). Meist aus, weil
FL den Klang macht. Im Edit Mode hört man die Instrumente beim Vorhören immer.

### Piano-Roll

| Aktion | Bedienung |
|---|---|
| Note setzen | Klick ins Leere (am Raster), dabei nach rechts ziehen = Länge |
| Note wählen / mehrere | Klick auf die Note, Umschalt+Klick, Umschalt/Strg + Rahmen ziehen, Strg+A |
| Verschieben | ziehen (Zeit am Raster, Tonhöhe in Halbtönen) |
| Länge ändern | rechten Rand ziehen |
| Löschen | Doppelklick, Rechtsklick oder Entf |
| Radiergummi | rechte Maustaste gedrückt halten und über Noten fahren (ein Undo-Schritt) |
| Transponieren | Pfeil hoch/runter (Umschalt = Oktave) |
| Rückgängig / Wiederholen | Strg+Z / Strg+Y |
| Zoom / Scrollen | Strg+Mausrad / Mausrad, Umschalt = seitlich, Alt = Zeilenhöhe |
| Startpunkt fürs Abspielen | ins Lineal klicken |
| Akkord wählen (Bee) | Block in der Akkordleiste oder gelben Akkordton anklicken (noch einmal = abwählen) |

Notennamen nach FL-Studio-Konvention: MIDI 36 = C3, 60 = C5 (Deutsch H, Englisch B).

Drum-Spuren (Frog): Klick ins Leere setzt einen Treffer, Ziehen verschiebt ihn, Rechtsklick oder Doppelklick löscht;
rechte Maustaste gedrückt ziehen radiert alle Treffer auf dem Weg.

### Werkzeugleiste „Edit Mode“

- **Transport:** Aufnehmen, Abspielen/Pause, **Einzähler** (ein Takt vor der Aufnahme, Start genau auf dem
  Taktanfang) und **Metronom** (Klick beim Aufnehmen und Abspielen, erster Schlag betont).
- **Tempo:** gilt für alle Tiere und wird mit den Einstellungen gespeichert. In der DAW kommt es vom Projekt. Der
  Tempo-Knopf zeigt den Wert; ein Klick öffnet ein kleines Feld zum Eintippen (20–300 BPM, Komma oder Punkt, Enter
  übernimmt, Esc bricht ab, Pfeiltasten ±1), mit − / + und **Tap**. Ein Klick daneben schließt es. Ein geändertes
  Tempo streckt das Raster, die Noten bleiben zeitlich an deinem Gesang.
- **Werkzeuge:** Hummingbird und Bee: Raster, Quantisieren, Auf Tonart, **Tonart finden** (schlägt passende Tonarten
  zu den Noten vor; ein Klick übernimmt sie für das ganze Projekt und lässt die Noten einrasten). Frog: Raster, Quantisieren.
- **Bee:** Akkorde entstehen von selbst, nach der Aufnahme und sobald man eine Note setzt (gelöschte oder verschobene
  Noten nehmen ihren Akkord mit). Die Tonzahl 3 | 4 steht rechts im Akkord-Editor. Gelbe Akkordtöne lassen sich einzeln
  hoch/runter ziehen, rasten in die Tonart ein, und die Akkordleiste nennt den neuen Akkord.
- **In die DAW:** ziehen = MIDI-Datei ins Projekt, Klick = speichern.
- **Regler-Symbol** (rechts, Hummingbird und Bee): Analyse-Einstellungen (kürzeste Note, Stille-Schwelle,
  Silbentrennung, Stimmungsausgleich, Taktart, Stimme beim Abspielen) mit „Neu analysieren“.

Bauen, Tests und Lizenz: siehe [README.md](../README.md) (Englisch).
