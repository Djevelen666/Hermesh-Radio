# Hermesh Radio updates

De Android-app is afzonderlijk te downloaden via [Hermesh.apk](https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/downloads/Hermesh.apk). Zie [downloads/README.md](downloads/README.md) voor de huidige versie en controlehash.

Deze repository bevat de Hermesh-broncode en is de openbare updatebron voor de
Hermesh ESP32-S3-gateway. De actuele gatewaybron staat in `BasicGateway/`,
`HermeshGateway/`, `HermeshCommon/` en `HermeshCrypto/`. De Uno-node staat in
`BasicNode/` en `HermeshNode/`.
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
De ondertekende gatewayfirmware `0.1.14` staat in `firmware/`; manifest en
handtekening staan in `updates/`. De OTA-installatie is op de testgateway
uitgevoerd en na een extra herstart gecontroleerd.

## Bouwen

De gateway gebruikt Arduino-ESP32 3.3.10, LoRa 0.8.0 en ArduinoJson 7.4.3.
Kies voor de ESP32-S3 16 MB flash en de sketchspecifieke `partitions.csv`;
de beide OTA-partities zijn elk 3 MB. Zie `BasicGateway/OTA_PARTITION_NOTES.md`
voor de exacte Arduino CLI-opdracht. De Uno-node gebruikt dezelfde
LoRa-library en staat los van de gateway-OTA.
