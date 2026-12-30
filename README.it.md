<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# VNCview 0.1.0

<img src="res/artwork.png" width="128" alt="Icona di VNCview">

**Un client VNC (RFB) per iPhone e iPad con iOS 6.** Software libero, fornito così com'è, senza alcuna garanzia.

Versione inglese: [README.md](README.md).

## Dispositivi

Dispositivi armv7 e armv7s con iOS 6, con jailbreak e AppSync Unified: iPhone 3GS, 4, 4S, 5; iPad 2, 3, 4; iPad mini
(1ª generazione). Un solo pacchetto per iPhone e iPad. Niente arm64, niente armv6.

**La 0.1.0 è una prima pre-release.** "Si compila" e "supera i test sul computer" non vuol dire che una funzione sia
stata provata su un dispositivo: si consideri non provata, salvo indicazione nel [changelog](CHANGELOG.md).

## Funzioni

- RFB 3.3, 3.7 e 3.8 (il 3.889 di Apple è trattato come 3.8).
- Codifiche: Tight (anche JPEG), ZRLE, Hextile, Zlib, RRE, CopyRect, Raw; cambio di dimensione del desktop.
- Autenticazione VNC con password (e server senza autenticazione). Le password stanno nel Portachiavi.
- Puntatore remoto col tocco, con modalità trackpad; zoom e spostamento.
- Tastiera a schermo con i tasti speciali (Esc, Tab, Ctrl, Alt, Cmd/Super, frecce, tasti funzione...).
- Appunti di testo (Latin-1, come prevede il protocollo).
- Interfaccia per iPhone e iPad; italiano e inglese.

## Gesti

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

## Compatibilità

- Condivisione schermo di macOS: attivare "I visori VNC possono controllare lo schermo con la password" e impostare una
  password. L'autenticazione Apple Remote Desktop (nome utente e password) **non è ancora supportata**.
- I server che richiedono TLS / VeNCrypt o altri tipi di sicurezza non sono supportati.
- Note sui server più comuni (in inglese): [docs/SERVERS.md](docs/SERVERS.md).

## Compilazione (Linux x86_64)

Servono una toolchain incrociata in stile Theos (`linux/iphone`) e l'SDK iPhoneOS 9.3. zlib è quella dell'SDK; non ci
sono altre librerie.

    tools/setup_toolchain.sh        # scarica circa 100 MB e li verifica; in toolchain/
    make TC=toolchain ipa           # build/VNCview.ipa

`TC` è la cartella che li contiene; il valore predefinito è `../legacygram/toolchain`, una copia del progetto
Legacygram a fianco. Lo script è copiato e adattato da Legacygram. **L'SDK Apple non è incluso** in questo repository,
e la responsabilità di poterlo usare è di chi compila.

    make test     # test del protocollo sul computer (gcc, python3, zlib)
    make check    # armv7+armv7s, minos 6.0, simboli, firma, Info.plist, risorse, dati personali
    make tools    # build/lginstall, il programma che installa

Icone e immagini di avvio: `python3 -I tools/make_assets.py` (serve Pillow).

## Installazione

Il dispositivo deve avere il jailbreak con AppSync Unified e un server SSH.

    make ipa tools
    tools/phone_install.sh root@INDIRIZZO_DISPOSITIVO

Oppure installare `build/VNCview.ipa` con lo strumento preferito (la firma è ad hoc: AppSync serve comunque).

## Licenza

GPL-3.0-or-later, vedi [LICENSE](LICENSE). Fornito "così com'è", senza garanzie di alcun tipo. Oltre ai framework di
iOS l'unica libreria usata è la zlib di sistema.
