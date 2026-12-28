# Stable update channel

`stable.json` bevat hardwaretype, firmwareversie, HTTPS-adres, bestandsgrootte
en SHA-256-hash. `stable.sig` bevat de DER ECDSA P-256-handtekening als hex.
De handtekening geldt voor de exacte bytes van `stable.json`, inclusief de
afsluitende nieuwe regel. Beide bestanden worden samen gepubliceerd met de
firmware waarnaar het manifest verwijst.

De eerste gepubliceerde release is gatewayfirmware `0.1.14` voor de
ESP32-S3 met 16 MB flash. De TLS-migratie, het opstarten van deze gewone
firmware, HTTPS en de beveiligde verbinding met beide bestaande nodes zijn
op de gateway gecontroleerd. De webbestanden en Android-app worden apart
bijgewerkt; ze zitten niet in dit firmwarebestand.
