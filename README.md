# SignalSquirrel

**Nederlands** · [English](README.en.md)

<img src="icons/256-apps-com.infodatek.signalsquirrel.png" width="64" alt="SignalSquirrel-icoon">

Wifi-sitesurvey voor Linux (KDE Plasma) en Windows. Loop met je laptop door een gebouw, klik op de plattegrond waar
je staat en zie meteen waar de dekking goed is, welke kanalen vrij zijn en hoe soepel je verbinding van het
ene access point naar het andere roamt, met 802.11k, 802.11v en 802.11r.

![Heatmap van een sitesurvey op een plattegrond](docs/screenshots/site-survey.png)

[Netwerken](docs/screenshots/networks.png) · [Kanalen](docs/screenshots/channels.png) ·
[Spectrum](docs/screenshots/spectrum.png) · [Snelheidstest](docs/screenshots/speed-test.png)

Het kantoor, de netwerken en alle meetwaarden in deze afbeeldingen zijn fictief.

Het kantoor, de netwerken en alle meetwaarden in deze afbeeldingen zijn fictief.

## Wat het kan

**Sitesurvey**
- Laad een plattegrond (een pdf-bestand of elke gangbare afbeelding, zoals een scan of een foto van het
  ontruimingsplan), zet de meetmodus aan en klik waar je staat. Elke klik doet een scan en legt elk
  ontvangen access point vast, plus je eigen verbinding.
- Meetpunten met een eigen kleur naar hun waarde; per punt zie je alles wat daar gemeten is, met het
  access point waarmee je verbonden was vetgedrukt. Punten verwijder je met Del of met de rechtermuisknop.
- Zoomen met Ctrl en het muiswiel, schuiven door te slepen.

**Heatmaps**
- Vijf weergaven: signaalsterkte van het beste access point (de dekking), de roamingkandidaat (het op één
  na beste access point), AP-overlap boven een drempel, het bereik van één access point en het signaal van
  je eigen verbinding.
- Te filteren op netwerk en band (2,4, 5 of 6 GHz), met een instelbare drempel, ondoorzichtigheid en
  spreiding, en waarden bij de punten.
- Exporteren als PNG met legenda, voor een rapport.

**Netwerken**
- Alle access points om je heen, met band, kanaal, kanaalbreedte, signaal, beveiliging (met de AKM-suites),
  802.11k (neighbor report), 802.11v (BSS Transition Management), 802.11r (via de lucht of via DS),
  mobility domain, het aantal clients en de kanaalbezetting, en de wifistandaard tot en met Wi-Fi 7.
- Filteren op SSID, BSSID, kanaal of beveiliging; dubbelklik op een access point om zijn bereik op de
  heatmap te zien.

**Analyse**
- Een score van 0 tot 100 voor de verbinding die je nu hebt, met deelscores voor signaal, snelheid,
  kanaal en beveiliging, en in gewone taal wat goed is en wat beter kan.
- De snelheid wordt vergeleken met wat je verbinding zelf kan (wifigeneratie, MCS, spatial streams en
  kanaalbreedte), en je ziet het bij een sterker access point waar je laptop niet naar overstapt, bij
  een betere band van hetzelfde netwerk, bij veel herhaalde frames en bij ontbrekende 802.11k/v/r.

**Apparaten**
- Wie zit er nog meer op je netwerk: telefoons, computers, printers, tv's, camera's en meer, met
  IP-adres, naam, fabrikant en soort apparaat.
- Zonder beheerdersrechten: ARP, NetBIOS, mDNS (Bonjour) en reverse DNS.

**Kanalen**
- Een spectrumgrafiek per band, zoals in een wifi-analyzer-app: elk netwerk getekend over de frequenties
  die zijn (brede) kanaal echt beslaat, zo hoog als zijn signaal, met een eigen kleur per SSID.
- Advies voor de minst gebruikte kanalen bij de kanaalbreedte die je wilt gebruiken. In 2,4 GHz alleen 1, 6
  en 11, in 6 GHz alleen de preferred scanning channels; DFS-kanalen worden gemarkeerd.
- Kanaalbeoordeling naast de grafiek: elk kanaal met 0 tot 10 sterren, het aantal access points en de storing.

**Spectrum**
- Hoeveel van de tijd elk kanaal echt bezet is, met het verloop over de laatste scans eronder.
- Wijst op drukte die niet als wifi is te herkennen en op een hoge ruisvloer: mogelijke storing door andere apparaten.
- Gebruikt de metingen van je adapter als de Linux-driver die doorgeeft, en anders de drukte die access points zelf melden.
- Met een Wi-Spy (USB-spectrumanalyzer van MetaGeek) het echte spectrum, live: huidig, gemiddeld en maximaal
  signaal, het verloop in de tijd en de gevonden netwerken eroverheen.

**Tijdgrafiek**
- Het signaal van elk access point in een band over de laatste minuten tot een uur, een lijn per access point.
  Zolang de pagina open staat, scant SignalSquirrel elke 5 seconden; pauzeren zet de grafiek stil.

