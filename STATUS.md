# Port PS Vita: stato

Ultimo aggiornamento: 2026-11-10. **I test si fanno solo sulla console** (Vita3K non è più usato).

## In breve

La VPK si costruisce in Docker. In Vita3K il gioco si avvia, controlla ROM e file PC (tutti validi), avvia vitaGL,
compila gli shader Cg, apre audio e scheda audio arcade e presenta frame. Poi Vita3K stesso crasha traducendo il
world shader: è un limite dell'emulatore, non un errore del gioco. **Sulla console vera non è ancora stato visto
funzionare.** Il primo tentativo, una build più vecchia, ha bloccato tutta la Vita; i log di quel tentativo non sono
ancora stati letti.

## Come si usa

| Passo | Comando |
|---|---|
| Build (immagine Docker la prima volta) | `vita/build.sh` → `build-vita/hotd-rewrithe.vpk` |
| Dati dai file del giocatore | `vita/repack.sh hotd.zip "<...>.cue"` → `build-vita/data/hotd-rewrithe/` (166 MB) |
| Test del compilatore Cg (Vita3K o console) | `vita/build.sh shadertest` → `build-vita-shadertest/shadertest.vpk` |
| Console: indirizzo, VPK, dati, eboot, log | `vita/console.sh ip <ip>`, `vpk`, `data`, `install`, `pull` |

Sulla console:
- `ux0:data/hotd-rewrithe/` contiene `hotd.zip`, `pc/` e `pc/Music/`.
- Serve anche `ur0:data/libshacccg.suprx`.
- I log stanno in `ux0:data/hotd-rewrithe/`: `vita_boot.txt`, `stderr.txt` e `settings/hotd.log`.

## Fatto

- [x] Docker: VitaSDK pinnato per digest, vitaGL `c2b3b8ab` (NO_DEBUG, NO_SPLASHSCREEN), Musashi, SCSP di MAME,
      stb e dr_libs agli stessi commit della CI, m68kops generato nell'immagine.
- [x] CMake: target Vita (`HOTD_GAME_ONLY`); tutti i sorgenti compilano; link con `--wrap` (main, SDL_GL_*, finestra,
      printf, malloc), pthread whole-archive e padding del segmento testo per `vita-elf-create`.
- [x] Repack in Python: estrae dal `.cue`/`.bin` (o da una cartella installata) i 156 file verificati più altri 38 file
      del gioco e ripping dell'audio CD in OGG (tracce 2 e 6 scambiate come fa il setup originale).
- [x] VPK: eboot, param.sfo (`HOTD00001`, APP_VER dalla versione del progetto, ATTRIBUTE2=12), LiveArea neutra
      (mirino, nessuna grafica del gioco), cartella `data/` del gioco.
- [x] Avvio: clock al massimo, heap newlib da 300 MB, gioco su un thread con stack da 4 MB, argomenti verso
      `ux0:data/hotd-rewrithe`, finestra fissa 960×544.
- [x] Log: `vita_boot.txt` (passi d'avvio, eccezioni non gestite, out-of-memory con dimensione e uso dell'heap);
      con `ux0:data/hotd-rewrithe/bigalloc.txt` presente, anche ogni allocazione da 128 KB in su con il chiamante.
- [x] Grafica: percorso OpenGL ES del port Quest più lo shim `render/gl_vita.cpp` su vitaGL:
      - i 13 shader GLSL 3.30 riscritti in Cg (`render/vita_shaders.cpp`); compilano tutti con il compilatore della
        console e finiscono nella cache `ux0:data/hotd-rewrithe/shaders/`;
      - `gl_VertexID` come attributo 15;
      - `gl_FragCoord` da WPOS;
      - texture array come atlante 2D;
      - texture R16UI come luminanza+alfa, upload float/half/interi convertiti.
- [x] printf su stb_sprintf: la newlib della VitaSDK non ha `%zu` e crashava.
- [x] Uniform sicuri su vitaGL: le location sono dello shim (vitaGL usa puntatori a record che libera); ogni scrittura
      è tagliata alla dimensione dichiarata nel Cg; tutti gli array uniform sono `float4` (vitaGL scriveva gli array
      `float`/`float3` oltre il buffer, nella heap di newlib).
- [x] VPK da 28 a 12 MB: eboot senza simboli, niente font e testi di cinese e giapponese, solo le icone PlayStation.
- [x] Build `vita/build.sh gldebug`: vitaGL con i controlli e il log degli errori, heap di vitaGL sorvegliate.
- [x] Memoria:
      - pagine degli sprite PC decodificate solo quando servono, con cache LRU da 24 MB (prima ~290 MB);
      - regioni ROM arcade condivise tra i lettori (`readShared`);
      - niente sfondo animato e niente runtime per le anteprime delle impostazioni.

## Da fare (in ordine)

1. **Console:** leggere i log del primo crash e provare questa build.
2. Verificare a schermo:
   - verso di `gl_FragCoord` (`vglFrag`) su framebuffer e FBO;
   - ordine delle matrici (`mul(v, M)`);
   - atlante delle texture arcade e PC.
3. Memoria ancora da ridurre:
   - `Host::load` copia di nuovo le regioni ROM dentro `Mem`;
   - il frontend rilegge `main_data`;
   - pre-caricamento in background del mondo del capitolo 1.
4. Prestazioni: il world shader legge fino a ~12 texture per pixel con il filtro arcade; si può partire con Filter
   Off sulla Vita, mezza precisione dove possibile, risoluzione interna ridotta.
5. Comandi:
   - mappatura del pad Vita (SDL lo vede come "PSVita Controller");
   - touch frontale come pistola (eventi touch → mouse di SDL);
   - pannello posteriore per ricaricare.
6. Pacing a 30/60 fps con `sceDisplayGetVcount` (vedi la skill `vita-port`).
7. Online (SceNet non inizializzato), aggiornamenti e collegamenti desktop: esclusi sulla Vita.

## Tolto o ridotto sulla Vita (finora)

- Draw Depth "Arcade Sort", key band per pixel, texture pack, id di debug: assenti dal world shader Cg.
- Filtro CRT, VR: non compilati per la Vita.
- Sprite 2D: niente look marrone, niente colore del sangue e niente Rainbow Blood sulle pagine sprite.
- Microtexture arcade e tagli "Clean Edges"/"Dithered": il world shader Cg usa il taglio "Smooth".
- Sfondo animato del menu: Auto lo spegne sulla Vita (SGX543 trattata come grafica debole).
- Lingue: niente cinese e giapponese.
- Foto dei personaggi extra di PC Mode: non generate sulla console (~100 MB di texture); usate se presenti in
  `settings/pmportraits_*` (copiabili da un'installazione PC).
