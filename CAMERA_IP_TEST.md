# Een Android-telefoon als testcamera

De camera-instellingen bieden **Reolink**, **Live video (MJPEG)** en
**Overige IP-camera (JPEG)**. De bestaande Reolink-configuratie blijft werken.
MJPEG geeft een doorlopende videostream. De JPEG-keuze haalt om de vijf
seconden een los beeld op.

1. Installeer op een tweede Android-telefoon **IP Webcam** (`com.pas.webcam`).
2. Verbind die telefoon met hetzelfde lokale wifi-netwerk als de gateway en
   kies in IP Webcam **Start server**. Noteer het getoonde IP-adres en de poort.
3. Controleer op een ander toestel dat `http://TELEFOON-IP:8080/video` een
   bewegend beeld laat zien. Gebruik de poort
   die IP Webcam daadwerkelijk toont als die afwijkt van 8080.
4. Open in Hermesh **Camera → ⋮**. Kies **Live video (MJPEG)**, geef een
   naam op en vul de volledige `/video`-URL in. Gebruiker en wachtwoord zijn
   alleen nodig als je ze in IP Webcam hebt ingesteld. Sla op en open de
   camerapagina.

Stel de testcamera bij voorkeur in op 640 × 480 en verlaag zo nodig de
JPEG-kwaliteit. De MJPEG-stream loopt alleen zolang de camerapagina open is.
Bij meerdere gelijktijdige kijkers heeft één stream voorrang zodat de gateway
toegankelijk blijft. De URL moet
een lokaal numeriek IPv4-adres hebben (`10.x`, `172.16–31.x` of
`192.168.x`), met HTTP en een MJPEG-respons. Doorverwijzingen, RTSP-streams,
ONVIF-detectie en cloudcamera's worden door deze keuze niet ondersteund. De
gateway geeft de stream via HTTPS aan de aangemelde Hermesh-app door. De
bestaande JPEG-keuze gebruikt bijvoorbeeld `/shot.jpg` en blijft beschikbaar
voor camera's zonder MJPEG-stream.
