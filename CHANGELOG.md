# Wijzigingen

Nieuwe functies en verbeteringen per versie. Installatiepakketten staan bij de
[releases](https://github.com/rene-timmermans/SignalSquirrel/releases).

## [1.4.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.4.0) (28 december 2026)

Het live spectrum van een Wi-Spy laat nu zien wat er echt in de lucht gebeurt, op dit moment en in het afgelopen uur.

- **Dichtheid.** Kleuren tonen hoeveel van de tijd een signaal aanwezig is, van donkerblauw (zelden) tot rood (de helft van de tijd of meer). **Huidig**, **Gemiddeld**, **Maximum** en **Dichtheid** zet je los van elkaar aan en uit.
- **Terugkijken.** Een strook naast de grafiek toont alles van het laatste uur. Sleep erin om een eerder moment te bekijken terwijl het meten doorgaat, en kies een **Tijdvak** van 30 seconden tot een uur.
- **Bezetting.** Een nieuw tabblad toont per frequentie hoeveel van de tijd die in gebruik is, vanaf een drempel die je zelf instelt.
- **Signaalvormen.** Vergelijk een signaal met voorbeelden van bekende zenders, zoals Bluetooth, Zigbee en een magnetron, of maak met **Nieuwe vorm** een eigen voorbeeld van een deel van de grafiek.
- **Netwerken kiezen.** Vink aan welke netwerken in de grafiek komen. Onder de grafiek staan naar keuze frequenties, wifikanalen of Zigbee-kanalen.
- **Getest met een echte Wi-Spy.** Het live spectrum werkt met een Wi-Spy DBx3, in 2,4 en 5 GHz.

## [1.3.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.3.0) (23 december 2026)

Plattegronden laad je nu rechtstreeks uit een pdf-bestand, en de nieuwe pagina Spectrum laat zien hoe druk het echt is in de lucht.

- **Pdf als plattegrond.** **Plattegrond laden** opent nu ook pdf-bestanden, scherp genoeg om de ruimtenamen op een bouwtekening te lezen. Heeft het bestand meer pagina's, bijvoorbeeld één per verdieping, dan kies je de juiste uit een venster met voorbeelden.
- **Nieuwe pagina Spectrum.** Je ziet per kanaal hoeveel van de tijd het bezet is, met het verloop over de laatste scans. De pagina wijst op drukte die niet als wifi te herkennen is en op een hoge ruisvloer: mogelijke storing door andere apparaten.
- **Live spectrum met een Wi-Spy.** Met een USB-spectrumanalyzer van MetaGeek zie je het huidige, gemiddelde en maximale signaal, met de gevonden netwerken eroverheen. Dit onderdeel is getest met gesimuleerde apparaten, nog niet met een echte Wi-Spy.

## [1.2.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.2.0) (23 december 2026)

Metingen van verschillende plekken blijven nu gescheiden, en SignalSquirrel controleert bestanden en antwoorden uit het netwerk strenger.

- **De opgeslagen Tijdgrafiek blijft zoals hij was.** Het uur dat met een survey is opgeslagen, loopt niet meer door nieuwe scans heen. **Hervatten**, **Nieuw** en **Openen** beginnen met een lege grafiek.
- **Grote en beschadigde plattegronden.** Een plattegrond van meer dan 50 megapixel wordt verkleind, zodat de survey altijd weer opengaat. Is de plattegrond in een bestand beschadigd, dan krijg je een waarschuwing en blijft het origineel behouden.
- **Apparaten scannen wanneer jij wilt.** **Scannen bij openen** is uit te zetten voor netwerken waar een scan van alle adressen niet gewenst is.
- **Veiliger omgaan met invoer.** Surveybestanden, netwerknamen en antwoorden van apparaten worden strenger gecontroleerd. Formules in een CSV-export worden onschadelijk gemaakt.
- **Minder kans op vergissingen.** Del verwijdert alleen nog een meetpunt als de pagina **Sitesurvey** openstaat, en **Openen** vraagt eerst om het bestand en daarna pas naar niet-opgeslagen wijzigingen.
- **Windows-installatie laat andere bestanden met rust.** Het installatieprogramma weigert een map met andere bestanden en neemt .ssq niet over van een ander programma.

## [1.1.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.1.0) (13 december 2026)

SignalSquirrel is er nu ook voor Windows 10 en 11.

- **Installatieprogramma zonder beheerdersrechten.** Het opent .ssq-bestanden met een dubbelklik.
- **Alle pagina’s werken op Windows.** Sitesurvey, heatmaps, netwerken, kanalen, apparaten, snelheidstest en roaming.
- **Verborgen wifinetwerken.** Houdt Windows de wifinetwerken verborgen, dan opent de melding met één klik de locatie-instellingen.

Windows: het programma is (nog) niet digitaal ondertekend; SmartScreen kan daarom bij de eerste start waarschuwen.

## [1.0.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.0.0) (11 december 2026)

De eerste stabiele versie.

- **Surveys en instellingen blijven bruikbaar.** Surveys van elke eerdere versie gaan open, en instellingen en de geschiedenis van de snelheidstest blijven bij een update bewaard; elke 1.x houdt dat zo.
- **De snelheidstest houdt rekening met de testserver.** Na een antwoord ‘te veel verzoeken’ telt **Test starten** de wachttijd af die de server vraagt. Vanaf vijf Cloudflare-tests in een uur waarschuwt de pagina, en voor een survey raadt hij je eigen LibreSpeed-server aan.
- **Toetsenbord en schermlezer.** Elke pagina werkt met het toetsenbord en een schermlezer leest de grafieken voor.
- **De Tijdgrafiek gaat mee met een survey.** De geschiedenis van de snelheidstest kun je als CSV exporteren.
- **Voorbeeldsurvey bij de eerste start.** Een verzonnen kantoor, zodat je meteen ziet hoe het werkt.

## [0.5.1](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.5.1) (8 december 2026)

Een robuustere snelheidstest en tijdgrafiek.

- **De snelheidstest is begrensd.** Hij verstuurt hoogstens ongeveer 300 MB per test, leest niet meer onbeperkt wat een server terugstuurt en weigert compressie en doorverwijzingen.
- **Een mislukte verbinding is een fout.** De snelheidstest meldt die als fout in plaats van als een te lage uitslag.
- **Tijdens de test wordt niet gescand**, en **Via** toont de interface richting de testserver.
- **De tijdgrafiek blijft vlot** bij heel veel access points en verspringt niet meer als de klok wordt verzet.
- **Info over SignalSquirrel is een eenvoudig venster**, zoals in de zusterprogramma’s.

## [0.5.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.5.0) (7 december 2026)

Nieuwe pagina’s en nauwkeurigere metingen.

- **Nieuwe pagina’s Tijdgrafiek en Snelheidstest.**
- **Kanaalbeoordeling met sterren** op de pagina **Kanalen**.
- **Een meting gebruikt altijd een verse scan.** Dat is nu altijd een scan die na je klik begon, niet een scan die NetworkManager al aan het doen was en die deels op de vorige plek is opgenomen.
- **Zonder NetworkManager wacht een scan op een scan die al loopt**, in plaats van te mislukken.

## [0.4.3](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.4.3) (5 december 2026)

Verbeteringen na een tweede codereview.

- **Roams worden nauwkeuriger herkend.**
- **De heatmap telt een access point met meerdere banden of SSID’s nog maar één keer.**
- **Een wifi-adapter die je insteekt of verwijdert, wordt gevolgd.**
- **Meettijden kloppen ook in een andere tijdzone.**
- **Netwerknamen worden nooit als opmaak getoond.**

## [0.4.2](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.4.2) (5 december 2026)

Verbeteringen na een codereview.

- **Geen spreadsheetformules meer in een CSV-export.** Netwerknamen kunnen er geen formules meer in brengen.
- **Netwerknamen met vreemde tekens en verborgen netwerken** worden goed afgehandeld.
- **Wifi 7 op 320 MHz** wordt met de echte breedte getoond.
- **De dekkingsdiagnose telt ook de plekken waar het netwerk helemaal niet ontvangen wordt.**
- **Opslaan en exporteren vragen voordat een bestaand bestand wordt vervangen.**

## [0.4.1](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.4.1) (3 december 2026)

Aparte pakketten voor Arch, Manjaro en SteamOS, zodat SignalSquirrel op elk daarvan start.

- **Eigen installatiepakketten voor volledig bijgewerkt Arch, Manjaro stable en SteamOS 3.9.5 en nieuwer (3.9-tak).** Het SteamOS-pakket is gebouwd tegen Qt 6.11.1 van Valve, zodat de startfout `Qt_6.12 not found` van het oorspronkelijke Arch-pakket wegblijft.
- **Een niet-passend Arch-pakket wordt geweigerd.** De afhankelijkheden leggen de bibliotheekversies vast waarmee het programma is gebouwd, zodat een incompatibel pakket wordt geweigerd voordat het de werkende versie vervangt.

## [0.4.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.4.0) (2 december 2026)

Twee nieuwe tabbladen: hoe goed is je verbinding, en wie zit er nog meer op je netwerk?

- **Analyse geeft je verbinding een score van 0 tot 100.** Met deelscores voor signaal, snelheid, kanaal en beveiliging, en daaronder in gewone taal wat goed is en wat beter kan: de wifigeneratie van je laptop tegenover die van het access point, herhaalde frames, kanaalbezetting en overlappende access points, een betere band of een sterker access point van hetzelfde netwerk, en welke van 802.11k, 802.11v en 802.11r het access point ondersteunt. De snelheid wordt vergeleken met wat je eigen verbinding kan (MCS, spatial streams en kanaalbreedte). **Hoe wordt dit berekend?** opent de uitleg in het handboek.
- **Apparaten laat zien wie er op je netwerk zit.** Telefoons, computers, printers, tv’s, camera’s en andere apparaten, met naam, IP-adres, soort, fabrikant en MAC-adres. Zonder beheerdersrechten, via ARP, NetBIOS, mDNS (Bonjour) en reverse DNS. De scan loopt als je het tabblad voor het eerst opent en daarna op verzoek.
- **Hoofdstukken over beide tabbladen in het handboek**, in het Nederlands en het Engels.
- **Afgeschermde netwerken.** Gastnetwerken en veel bedrijfsnetwerken schermen apparaten van elkaar af; **Apparaten** toont daar alleen de router en je eigen computer. Scan alleen netwerken die je beheert of mag onderzoeken; sommige beveiligingssystemen melden een scan van het hele subnet.

## [0.3.1](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.3.1) (2 december 2026)

SignalSquirrel start nu op het tabblad Netwerken en houdt de panelen van de sitesurvey vast.

- **Netwerken is het eerste tabblad.** SignalSquirrel start erop, zodat je ook zonder plattegrond meteen iets ziet. Bij het laden van een plattegrond, het openen van een survey of het aanzetten van de **Meetmodus** ga je vanzelf naar **Sitesurvey**.
- **Wat is dit? staat niet meer in het menu Help.** Het deed nergens iets.
- **De panelen Heatmap en Meetpunten blijven bewaard.** Ze bleven na een herstart weg als je SignalSquirrel op een ander tabblad dan **Sitesurvey** had afgesloten. Panelen die daardoor verdwenen waren, komen bij de eerste start van deze versie terug.

## [0.3.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.3.0) (2 december 2026)

SignalSquirrel is nu volledig in het Nederlands, met een eigen handboek.

- **Volledig in het Nederlands.** Kies onder **Instellingen → Taal** tussen de taal van je bureaublad, English en Nederlands. SignalSquirrel start opnieuw en alles in het venster, ook de menu’s en dialoogvensters, volgt de keuze. Je geopende survey gaat gewoon weer open.
- **Handboek (F1) in het Nederlands en het Engels.** In een los venster met zoeken (alle treffers gemarkeerd), een klikbare inhoudsopgave en de knoppen **Inhoud**, **Vorige** en **Volgende**. Elke functie en elke menu-opdracht staat erin.
- **Gesloten panelen terughalen.** Via **Beeld → Heatmappaneel tonen** of **Meetpuntenpaneel tonen**.
- **Nederlandse naam en omschrijving** in het menu en in Discover.
- **Menu Help opgeschoond.** **Bug rapporteren** en **Doneren** staan er niet meer in.
- **De knop Passend in pagina staat weer in de werkbalk.**

## [0.2.1](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.2.1) (2 december 2026)

Een eigen programma-icoon en installatiepakketten.

- **Programma-icoon.** Geïnstalleerd in het hicolor-thema (16 tot 512 px) en te zien in het venster, het infovenster en de starter.
- **Pakketten voor Arch Linux, Debian 13, Ubuntu 26.04 LTS en Fedora 45.**
- **Eigen bestandstype voor surveys.** Het MIME-type `application/x-signalsquirrel` voor `.ssq`-bestanden.
- **Licentiebestand.** SignalSquirrel is vrije software onder GPL-3.0-or-later.

## [0.2.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.2.0) (1 december 2026)

De eerste uitgave met een versienummer: sitesurvey met heatmaps, netwerken, kanalen, roaming en diagnose.

- **Sitesurvey op een plattegrond met heatmaps.** Sterkste signaal, op één na sterkste signaal, overlap van access points, één enkele BSSID en het signaal van de verbinding.
- **Tabel Netwerken.** Per BSSID ondersteuning van 802.11k, 802.11v en 802.11r, het mobility domain, de BSS-belasting en de PHY-standaard.
- **Kanalen als spectrumgrafiek.** Met advies voor een vrij kanaal per band en kanaalbreedte (2,4 GHz: 1/6/11, 6 GHz: PSC-kanalen, DFS gemarkeerd).
- **Roamingmonitor op basis van nl80211-events.** Roammethode (open, SAE, FT), duur, harde roams en sticky clients.
- **Diagnose.** Consistentie van k/v/r per SSID, verkeerd ingestelde FT, meerdere mobility domains, dekking, roamingoverlap, trage roams en pingpong-roaming.
- **Fouten uit eerdere builds opgelost.** Pingpong-roaming werd nooit herkend; een roamduur kon negatief worden na een terugsprong van de klok (de duur gebruikt nu een monotone klok); waarden buiten bereik in surveybestanden gaven onvoorspelbaar gedrag (bestanden worden nu bij openen gecontroleerd); korte nl80211-attributen werden te ver gelezen; het geheugen van de roamingmonitor groeide bij lange sessies; de SSID ontbrak als de driver hem niet in GET_INTERFACE meldt; elke roam via mac80211 werd als harde roam ingedeeld; het mobility domain stond in omgekeerde bytevolgorde.
- **Nieuw surveyformaat, versie 2.** Bestanden van versie 1 worden bij openen omgezet; bestanden die 0.2.0 opslaat, gaan niet open in oudere builds.
