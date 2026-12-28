# Houtkachelstand voor de thermostaat

De primaire AHT10-node meet bij de houtkachel. Kies in de thermostaatinstellingen een **tweede** gekoppelde AHT10-node voor de ruimte die de CV moet regelen wanneer de houtkachel brandt. De tweede sensor moet op een andere node zitten. De bestaande regeluitgang, minimale aan- en uit-tijd en normale insteltemperatuur blijven behouden.

De kaart op de hoofdpagina heeft **Auto**, **Aan** en **Uit**. In Auto schakelt de gateway na twee opeenvolgende verse metingen boven de ingestelde inschakeldrempel naar de houtkachelstand. Na twee metingen onder de lagere terugschakeldrempel gebruikt hij weer de normale sensor en insteltemperatuur. Standaard zijn die drempels 25,0 en 23,0 °C. In de houtkachelstand regelt de tweede sensor op een afzonderlijk ingestelde vaste temperatuur (standaard 17,0 °C); de draairing voor de gewone temperatuur is dan tijdelijk vergrendeld. De geschiedenis van de thermostaat toont de omschakelingen.

Bij ontbrekende actuele meetwaarden stuurt de gateway de uitgang uit. Als de radiolink naar de uitgangsnode wegvalt, kan hij een reeds ingeschakelde uitgang niet op afstand uitzetten. Test dit gedrag met de echte node en een veilige belasting voordat je de CV aansluit.

## Fysieke controle

1. Controleer of beide AHT10-nodes online zijn en een recente temperatuur leveren. Zet de thermostaat in Auto en controleer de gekozen uitgang.
2. Warm de sensor bij de houtkachel op tot boven de inschakeldrempel. Wacht op twee nieuwe sensorrapporten. Controleer dat de kaart de houtkachelstand toont en de CV-uitgang reageert op de temperatuur van de tweede sensor.
3. Laat de primaire sensor onder de terugschakeldrempel komen. Wacht op twee nieuwe rapporten en controleer terugschakeling en de geschiedenis.
4. Controleer de veilige uitstand bij verlies van een benodigde sensor. Controleer daarna de ingestelde minimale aan- en uit-tijd.
5. Zet in de Hermesh-app onder **Systeem en logs → Houtkachelmeldingen** de meldingen op dat toestel aan. De app controleert ongeveer elke 15 minuten via wifi of Tailscale. Android kan die controle uitstellen; de telefoon moet de gateway kunnen bereiken.
