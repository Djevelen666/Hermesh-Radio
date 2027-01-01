# Stable update channel

`stable.json` bevat hardwaretype, firmwareversie, HTTPS-adres, bestandsgrootte
en SHA-256-hash. `stable.sig` bevat de DER ECDSA P-256-handtekening als hex.
De handtekening geldt voor de exacte bytes van `stable.json`, inclusief de
afsluitende nieuwe regel. Beide bestanden worden samen gepubliceerd met de
firmware waarnaar het manifest verwijst.

De eerste gepubliceerde release was gatewayfirmware `0.1.14` voor de
ESP32-S3 met 16 MB flash. De TLS-migratie en de update van een tijdelijke,
sleutelvrije `0.1.13`-testbuild naar `0.1.14` zijn op de gateway gecontroleerd.
Na OTA en een extra reset bleef `app1` actief met OTA-status `VALID`; HTTPS,
de RFM95 en de beveiligde verbinding met beide bestaande nodes werkten.
Vanaf release `0.1.33` worden de webbestanden met de firmware meegeleverd en
bij de eerste boot in LittleFS geplaatst. De Android-app blijft apart.
Het huidige stable-manifest verwijst naar gateway `0.1.34` met Web `0.1.48`.
