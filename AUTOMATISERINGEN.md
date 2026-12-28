# Groepen en automatiseringen

Open op de hoofdpagina **Groepen en automatiseringen**.

## Groepen

Maak een groep, geef haar een naam en selecteer IO’s van gekoppelde nodes. Een groep bevat maximaal 16 IO’s. Met **Alles aan** en **Alles uit** worden de outputs in de groep achtereenvolgens aangestuurd. Inputs blijven ongemoeid.

## Automatiseringen

Maak een regel met een analoge input, AHT10-temperatuur, AHT10-luchtvochtigheid of een wekelijks tijdschema als aanleiding. Kies een output of groep en de actie aan of uit. Bij een meting kun je de drempel, hysterese en minimale duur instellen.

Nieuwe en bewerkte regels staan uit. Schakel ze na controle expliciet in. Een meetregel wacht na een herstart of verbindingsverlies eerst op een geldige rusttoestand voordat hij opnieuw kan afgaan. Verouderde of ontbrekende metingen activeren de regel niet. Tijdschema’s gebruiken de lokale tijd van de gateway en vereisen een gesynchroniseerde klok. Een gemist tijdstip wordt niet ingehaald.

Een groep die door een actieve regel wordt gebruikt, kan pas na het uitschakelen van die regel worden bewerkt. Verwijder verwijzende regels voordat je een groep verwijdert. Per gateway zijn maximaal 8 groepen en 12 regels beschikbaar.

De gateway bewaart de instellingen in LittleFS in `/hm_automation.bin`. De nodefirmware hoeft voor deze functie niet te veranderen. De regelstatus toont verzonden opdrachten en verzendfouten. Controleer bij ingebruikname ook de werkelijke toestand van de aangesloten output.
