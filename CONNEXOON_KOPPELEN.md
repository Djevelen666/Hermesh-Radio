# Somfy Connexoon io koppelen aan Hermesh

De gatewayfirmware vanaf 0.1.16 praat rechtstreeks met de lokale Somfy TaHoma/Connexoon API. Er is geen Home Assistant of extra server nodig. De rolluikpagina in Hermesh Web 0.1.19 gebruikt die gatewayverbinding.

1. Zorg dat de Connexoon en de Hermesh ESP32 hetzelfde thuisnetwerk kunnen bereiken en dat de luiken in **TaHoma by Somfy** werken.
2. Open in TaHoma by Somfy **Installatie configureren → Parameters van de box**. Tik zeven keer op de box-PIN en activeer Developer Mode. Trek een eerder gedeeld token in en maak een **nieuw lokaal API-token** aan. Bewaar dit zelf en plaats het niet in GitHub of chat. Zie de [officiële Somfy-uitleg](https://github.com/Somfy-Developer/Somfy-TaHoma-Developer-Mode/blob/main/README.md).
3. Meld je met de beheerderscode aan in Hermesh. Open **Rolluiken**.
4. Vul bij **Connexoon koppelen** het lokale IP-adres van de Connexoon, de box-PIN in het formaat `0000-0000-0000` en het nieuwe token in. Kies **Verbinding opslaan**.
5. Kies **Detecteer rolluiken**. De gevonden Somfy io-rolluiken verschijnen met hun naam en beschikbare bediening. De gateway ververst de gegevens daarna ongeveer elke 15 seconden.

De bediening gebruikt 0% voor volledig open en 100% voor volledig gesloten. Een positieknop verschijnt alleen wanneer het betreffende rolluik `setClosure` ondersteunt. Een Somfy-opdracht wordt eerst in de wachtrij van de gateway geplaatst; controleer de actuele positie in de kaart of Somfy-app als bevestiging.

Het token wordt alleen via de beheerderspagina over de bestaande Hermesh-HTTPS-verbinding opgeslagen. De gateway toont het niet opnieuw in API-antwoorden of logs. De verbinding naar de Connexoon gebruikt HTTPS met het publieke Overkiz-rootcertificaat en controle van de boxnaam uit de PIN.

Als de kaart geen rolluiken toont, controleer eerst of de box in Developer Mode staat, het token geldig is en poort 8443 bereikbaar is. De exacte fout verschijnt op de rolluikpagina. Het volledige Somfy-apparatenoverzicht wordt maximaal 192 KiB ingelezen; een groter antwoord geeft een foutmelding en vereist een verdere aanpassing.
