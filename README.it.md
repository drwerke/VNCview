<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# VNCview 0.4.0

<img src="res/artwork.png" width="128" alt="Icona di VNCview">

**Un client VNC (RFB) per iPhone e iPad con iOS 6.** Software libero, fornito così com'è, senza alcuna garanzia.

Versione inglese: [README.md](README.md).

## Dispositivi

Dispositivi armv7 e armv7s con iOS 6, con jailbreak e AppSync Unified: iPhone 3GS, 4, 4S, 5; iPad 2, 3, 4; iPad mini
(1ª generazione). Un solo pacchetto per iPhone e iPad. Niente arm64, niente armv6.

**La 0.4.0 è una delle prime pre-release.** "Si compila" e "supera i test sul computer" non vuol dire che una funzione sia
stata provata su un dispositivo: si consideri non provata, salvo indicazione nel [changelog](CHANGELOG.md).

## Funzioni

- RFB 3.3, 3.7 e 3.8 (il 3.889 di Apple è trattato come 3.8).
- Codifiche: Tight (anche JPEG), ZRLE, Hextile, Zlib, RRE, CopyRect, Raw; cambio di dimensione del desktop.
- Video H.264 (Open H.264, codifica 50, come lo mandano iVNC e TigerVNC): vedi sotto.
- Autenticazione VNC con password (e server senza autenticazione). Le password stanno nel Portachiavi.
- Puntatore remoto col tocco, con modalità trackpad; zoom e spostamento.
- Tastiera a schermo con i tasti speciali (Esc, Tab, Ctrl, Alt, Cmd/Super, frecce, tasti funzione...).
- Appunti di testo (Latin-1, come prevede il protocollo).
- Interfaccia per iPhone e iPad; italiano e inglese.

## H.264

**Provato sui dispositivi:** un iPhone 3GS (iVNC) visto da un iPad 4 con l'installazione da Cydia, decodifica
hardware, circa 9 ms a fotogramma. Per i server che mandano il movimento in H.264, come iVNC su un
dispositivo con codificatore hardware: molti meno dati di Tight durante lo scorrimento, cosa che conta soprattutto su
Wi-Fi lento o tunnel SSH.

- Ogni server ha l'impostazione **Video H.264**: *Automatico* (predefinito) o *No*.
- *Automatico* lo offre solo per gli schermi remoti che il dispositivo dovrebbe riuscire a seguire: fino a 1024x1024
  pixel (quindi un iPad 768x1024) su iPad 3, 4, mini, iPhone 4S e 5; fino a 640x960 su iPad 2; fino a 320x480 su
  iPhone 3GS e 4. Sono stime ricavate da misure fatte solo su un iPad 4. Gli schermi più grandi ricevono Tight o ZRLE
  come prima.
- **Decodifica hardware solo con l'installazione da Cydia**: il VideoToolbox privato di iOS 6 è rifiutato nel sandbox
  delle app, dove gira la copia AppSync (.ipa). Lì, e ovunque fallisca, decodifica FFmpeg in software.
- Un flusso guasto non chiude mai la connessione: si richiede di nuovo lo schermo e, dopo errori ripetuti, l'H.264 viene
  ritirato e il server continua con le altre codifiche.
- Il riquadro Informazioni mostra il decoder in uso (hardware, software, no) e i millisecondi per fotogramma.

Misure su un iPad 4 (iOS 6.1.3) con prove da riga di comando dello stesso codice di decodifica, per fotogramma
768x1024, decodifica più scrittura nel framebuffer, senza rete né disegno a schermo:

| contenuto | hardware | software |
|---|---|---|
| pagina che scorre | 16 ms (circa 2 ms di CPU) | 10 ms |
| due terzi dello schermo che cambiano (6 Mbit/s) | 16 ms (circa 2 ms di CPU) | 23 ms |

A 320x480 il software impiega 2–5 ms. È stato misurato solo l'iPad 4.

## Gesti

### Computer (mouse)

| Gesto | Azione |
|---|---|
| tocco con un dito | clic sinistro |
| tocco con due dita | clic destro |
| pressione lunga, poi movimento | trascinamento col tasto sinistro |
| trascinamento con due dita | rotella di scorrimento |
| pizzico | zoom |
| doppio tocco | doppio clic; sul margine nero (o in sola visione) passa tra adattato allo schermo e 1:1 (anche un pulsante della barra) |
| tocco con tre dita | mostra o nasconde la barra strumenti |