**Snelheidstest**
- Download, upload, ping en jitter, tegen Cloudflare of je eigen LibreSpeed-server (bijvoorbeeld op het LAN,
  om alleen de wifi te meten). Elk resultaat wordt bewaard met de SSID, het kanaal en het signaal van dat moment.
  De test draait alleen als je op Start klikt.

**Roaming**
- Live signaalgrafiek van je verbinding, met elke roam erin gemarkeerd.
- Elke roam vastgelegd uit de gebeurtenissen van de Linux-kernel: van welk naar welk access point, de
  methode (volledige authenticatie, Fast Transition, SAE of FILS), de duur, de tijd tot de verbinding weer
  data kon versturen, en het signaal vooraf en achteraf. Harde roams en mislukte roams vallen op.
- Waarschuwing voor sticky clients: je laptop blijft hangen aan een zwak access point terwijl een veel
  sterker access point van hetzelfde netwerk in de buurt is.
- Alle ruwe MLME-gebeurtenissen, en exporteren als CSV.

**Diagnose**
- Een lijst met bevindingen per netwerk: 802.11k/v/r niet op elk access point gelijk ingesteld, een
  onvolledige 802.11r-configuratie, meerdere mobility domains, gemengde beveiliging, een druk kanaal,
  zwakke dekking, weinig roamingoverlap, trage, harde of mislukte roams, pingpong-roaming en sticky clients.

**Bestanden**
- Surveys bewaar je als .ssq-bestand, met de plattegrond erin; dubbelklik om er een te openen. Metingen en
  het roaminglogboek exporteer je als CSV.

**Hulp**
- Uitgebreide handleiding in het Nederlands en het Engels (F1), met elke functie en elke menu-opdracht.
  Genummerde hoofdstukken, een klikbare inhoudsopgave, zoeken met markering van alle treffers en de
  knoppen Inhoud, Vorige en Volgende; het venster blijft naast je werk open.

**Werkplek**
- Ziet eruit en werkt als elke andere KDE-toepassing: Breeze-iconen, je eigen kleurenschema, werkbalken en
  sneltoetsen naar wens in te stellen, en panelen die je los kunt maken en vrij kunt plaatsen.
- Geen beheerdersrechten nodig: scannen gaat via NetworkManager, op Windows via de wifiservice van Windows.

## Installeren

### Linux

