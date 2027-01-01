# Hermesh Radio updates

De Android-app is afzonderlijk te downloaden via [Hermesh.apk](https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/downloads/Hermesh.apk). Zie [downloads/README.md](downloads/README.md) voor de huidige versie en controlehash. De bijbehorende Android-broncode staat in `HermeshAndroid/`.

Deze repository bevat de Hermesh-broncode en is de openbare updatebron voor de
Hermesh ESP32-S3-gateway. De actuele gatewaybron staat in `BasicGateway/`,
`HermeshGateway/`, `HermeshCommon/` en `HermeshCrypto/`. De Uno-node staat in
`BasicNode/` en `HermeshNode/`.
De huidige bronversies zijn gateway 0.1.33, webinterface 0.1.47, Uno-node 0.1.4 en Android-app 0.1.27. Onder `hardware/rp2354b-r14/` staan de nieuwste bestaande AC- en DC-schema's als EasyEDA JSON. Deze R14-schema's zijn nog geen gerouteerde of gevalideerde productieprinten.
De gateway controleert `updates/stable.json` en `updates/stable.sig` via HTTPS.
Een release bestaat uit een ESP32-toepassingsbestand in `firmware/` en een met
de afzonderlijk bewaarde Hermesh-ondertekensleutel ondertekend manifest.

De gateway accepteert alleen een nieuwer versienummer voor een ESP32-S3 met
16 MB flash, controleert de handtekening van het manifest en de SHA-256-hash
van de volledige firmware, en gebruikt daarna de inactieve OTA-partitie.
Automatische installatie is optioneel en staat standaard uit.

**Publiceer nooit** TLS-privesleutels, radiosleutels, wifi-instellingen,
een firmwarebestand met ingebedde geheimen of de lokale OTA-migratiebuild.
Een bestaande gateway met de oude ingebedde TLS-sleutel moet eerst lokaal zijn
TLS-identiteit naar private LittleFS-bestanden migreren voordat een openbare
firmware-update kan starten. Die migratie is op de huidige testgateway uitgevoerd.

De private release-ondertekensleutel hoort niet in deze repository. Bewaar
er een offline back-up van; verlies betekent dat een nieuwe verificatiesleutel
via een vertrouwde lokale firmware-update moet worden geinstalleerd.

Zie `UPDATE_CHANNEL.md` voor de migratie en
`Hermesh_ReleaseTools/package-update.mjs` voor het maken van een release.
De ondertekende gatewayfirmware `0.1.33` staat in `firmware/`; manifest en
handtekening staan in `updates/`. De eerdere OTA-installatie van `0.1.14`
is op de testgateway gecontroleerd. De nieuwe release moet nog fysiek worden
geïnstalleerd en gecontroleerd.
De gatewayfirmware vanaf 0.1.33 bevat ook de vier openbare webbestanden. Na een geslaagde OTA-installatie zet de gateway deze in LittleFS; nodegegevens, instellingen en sleutels blijven staan. De bestaande handmatige webupload via `/update` blijft beschikbaar.

## Bouwen

De gateway gebruikt Arduino-ESP32 3.3.10, LoRa 0.8.0 en ArduinoJson 7.4.3.
Kies voor de ESP32-S3 16 MB flash en de sketchspecifieke `partitions.csv`;
de beide OTA-partities zijn elk 3 MB. Zie `BasicGateway/OTA_PARTITION_NOTES.md`
voor de exacte Arduino CLI-opdracht. De Uno-node gebruikt dezelfde
LoRa-library en staat los van de gateway-OTA.

Voer vóór elke gatewaybuild `node Hermesh_ReleaseTools/embed-web.mjs` uit.
Dit genereert `BasicGateway/HM_WebAssets.h` uit de vier webbestanden in
`BasicGateway/data/`. Verhoog `WEB_UI_VERSION` bij webwijzigingen.

Voor later: onderzoek Matter-apparaten als lokale koppeling in Hermesh en
Hermesh als Matter-brug naar andere smarthome-apps. Controleer eerst of de
controller naast de bestaande gatewayfuncties binnen de ESP32-middelen past.

## Reolink-camera

Open op de hoofdpagina **Camera** en gebruik de driepuntsknop om een lokale
Reolink-camera, zoals de RLC-510WA, in te stellen. Vul het lokale IPv4-adres,
een camera-gebruiker en diens wachtwoord in. Schakel in de Reolink-instellingen
de HTTP-poort en CGI-toegang in. Hermesh haalt elke vijf seconden een JPEG op
zolang de camerapagina open is. Het wachtwoord wordt niet naar de browser
teruggestuurd; het staat in de private gatewayopslag. De verbinding tussen
gateway en camera gebruikt op dit moment lokale HTTP, dus gebruik hiervoor een
apart camera-account op een vertrouwd thuisnetwerk. Live video en audio zijn
nog niet onderdeel van deze camerapagina.

## AHT10-metingen

De node meet standaard elke 15 seconden wanneer I2C is ingeschakeld. Sinds
node 0.1.4 loopt de meetlus ook tijdens herstel van de beveiligde radiosessie. De AHT-uitlezing gebruikt het I2C-leesadres rechtstreeks en probeert bij ontbrekende kalibratie ook het BE-initialisatiecommando voor compatibele 0x38-sensoren.
De gateway bewaart nieuwe samples met hun meettijd. Het seriële commando `l`
op de gateway toont per node de meetinterval, laatste samplenummer en leeftijd
van de laatste sensormeting. De nodefirmware moet afzonderlijk worden geüpload;
een gatewayupdate werkt de Uno niet bij.

## Webinterface 0.1.28

De HTTPS-proxy verwerkt TLS-handshakes achter elkaar omdat gelijktijdige
handshakes op de ESP32-S3 onvoldoende aaneengesloten geheugen overlieten.
Afgeronde verbindingen worden eerder vrijgegeven. Als het stylesheet toch
een keer niet aankomt, probeert de pagina het opnieuw te laden. De klimaatgrafiek
toont temperatuur en luchtvochtigheid als vloeiende lijnen; een langere
meetonderbreking blijft als onderbreking in de lijn zichtbaar.

Uitnodigings-QR-codes bevatten nu ook het gatewayadres. De Android-app 0.1.21
controleert het gatewaycertificaat op dat adres voordat hij de uitnodiging
opent. Tijdens automatisch koppelen toont `/join` een voortgangsmelding;
het handmatige codeveld verschijnt alleen als de uitnodiging mislukt.
De beheerpagina controleert zolang een uitnodiging in beeld is of de code nog
geldig is. Na gebruik of verlopen verdwijnt de QR-code. Uiterlijkopties staan
ook op schermen van 360 CSS-pixels in twee kolommen en Afmelden heeft een
rode rand; de bestaande bevestiging van vijf seconden blijft gelden.
