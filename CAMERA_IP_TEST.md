# Een Android-telefoon als testcamera

De camera-instellingen bieden **Reolink** en **Overige IP-camera (JPEG)**.
De bestaande Reolink-configuratie blijft werken. De tweede keuze haalt om de
vijf seconden één JPEG-beeld op zolang de Hermesh-camerapagina open is.

1. Installeer op een tweede Android-telefoon **IP Webcam** (`com.pas.webcam`).
2. Verbind die telefoon met hetzelfde lokale wifi-netwerk als de gateway en
   kies in IP Webcam **Start server**. Noteer het getoonde IP-adres en de poort.
3. Controleer op een ander toestel dat
   `http://TELEFOON-IP:8080/shot.jpg` een foto laat zien. Gebruik de poort
   die IP Webcam daadwerkelijk toont als die afwijkt van 8080.
4. Open in Hermesh **Camera → ⋮**. Kies **Overige IP-camera (JPEG)**, geef een
   naam op en vul de volledige `shot.jpg`-URL in. Gebruiker en wachtwoord zijn
   alleen nodig als je ze in IP Webcam hebt ingesteld. Sla op en open de
   camerapagina.

Stel de testcamera bij voorkeur in op 640 × 480 en verlaag zo nodig de
JPEG-kwaliteit. De gateway accepteert maximaal 160 kB per beeld. De URL moet
een lokaal numeriek IPv4-adres hebben (`10.x`, `172.16–31.x` of
`192.168.x`), met HTTP en een directe JPEG-respons. Doorverwijzingen,
RTSP-streams, MJPEG-streams, ONVIF-detectie en cloudcamera's worden door deze
keuze niet ondersteund. De gateway haalt het beeld lokaal via HTTP op en
serveert de gecachete JPEG aan de aangemelde Hermesh-app via HTTPS.
