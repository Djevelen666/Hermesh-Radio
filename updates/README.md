# Stable update channel

`stable.json` bevat hardwaretype, firmwareversie, HTTPS-adres, bestandsgrootte
en SHA-256-hash. `stable.sig` bevat de DER ECDSA P-256-handtekening als hex.
De handtekening geldt voor de exacte bytes van `stable.json`, inclusief de
afsluitende nieuwe regel. Beide bestanden worden samen gepubliceerd met de
firmware waarnaar het manifest verwijst.

Er staat nog geen `stable.json` zolang de TLS-migratie en de publieke build
niet op de echte gateway zijn gecontroleerd. De gateway meldt dan dat een
updatecontrole nog niet beschikbaar is en blijft op zijn huidige firmware.
