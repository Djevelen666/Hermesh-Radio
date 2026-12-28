# Hermesh gatewayupdates

De ESP32-S3-gateway controleert maximaal eens per zes uur de openbare
`updates/stable.json` en `updates/stable.sig` in
`https://github.com/Djevelen666/Hermesh-Radio`. Het manifest is met een
afzonderlijke ECDSA P-256-sleutel ondertekend. De gateway controleert de
handtekening, het hardwaretype, de versienummers, de OTA-partitiegrootte en
de SHA-256-hash van de gedownloade `.bin`. HTTPS wordt met de ESP32-
certificaatbundel gecontroleerd. De huidige firmware blijft actief als een
controle mislukt. Na een geslaagde OTA controleert de bestaande opstartcode
LittleFS, radio, registry en HTTPS en kan die naar de vorige partitie terugvallen.

Een beschikbare update verschijnt in de webinterface en Hermesh-app bij
**Systeem en logs**. Een beheerder kan direct installeren of automatische
installatie rond 03:00 aanzetten. Die staat standaard uit. De huidige
Uno-node krijgt hiermee geen OTA; die blijft via USB/ICSP programmeerbaar.
Een automatische installatie wacht totdat alle gekoppelde nodes online zijn,
hun uitgangsstatus bekend is en alle uitgangen uit staan. Een beheerder kan
een update altijd handmatig starten.

## Eenmalige, private TLS-migratie voor deze gateway

De oude gateway bevatte haar TLS-privesleutel in de firmware. Een openbare
firmwarebuild mag die sleutel niet bevatten. Daarom is eerst een **lokale**
migratiebuild nodig. Die leest de bestaande identiteit uit de uitsluitend
lokaal bewaarde `HM_LegacyTlsIdentity.h` en schrijft het certificaat en de
sleutel eenmalig naar `/hm_tls_cert.pem` en `/hm_tls_key.pem` in LittleFS.
De bestanden zijn niet via de webserver bereikbaar en blijven bij een
installatiereset bewaard. De bestaande app-certificaatpin blijft daarmee
geldig. Een nieuwe, gewone build bevat geen TLS-privesleutel en weigert op
te starten als de migratie ontbreekt; een OTA-boot valt dan terug.

1. Maak eerst een back-up van LittleFS en de node-registratie.
2. Bouw lokaal met `HERMESH_TLS_MIGRATION` en een include-pad naar de private
   `HM_LegacyTlsIdentity.h`. De gatewayversie van deze build blijft `0.1.13`.
3. Upload **alleen deze private build** via de bestaande beheerder-OTA of USB.
   Plaats deze `.bin` nooit op GitHub, in een gedeelde ZIP of in een app.
4. Controleer na de herstart dat de gateway via HTTPS en de Hermesh-app
   bereikbaar is. Maak daarna een LittleFS-back-up waarin de twee private
   TLS-bestanden aanwezig zijn; bewaar die back-up afgeschermd.
5. Bouw zonder migratievlag. Deze openbare `0.1.14`-build bevat geen sleutel.
   Controleer dit voor publicatie en onderteken het update-manifest met
   `Hermesh_ReleaseTools/package-update.mjs`. Bewaar de private release-
   ondertekensleutel uitsluitend lokaal en maak een offline back-up.
6. Publiceer de `.bin`, `stable.json` en `stable.sig` samen. Controleer de
   gatewayupdate eerst handmatig; schakel automatische installatie pas in
   nadat de fysieke herstart en terugval zijn getest.

Een schone nieuwe gateway heeft een eigen TLS-certificaat en privesleutel in
LittleFS nodig voordat wifi-onboarding of HTTPS kan starten. Die identiteit
moet tijdens de eerste lokale installatie worden geprovisioneerd. Kopieer
geen TLS-privesleutel tussen verschillende gateways.

## Webbestanden en Android-app

De firmware-OTA werkt op de toepassingspartitie. De webbestanden blijven in
LittleFS en worden momenteel nog via `/update` of USB bijgewerkt. Ook de
Android-APK heeft een eigen distributie- en installatiepad. Deze twee
onderdelen zijn nog geen onderdeel van de automatische ESP32-firmwareupdate.
