# Hermesh Android

Versie 0.1.29 bevat een eerste Android Auto-prototype voor thermostaten. Het
autoscherm toont per thermostaat de huidige en ingestelde temperatuur. Tik op
een thermostaat om het doel met stappen van 0,5 °C te wijzigen. Het gebruikt
de bestaande aanmelding en certificaatcontrole van de telefoonapp. Als de
sessie is verlopen, meld je eerst op de telefoon opnieuw aan.

De APK bouwt met de Android for Cars App Library. De Android Auto-service en
IoT-categorie zijn in het APK-manifest gecontroleerd. De weergave en bediening
op een echte Android Auto-host zijn nog niet getest. Testen kan eerst met de
Desktop Head Unit; voor gebruik in een echte auto vereist Google installatie
via een vertrouwde appwinkel of een interne Play-testdistributie.

Versie 0.1.28 laat per kaartenwidget kiezen tussen 2, 3 of 4 kaarten naast
elkaar. Je kiest dit bij het toevoegen of bewerken van de widget. Smalle
widgets tonen bij 3 of 4 kolommen compactere tekst; vergroot de widget op het
startscherm voor meer leesruimte.

Versie 0.1.27 toont in de kaartenwidget de naam die op de gateway voor de
AHT10-sensor is ingesteld. De gateway en webinterface moeten hiervoor de
sensornaam-API ondersteunen.

Versie 0.1.26 laat maximaal 24 kaarten per kaartenwidget kiezen. Op een kleine
widget blader je met de pijlen door de pagina's; een grotere widget toont meer
kaarten tegelijk. Houd een gekozen kaart in het keuzemenu ingedrukt en versleep
hem om de volgorde te wijzigen. De kaartenwidget neemt het lichte of donkere
thema, de accentkleur, de hoekvorm, kaartstijl en transparantie van de app over
zodra Hermesh de weergave-instellingen heeft opgeslagen.

Versie 0.1.25 voegt een gemengde widget toe met uitgangen, rolluiken, klimaat en
ingangen. De widget laat maximaal vier gekozen kaarten in de gekozen volgorde zien.

Versie 0.1.23 opent de APK-download vanuit Beheer in de Android-browser en kan
het openbare versiebestand ophalen voor een melding over een nieuwere app. De vaste
downloadlink wijst naar `downloads/Hermesh.apk` in de openbare Hermesh-repository.
Een nieuwe installatie heeft daarna nog een uitnodiging van de gatewaybeheerder nodig.

## Kaartenwidget en opdrachtbevestiging

Voeg op Android de widget **Hermesh Kaarten** toe. Kies maximaal 24 kaarten uit de gegroepeerde lijst: ingeschakelde node-uitgangen, Connexoon-rolluiken, AHT10-klimaatkaarten en ingeschakelde analoge inputs. Bovenaan zie je de gekozen volgorde; houd een kaart ingedrukt om hem te verslepen en tik op × om hem te verwijderen. De widget kan op het startscherm worden verschaald. Vergroot hem om meer kaarten tegelijk te zien of gebruik de pijlen om te bladeren.

Uitgangen schakelen tussen aan en uit; een uitgang in momentary-modus start een puls. Rolluiken hebben Open, Stop en Sluit. De widget neemt de stille modus van dit toestel over zodra Hermesh is verlaten. De klimaatkaart toont temperatuur en luchtvochtigheid; inputkaarten tonen de ruwe ADC-waarde. De widget gebruikt de bestaande aanmelding en HTTPS-certificaatcontrole. Een offline node kan niet via de widget geschakeld worden.

Na een node-schakelopdracht staat eerst **Schakelt…** in de webinterface en widget. **Bevestigd** verschijnt pas wanneer de gateway het antwoord van de node voor die opdracht heeft ontvangen. Bij een verlopen poging verschijnt **Niet bevestigd**. Bij rolluiken betekent **Verstuurd** dat Connexoon de opdracht in de wachtrij heeft gezet; de widget ververst daarna de stand. Dit bewijst niet dat een aangesloten relais of rolluik fysiek heeft geschakeld; test dat apart. De widget heeft ook een handmatige verversknop en wordt door Android periodiek bijgewerkt.

Versie 0.1.21 zoekt de Hermesh-gateway op het lokale wifi-netwerk via DNS-SD (`_hermesh._tcp`, poort 443). Bij een nieuwe uitnodigings-QR probeert de app eerst het daarin opgenomen gatewayadres en controleert het bestaande certificaat; alleen als dat mislukt volgt netwerkdetectie. De QR-camera mag nu ook rechtop draaien. De app vereist Android 8 of hoger. Tijdens het laden bewegen de radiogolven op halve snelheid en lichten de drie punten op wanneer een ring ze passeert. De achtergrond rondom de afbeelding en de systeembalken gebruiken tijdens het laden dezelfde donkere kleur als de afbeeldingsrand.

## Gateway vinden

Installeer gatewayfirmware 0.1.20 en daarna deze APK op de telefoon. Kies **Bestaande gateway gebruiken**. De telefoon en gateway moeten op hetzelfde lokale netwerk zitten voor automatisch zoeken. De app bewaart het gevonden adres en zoekt opnieuw als dat adres niet meer bereikbaar is. Bij een router die multicast blokkeert of bij gebruik op afstand via Tailscale kun je op het foutscherm het actuele gatewayadres of Tailscale-IP invullen met **Adres gebruiken**. De app controleert het gatewaycertificaat voordat het adres wordt bewaard.