Il pulsante **modalità trackpad** nella barra fa funzionare lo schermo come il trackpad di un portatile: il dito sposta
il puntatore invece di cliccare dove tocca.

### Tocco diretto (dispositivi iOS)

Per vedere un altro iPhone o iPad. Ogni server ha l'impostazione **Modalità tocco**: *Automatico* (predefinito) usa il
tocco diretto quando il nome del desktop è `iVNC` o contiene "iPhone" o "iPad"; *Computer* e *iOS* impongono l'una o
l'altra modalità. In sola visione non si usa mai.

| Gesto | Azione |
|---|---|
| un dito | tocca lo schermo remoto così com'è: tocco, strisciata, scorrimento, pressione prolungata, trascinamento |
| due dita, pizzico o trascinamento | ingrandisce e sposta la visuale locale (il dispositivo remoto riceve un solo dito) |
| doppio tocco con due dita | adatta allo schermo / 1:1 |
| pulsante Home (barra) | Home: un tocco per premere, tenere premuto per mantenerlo, due tocchi per il doppio clic |
| pulsante blocco (barra) | il tasto di blocco, allo stesso modo |
| tocco con tre dita, o la linguetta sul bordo destro | mostra la barra (si nasconde dopo 3 s) |

Lo schermo parte adattato e non viene disegnato alcun puntatore. Home e blocco sono inviati come tasto destro e tasto
centrale del mouse, come si aspetta iVNC; il server li rilascia al più tardi dopo 5 s.

## Sicurezza

**VNC non è cifrato.** Lo schermo, quello che si digita e gli appunti possono essere letti da altri sulla rete, e
l'autenticazione VNC è debole (DES, contano solo i primi 8 caratteri della password). Usarlo su una rete di cui ci si
fida o, meglio, attraverso un tunnel SSH o una VPN. Non esporre mai un server VNC su Internet.

Con un tunnel SSH il server ascolta solo sul proprio indirizzo di loopback e un computer inoltra una porta:

    ssh -N -L 5901:127.0.0.1:5900 UTENTE@SERVER

`ssh -L` ascolta sul computer in cui viene eseguito: perché iPhone o iPad lo usino, il tunnel deve girare sul
dispositivo stesso, oppure il computer deve inoltrare sulla rete locale (`-L 0.0.0.0:5901:...`), e quell'ultimo tratto
resta in chiaro. Per collegarsi dal dispositivo attraverso una rete non fidata la scelta più semplice è una VPN.

Vale anche per [iVNC](docs/SERVERS.md), un server VNC per un altro dispositivo iOS 6 con jailbreak.

## Compatibilità migliorata con iVNC