Download het pakket voor jouw distributie bij de nieuwste
[release](https://github.com/rene-timmermans/SignalSquirrel/releases/latest). Alles wat SignalSquirrel
nodig heeft, installeert je pakketbeheerder automatisch mee. Daarna staat SignalSquirrel in het menu
(Internet) of start je het met `signalsquirrel`.

| Distributie | Installeren | Verwijderen |
|---|---|---|
| Arch, EndeavourOS (bijgewerkt) | `sudo pacman -U signalsquirrel-arch-<versie>-<pakketversie>-x86_64.pkg.tar.zst` | `sudo pacman -R signalsquirrel` |
| Manjaro stable (bijgewerkt) | `sudo pacman -U signalsquirrel-manjaro-<versie>-<pakketversie>-x86_64.pkg.tar.zst` | `sudo pacman -R signalsquirrel` |
| SteamOS 3.9.5+ (3.9) stable, Steam Deck desktopmodus | `sudo pacman -U signalsquirrel-steamos-<versie>-<pakketversie>-x86_64.pkg.tar.zst` | `sudo pacman -R signalsquirrel` |
| Debian 13 | `sudo apt install ./signalsquirrel_<versie>-<pakketversie>.debian13_amd64.deb` | `sudo apt remove signalsquirrel` |
| Ubuntu 26.04 LTS | `sudo apt install ./signalsquirrel_<versie>-<pakketversie>.ubuntu26.04_amd64.deb` | `sudo apt remove signalsquirrel` |
| Fedora 45 | `sudo dnf install ./signalsquirrel-<versie>-<pakketversie>.fc45.x86_64.rpm` | `sudo dnf remove signalsquirrel` |

Gebruik het pakket voor jouw distributie en versie; gebruik op Manjaro of SteamOS niet het Arch-pakket.
Tot en met 1.3.0 heet het Arch-pakket `signalsquirrel-<versie>-…`, zonder `arch` in de naam.
Ontbreekt het passende pakket bij een release, dan is die combinatie voor die release niet vrijgegeven.
SteamOS vereist een beschrijfbaar systeem; een SteamOS-update kan lokaal geïnstalleerde pakketten verwijderen.

Je hebt een wifiadapter en NetworkManager nodig, en KDE Frameworks 6.11 of nieuwer. Getest met
adapters van Intel (`iwlwifi`) en Realtek (`rtw88`, Steam Deck); andere drivers werken naar
verwachting ook maar zijn niet getest, zie [bekende problemen](docs/known-issues.md#wi-fi-hardware-tested). Oudere versies zoals
Ubuntu 24.04 vallen buiten de ondersteuningsmatrix. Nieuwe releases moeten de
[platform- en releasecontroles](docs/releasing.md) doorstaan: installatie en uitvoering van het uiteindelijke
pakket, plus automatische X11- en upgradecontroles op Debian, Ubuntu en Fedora.
De pakketten voor Arch en SteamOS worden in een container getest, niet bij elke release op een apparaat. De controlesommen en
bijbehorende testresultaten worden met de release meegeleverd. Bestaande releases worden daardoor niet
achteraf gecertificeerd; het oorspronkelijke Arch-pakket 0.4.0-1 vereist Qt 6.12 en is niet geschikt voor
SteamOS met Qt 6.11. Gebruik daarvoor de afzonderlijke SteamOS-build.

### Windows 10 en 11

Voor Windows 10 en 11 (64-bit) staat bij de release `signalsquirrel-<versie>-windows-x64-setup.exe`.
Het installatieprogramma installeert standaard alleen voor jou, zonder beheerdersrechten, en koppelt
.ssq-bestanden aan SignalSquirrel. Je kunt ook de zip uitpakken en `signalsquirrel.exe` direct starten.
Verwijderen gaat via Instellingen → Apps.

Windows laat wifinetwerken alleen zien aan apps die je locatie mogen gebruiken. Zet daarom onder
Instellingen → Privacy en beveiliging → Locatie *Locatieservices* aan en geef bureaublad-apps toegang tot
je locatie; het installatieprogramma biedt aan die pagina meteen te openen. Op Windows toont de Analyse de
snelheid van je verbinding zonder MCS, spatial streams en kanaalbreedte, die Windows niet doorgeeft.

## Taal

SignalSquirrel is er in het Nederlands en het Engels. Standaard volgt het de taal van je bureaublad. Kies
een vaste taal via **Instellingen → Taal**: SignalSquirrel start dan opnieuw, zodat alles in het venster,
ook de menu's, de dialoogvensters en de handleiding, de nieuwe taal gebruikt. Je geopende survey gaat
gewoon weer open.

## Wat er nieuw is

**[1.3.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.3.0)** Laad een plattegrond rechtstreeks uit een pdf-bestand; bij meer pagina's kies je de
juiste uit een venster met voorbeelden. De nieuwe pagina Spectrum laat zien hoeveel van de tijd elk kanaal
bezet is en wijst op mogelijke storing. Met een Wi-Spy zie je het echte spectrum; dat is nog niet met een
echt apparaat getest.

**[1.2.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.2.0)** Metingen van verschillende plekken blijven gescheiden: het uur Tijdgrafiek dat met een survey is
opgeslagen, loopt niet meer door nieuwe scans heen, en Nieuw en Openen beginnen met een lege grafiek. Een
heel grote plattegrond wordt verkleind, zodat de survey altijd weer opengaat. *Scannen bij openen* op de
pagina Apparaten is uit te zetten.

**[1.1.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.1.0)** SignalSquirrel is er nu ook voor Windows 10 en 11, met een installatieprogramma dat zonder
beheerdersrechten installeert en .ssq-bestanden met een dubbelklik opent. Alle pagina's werken op Windows:
sitesurvey, heatmaps, netwerken, kanalen, apparaten, snelheidstest en roaming. Houdt Windows de
wifinetwerken verborgen, dan opent de melding met één klik de locatie-instellingen.

**[1.0.0](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v1.0.0)** De eerste stabiele versie. Surveys van elke eerdere versie gaan open, en instellingen en de
geschiedenis van de snelheidstest blijven bij een update bewaard; elke 1.x houdt dat zo. Na een antwoord
"te veel verzoeken" telt *Test starten* de wachttijd af die de server vraagt; vanaf vijf Cloudflare-tests in
een uur waarschuwt de pagina, en voor een survey raadt hij je eigen LibreSpeed-server aan. Elke pagina
werkt met het toetsenbord en een schermlezer leest de grafieken voor. De Tijdgrafiek gaat mee met een
survey, en de geschiedenis van de snelheidstest kun je als CSV exporteren. Bij de eerste start opent een
voorbeeldsurvey van een verzonnen kantoor, zodat je meteen ziet hoe het werkt.

**[0.5.1](https://github.com/rene-timmermans/SignalSquirrel/releases/tag/v0.5.1)** Een robuustere snelheidstest en tijdgrafiek. De snelheidstest verstuurt hoogstens ongeveer 300 MB per test, leest niet meer onbeperkt wat
een server terugstuurt, weigert compressie en doorverwijzingen en meldt een mislukte verbinding als
fout in plaats van een te lage uitslag. Tijdens de test wordt niet gescand, en *Via* toont de interface
richting de testserver. De tijdgrafiek blijft vlot bij heel veel access points en verspringt niet meer
als de klok wordt verzet. *Info over SignalSquirrel* is een eenvoudig venster, zoals in de zusterprogramma's.

Alle versies staan bij de [releases](https://github.com/rene-timmermans/SignalSquirrel/releases).

## Licentie

SignalSquirrel is vrije software onder de [GNU General Public License v3.0 of later](LICENSE).

Zelf bouwen, testen of vertalen: zie [docs/development.md](docs/development.md).

---

[Bekijk alle programma’s en downloads op OddWare](https://oddware.homelinux.com/)