De gateway gebruikt DHCP; een adresreservering voor `192.168.1.142` is niet meer vereist. `smithome.local` dient als certificaatnaam en lokale mDNS-hostnaam. Andere HTTPS-hosts en gevonden apparaten worden niet zonder controle geopend.

## Eerste aanmelding en uitnodigingen

Kies **Nieuwe installatie instellen** om een gateway zonder opgeslagen wifi-instellingen te vinden. Via Bluetooth verschijnt de naam `Hermesh-XXXXXX`. Vul de naam en het wachtwoord van je thuiswifi in en bevestig de tijdelijke wifi-verbinding van Android. De app verstuurt de instellingen via TLS nadat het Hermesh-certificaat is gecontroleerd. Op Android 8 en 9 verbind je de telefoon eerst handmatig met het getoonde installatienetwerk en daarna weer met je thuiswifi. Zodra de gateway bereikbaar is opent het dashboard. Gebruik bij een nieuwe gateway het bestaande scherm om het eerste beheerderstoestel te registreren.

Een beheerder maakt in de gatewayinstellingen een eenmalige uitnodiging. Kies op een nog niet gekoppeld toestel **Uitnodiging scannen** om de QR met de camera in Hermesh te lezen. Scannen van de QR met de normale camera opent de app via `hermesh://invite`; de kopieerbare HTTPS-link werkt ook in een gewone browser. De code verloopt na 15 minuten en na gebruik wordt een eigen toegang aangemaakt. De beheerder kan die toegang later intrekken. De toegang van de hoofdbeheerder kan niet worden ingetrokken.

Vanaf 0.1.19 vraagt de app cameratoegang voordat de ingebouwde scanner opent.
De scanner blijft in dezelfde Android-taak, zodat het scanresultaat naar Hermesh
terugkeert. Als openen mislukt, verschijnt een foutmelding in de app.
Versie 0.1.20 neemt `androidx.core` op in de APK. De QR-scanner had deze
bibliotheek nodig en crashte vóór het camerabeeld wanneer die ontbrak.

## Thermostaatwidget

1. Installeer de APK als update en meld je in Hermesh aan.
2. Houd het Android-startscherm ingedrukt, open Widgets en kies Hermesh Thermostaat.
3. Kies de gewenste thermostaat en plaats de widget. Je kunt meerdere widgets toevoegen.
4. De ronde meter toont de ingestelde temperatuur en daaronder de huidige temperatuur. Gebruik − en + voor stappen van 0,5 °C. Tik op de meter om de regelaar te openen en draai daar aan de ring. Via ↻ ververs je handmatig en via ⚙ wijzig je de gekozen thermostaat.

Android-widgets ondersteunen geen eigen sleepgebaren. De draaibare regelaar opent daarom als dialoog vanuit de widget. De bediening gebruikt de bestaande aangemelde WebView-sessie en toont een melding bij een geweigerde opdracht.

De widget gebruikt de bestaande aanmelding en HTTPS-certificaatcontrole. Android plant periodieke updates ongeveer elke 30 minuten of later. Bij ontbrekende toegang of een onbereikbare gateway toont de widget een melding. De widget is nog niet op een fysieke telefoon getest.

Het openbare Hermesh-CA-certificaat staat in `res/raw/hermesh_ca.cer`; het exacte openbare gatewaycertificaat staat in `res/raw/hermesh_gateway.crt`. Bij een wisselend IP accepteert de app uitsluitend een naamverschil wanneer het certificaat byte voor byte overeenkomt met dat ingebouwde certificaat en nog geldig is. De app bevat geen toegangscode of gatewayprivésleutel. Vervanging van het gatewaycertificaat vraagt ook een APK-update.

## Bouwen op Windows

De bouw gebruikt JDK 17, Android SDK Platform 35 met Build Tools 35.0.1 en Gradle 8.11.1. Het script `Build-HermeshApk.ps1` verwacht deze tools in `../android-build-tools` volgens de paden in het script. Voer het script uit met PowerShell 7. Er is geen Firebase-configuratie nodig.

De ondertekeningssleutel en het met Windows DPAPI beschermde wachtwoord worden apart in `../private-security` bewaard. Bewaar deze vertrouwelijk en maak een veilige back-up. Voor een update op een bestaande installatie moet dezelfde ondertekeningssleutel worden gebruikt.

De APK voor versie 0.1.18 gebruikt de bestaande Hermesh-ondertekeningssleutel en kan daardoor een vorige versie bijwerken. De camera werkt met de ingesloten ZXing-scanner en vraagt bij het eerste gebruik cameratoegang.

## Houtkachelmeldingen

Wanneer de gateway automatisch naar de houtkachelstand of terug schakelt, slaat hij die gebeurtenis lokaal op. De app controleert ongeveer elke 15 minuten via dezelfde Android-taak als het 24-uursrapport of er een nieuwe gebeurtenis is. Meldingen staan standaard uit op elk toestel. Open in de app **Systeem en logs → Houtkachelmeldingen → Meldingen op dit toestel instellen** om ze aan te zetten. De telefoon moet de gateway via wifi of Tailscale kunnen bereiken; Android kan de achtergrondcontrole uitstellen. De app meldt de laatste automatische omschakeling per thermostaat van maximaal 24 uur oud en toont het tijdstip.

De gateway gebruikt de primaire AHT-sensor voor de automatische drempel en een tweede AHT-sensor voor de CV-regeling in de houtkachelstand. Zonder actuele meetwaarden schakelt de regeling veilig uit. Test de uitgang en de sensoren fysiek voordat je er een CV mee aanstuurt.