[iVNC](https://github.com/drwerke/ivnc) è un server VNC per iOS 6 con jailbreak dello stesso autore. VNCview e iVNC
sono fatti per funzionare insieme:

- VNCview riconosce iVNC dal nome del desktop e passa da solo al **tocco diretto** (impostazione per server
  "Modalità tocco": Automatico / Computer / iOS). Un dito funziona come sul dispositivo; due dita zoomano e spostano la vista.
- La barra ha **Home** (tasto destro di iVNC: tenuto quanto il dito, al massimo 5 s, quindi funzionano Siri e il doppio
  clic per il multitasking) e **Standby** (tasto centrale).
- Il pulsante Informazioni apre un riquadro con fotogrammi/s, KB/s e round trip di rete (misurato con i Fence RFB),
  aggiornato ogni secondo: serve a vedere con cosa lavora l'impostazione `Network` "auto" di iVNC.
- Codifiche: l'H.264 di iVNC mentre lo schermo si muove (vedi [H.264](#h264); provato con un iPhone 3GS),
  e altrimenti quelle software (Tight con JPEG, ZRLE, Hextile, Zlib, RRE, CopyRect, Raw).
- Provato: interoperabilità con pixel identici con iVNC compilato per PC in `make test`; un iPhone 3GS visto da un iPad 4.
- Velocità: VNCview offre Fence e ContinuousUpdates, quindi iVNC manda gli aggiornamenti senza aspettare ogni volta
  una richiesta. **Usa iVNC 0.1.3 o successivo** (la sua impostazione `Network` "auto" regola la finestra di flusso sul
  round trip misurato): in una simulazione sul PC con 150 ms di round trip, 19,7 / 15,0 fotogrammi/s (piccoli / grandi)
  contro 13 con le richieste anticipate. Con iVNC 0.1.2 gli aggiornamenti continui sono più lenti su Wi-Fi con latenza
  alta (10 / 5 fotogrammi/s). La 0.3.0 non è ancora misurata sui dispositivi; con la 0.2.0 (richieste anticipate) un
  iPhone 3GS visto da un iPad 4 dava circa 10 fotogrammi/s con Tight JPEG, col limite nel 3GS (circa 35 ms di cattura
  più 60 ms di JPEG per fotogramma).
- Note su iVNC: un visore alla volta; delle password VNC contano 6–8 caratteri; gli schermi oltre 1024x768 sono inviati
  a metà misura di base (iPad 4: 768x1024); le frecce non hanno effetto su iOS. VNC non è cifrato: usa il tunnel SSH
  predefinito di iVNC, o l'accesso dal Wi-Fi solo su una rete di cui ti fidi.

## Compatibilità

- Condivisione schermo di macOS: attivare "I visori VNC possono controllare lo schermo con la password" e impostare una
  password. L'autenticazione Apple Remote Desktop (nome utente e password) **non è ancora supportata**.
- I server che richiedono TLS / VeNCrypt o altri tipi di sicurezza non sono supportati.
- Note sui server più comuni (in inglese): [docs/SERVERS.md](docs/SERVERS.md).

## Compilazione (Linux x86_64)

Servono una toolchain incrociata in stile Theos (`linux/iphone`) e l'SDK iPhoneOS 9.3. zlib è quella dell'SDK; l'unica
altra libreria è il decoder H.264 di FFmpeg (vedi [THIRD_PARTY.md](THIRD_PARTY.md)), compilato dalla versione ufficiale.

    tools/setup_toolchain.sh        # scarica circa 100 MB e li verifica; in toolchain/
    TC=toolchain tools/build_ffmpeg.sh   # FFmpeg per armv7, armv7s e questo computer
    make TC=toolchain ipa           # build/VNCview.ipa

L'ultima compilazione di FFmpeg, quella per questo computer, permette a `make test` di provare l'H.264; senza, quei test
vengono saltati.

`TC` è la cartella che li contiene; il valore predefinito è `../legacygram/toolchain`, una copia del progetto
Legacygram a fianco. Lo script è copiato e adattato da Legacygram. **L'SDK Apple non è incluso** in questo repository,
e la responsabilità di poterlo usare è di chi compila.

    make test     # test del protocollo sul computer (gcc, python3, zlib; FFmpeg per l'H.264)
    make check    # armv7+armv7s, minos 6.0, simboli, firma, Info.plist, risorse, dati personali
    make tools    # build/lginstall, il programma che installa
    make deb      # debs/*.deb, il pacchetto Cydia (serve dpkg-deb)
    make debcheck # lo crea e ne controlla il contenuto

Icone e immagini di avvio: `python3 -I tools/make_assets.py` (serve Pillow).
Le icone arrotondate del pacchetto Cydia (`res/deb/`) si creano con `python3 -I tools/make_deb_icons.py`.

## Installazione

Ci sono due modi; usarne uno solo. Le due copie hanno lo stesso bundle id, quindi **non installarle entrambe**: prima di
installare l'una, rimuovere l'altra.

### Cydia

Una volta pubblicato: aggiungere in Cydia la sorgente `https://drwerke.github.io/cydia/` e installare **VNCview**. Serve
il jailbreak, non AppSync, e l'app va in `/Applications`.

Se si proviene dalla copia .ipa, eliminare prima quell'app. I server salvati non passano all'app di Cydia: vanno aggiunti
di nuovo, digitando di nuovo le password (le vecchie voci possono restare nel Portachiavi, ma i nuovi server non le
usano).

### AppSync (.ipa)

Il dispositivo deve avere il jailbreak con AppSync Unified e un server SSH.

    make ipa tools
    tools/phone_install.sh root@INDIRIZZO_DISPOSITIVO

Oppure installare `build/VNCview.ipa` con lo strumento preferito (la firma è ad hoc: AppSync serve comunque).

## Licenza

GPL-3.0-or-later, vedi [LICENSE](LICENSE). Fornito "così com'è", senza garanzie di alcun tipo. Oltre ai framework di
iOS e alla zlib di sistema, l'app contiene libavcodec e libavutil di FFmpeg (LGPL-2.1 o successiva), vedi
[THIRD_PARTY.md](THIRD_PARTY.md). In alcuni paesi l'H.264 è coperto da brevetti.
