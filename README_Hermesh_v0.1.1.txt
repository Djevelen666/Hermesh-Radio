PROJECT HERMESH - GATEWAY v0.1.14 / WEB v0.1.18 / NODE v0.1.2

INHOUD
- BasicGateway: ESP32-S3 gateway sketch + webinterface in data/
- BasicNode: ATmega328P node sketch
- HermeshCommon, HermeshGateway, HermeshNode: Arduino libraries

INSTALLATIE
1. Sluit Arduino IDE.
2. Kopieer de mappen HermeshCommon, HermeshGateway en HermeshNode naar:
   Documents/Arduino/libraries/
   Vervang de bestaande Hermesh-mappen volledig; laat geen oude .cpp/.h bestanden staan.
3. Open BasicGateway/BasicGateway.ino voor de ESP32-S3 gateway.
4. Open BasicNode/BasicNode.ino voor de ATmega328P node.
5. Upload de gatewayfirmware en upload daarna de volledige inhoud van BasicGateway/data
   naar LittleFS (of gebruik de webinterface /update om index.html, style.css en app.js te uploaden).

IO-INDELING
- Inputs: A0, A1, A2, A3 (analoge waarden worden naar de gateway gestuurd).
- Outputs: D4, D5, D6, D7.
- Voor compatibiliteit met de huidige D4-test blijft output-index 0 op D4.
  De mapping is: output 0 = D4, output 1 = D7, output 2 = D5, output 3 = D6.
- D2 (LoRa DIO0), D9 (LoRa RESET), D10-D13 (SPI) blijven gereserveerd.
- I2C gebruikt A4 (SDA) en A5 (SCL).
- Alle vier outputs worden direct bij het begin van setup LOW gezet.

CONFIG MENU
- Bij een nieuwe koppeling staan alle inputs en outputs standaard uit. Schakel ze
  daarna per I/O in via de nodekaart. Bestaande, al ingestelde nodes behouden hun instellingen.
- Bij openen van een nodekaart zijn Inputs, Outputs, de afzonderlijke I/O's en I2C ingeklapt.
- Iedere input en output kan afzonderlijk aan/uit worden gezet.
- Iedere IO krijgt een zelfgekozen naam (maximaal 12 tekens).
- Node slaat configuratie op in EEPROM; gateway bewaart de configuratie in LittleFS.
- CONFIG-instellingen worden via LoRa naar de node gestuurd.
- Gatewayupdates via internet, de private TLS-migratie en de scheiding tussen
  openbare firmware en apparaatcertificaat staan in UPDATE_CHANNEL.md.

I2C
- I2C kan per node aan/uit.
- Bij inschakelen scant de node de bus en toont gevonden I2C-adressen op de webpagina.
- De AHT10 wordt uitgelezen; de meetfrequentie is per node instelbaar in het node-menu.
- De klimaatgeschiedenis bewaart nieuwe AHT10-metingen volgens dat ingestelde interval.
- Analoge inputs A0-A3 tonen hun gemeten waarden.
- BELANGRIJK: een I2C-adres alleen vertelt niet welk sensortype aangesloten is.
  Alleen voor de AHT10 is hier een uitleesdriver aanwezig. Andere I2C-apparaten worden
  gevonden, maar leveren zonder passende driver geen meetwaarden.
- I2C-bus draait op 100 kHz. Controleer spanningsniveaus en pull-ups van aangesloten modules.

NODE VERWIJDEREN
- In de nodekaart: CONFIG/Node verwijderen (knop bovenaan de kaart).
- Gateway bewaart de intrekking in LittleFS en blijft PAIR_REVOKE sturen zolang de node
  niet reageert.
- Node wist pairingstatus/adres en de oude radiosleutel, behoudt Node-ID en I/O-namen,
  schakelt alle inputs en outputs uit, zet outputs LOW en stuurt PAIR_REVOKE_ACK.
- Na ACK verwijdert gateway de oude registratie. De node gaat daarna opnieuw pairen.

LET OP / TESTSTATUS
- Gatewayfirmware 0.1.14 is voor de ESP32-S3 met 16 MB flash gecompileerd en
  via de ondertekende GitHub-OTA vanaf een tijdelijke 0.1.13-build geïnstalleerd.
  Na een extra reset bleef app1 actief met OTA-status VALID.
- LittleFS, HTTPS en de RFM95 initialiseerden op de aangesloten gateway.
  Beide bestaande nodes waren daarna opnieuw online met een beveiligde radiosessie.
- De webbestanden zijn via USB bijgewerkt en byte voor byte teruggelezen.
- Deze controle bewijst de werking van de geteste gateway; een nieuwe node of
  andere hardware moet apart worden aangesloten en getest.

PAIRKNOP EN KOPPELVENSTER
- Via USB/COM6: stuur `resetpair` op 115200 baud met een nieuwe regel. Dit wist de oude pairing, sleutel en bootcounter, behoudt Node-ID en I/O-namen, en schakelt alle inputs en outputs uit. De node meldt `Pairing gewist`.
- Gateway: open de pagina Nodes en kies “Zoek naar nodes”. De knop telt af van 60 naar 0 seconden. Alleen tijdens het zoeken accepteert de gateway nieuwe koppelverzoeken.
- Node: sluit een momentschakelaar aan tussen D8 en GND. Houd hem 8 seconden ingedrukt; daarna zendt de node maximaal 60 seconden pairverzoeken.
- Nieuwe verzoeken verschijnen in de gateway bij Pairingverzoeken. Kies Accepteren of Afwijzen.
- Na acceptatie maakt de gateway een unieke sleutel aan en stuurt die tijdens het open koppelvenster naar de node. De node slaat die sleutel op in EEPROM; de gateway bewaart hem in LittleFS. Daarna gebruikt de normale radiosessie de bestaande versleutelde communicatie.
- De sleuteloverdracht tijdens het eerste koppelvenster is onbeveiligd. Dat is de gekozen knop-only installatie; houd de pairmodus daarom alleen open wanneer je de node daadwerkelijk koppelt.

UNO-BUILD NA PAIRINGRESET-FIX
- De Uno-firmware zit vlak tegen de flashlimiet. Gebruik bij een nieuwe build de AVR-linkeroptie `-Wl,--relax` (`compiler.c.elf.extra_flags`). De build van 26-12-2026 gebruikte daarmee 31.984 / 32.256 bytes flash en 1.412 / 2.048 bytes RAM.
