# Iniezioni SWF per un personaggio addon

Catalogo di tutti gli sprite legati al personaggio, movie per movie, con la
formula del frame usata dal gioco e la struttura di cartelle proposta per la
mod. Gli id sono quelli dei `.cok6` vanilla (dump runtime).

Notazione: `p` = indice personaggio 1-based (`player_type`), `N` = numero di
personaggi vanilla (31 classic, 32 fresh). Un addon `k` (0-based) ha
`p = 33 + k` in fresh e lo slot classic dopo i 31 vanilla.

---

## 1. Come il gioco sceglie il frame delle parti (main.swf `f_SpawnPlayer`)

| Chi | helmet | shield | emblem (belt) |
|---|---|---|---|
| giocatore 1 | 2 | 2 | 2 |
| giocatore 2 | 4 | 4 | 4 |
| giocatore 3 | 3 | 3 | 3 |
| giocatore 4 | 5 | 5 | 5 |
| p ≥ 5 | p+1 | p+1 | p+1 |
| eccezioni | — | (p+1)==18 → 21 | ==23 → 19, ==18 → 23, ==31 → 18 |
| NPC | r4 | r4 | r4 |

Ogni parte nel frame 1 chiama `_root.f_Helmet/f_Shield/f_Emblem/f_Belt/f_Flag/f_Wings/f_Weapon(this)`
→ `gotoAndStop(playerclip.<campo>)` (`f_Belt` usa `emblem`). In player_new dopo c'è
`AttachSkinGraphic(this, slot)` (skin PNG del workshop, 39 slot).

**Problema per gli addon:** `p+1 = 34+` collide con frame già usati dagli NPC
(gli helmet hanno 40 frame, il 120-frame #2165 è un caso speciale).
**Implementato (5.4.0):** `f_SpawnPlayer` mette per l'addon `k` (0-based)
`helmet = shield = emblem = 175 + k`, e i personaggi workshop (spostati dagli
addon) tornano ai loro frame vanilla `p + 1 - K`. Ogni sprite parte riceve i
frame fino a `175 + K - 1`; il ritratto HUD #167 anche `275 + k` (fresh).
Codice: `src/SWF/CharacterSprites.cpp`, `src/Characters/CharacterGraphics.cpp`.

---

## 2. player_new.swf (fresh) — 39 slot skin

Frame = vedi tabella sopra. "33 fr" = 1 vuoto + 32 personaggi.

| Slot | Sprite | Frame | Parte | Campo |
|---|---|---|---|---|
| 1 | #172 | 40 | elmo frontale | helmet |
| 2 | #619 | 40 | elmo (vista alternativa) | helmet |
| 3 | #730 | 40 | retro elmo | helmet |
| 4 | #881 | 40 | elmo | helmet |
| 5 | #832 | 40 | elmo 3/4 | helmet |
| 13 | #311 | 40 | elmo | helmet |
| 14 | #344 | 40 | elmo | helmet |
| 36 | #2165 | 120 | elmo speciale (anche ritratto menu #357) | helmet |
| 37 | #2164 | 40 | elmo speciale | helmet |
| 39 | #2169 | 40 | elmo speciale (vuoto per Knight, da verificare) | helmet |
| — | #2023 | 6 | elmo senza slot skin | helmet |
| 6 | #130 / #458 | 38 / 33 | fascia busto | emblem |
| 7 / 8 / 9 | #129 / #490 / #669 | 33 | fascia colorata (varianti) | emblem |
| 10 | #763 | 40 | corpo | emblem |
| 15–20 | #1142 #1488 #1409 #1644 #1782 #1837 | 33 | busto / corpo (viste) | emblem |
| 21–35 | #1190 #1355 #1433 #1458 #1512 #1536 #1668 #1601 #1703 #1271 #1379 #1166 #1742 #1806 #1861 | 33 | braccia, mani, gambe, piedi | emblem |
| — | #132 | 23 | cintura senza slot | emblem |
| 11 | #550 | 42 | scudo (bordo) | shield |
| 12 | #59 | 46 | scudo (faccia) | shield |
| 38 | #499 | 112 | arma (skin) | weapon |
| — | #278 | 178 | arma | weapon |
| — | #70 | 7 | bandiera | flag |
| — | #74 | 2 | ali | wings |

Arma, bandiera e ali **non** sono per personaggio (dipendono dall'oggetto
equipaggiato): niente da iniettare, salvo l'arma iniziale nel save.

## 3. player.swf (classic) — nessuno slot skin

Frame = stessa tabella (classic: 31 personaggi → belt da 31 frame).

| Gruppo | Sprite | Frame | Campo |
|---|---|---|---|
| elmo (viste testa) | #76 #334 #350 #458 #536 #946 #1202 #1278 #1430 #1562 #1615 | 31 | emblem (`f_Belt`) |
| braccia/mani/gambe/piedi/busto | #968 #991 #1069 #1150 #1173 #1225 #1249 #1301 #1324 #1388 #1453 #1487 #1524 #1585 #1638 | 31 | emblem |
| elmo | #138 (59) #429 (36) #574 (32) #640 (37) #686 (36) #1800 (6) | — | helmet |
| scudo | #102 #484 | 32 | shield |
| altri a 31 frame | #1718 (in #1719 'body'), #1721, #1884, #1938 'body' (root, con label) | 31 | da verificare |
| arma / flag / ali | #243 (112) / #44 / #38 | — | non per personaggio |

Nota: in classic le viste della testa passano da `f_Belt` (frame = emblem),
non da `f_Helmet`.

## 4. main.swf (HUD e dati)

| Cosa | Sprite / dato | Frame | Formula |
|---|---|---|---|
| ritratto HUD | #167 `pic` | 174 | `helmet` (classic) / `helmet + 100` (fresh) |
| sfondo ritratto HUD | #98 `picbg` | 37 (label `fixme_painter` 33) | `helmet` |
| sfondo oggetto HUD | #231 `itembg` | 37 | `helmet` |
| colore personaggio | array `char_colors[p]` | — | RGB, dimensione `num_characters+1` |
| colore LED controller | array `controller_colors[p]` | — | idem |

## 5. map.swf / map_new.swf

| Cosa | Sprite | Frame | Formula |
|---|---|---|---|
| ritratto sidebar / stats / sblocco personaggio | map #290 `pic`, map_new #763 `pic` | 176 | `p + 3` classic, `p + 103` fresh (stesso layout del lobby #180) |
| colore segmento mappa | map_new #689 | 5 | per colore giocatore, **non** per personaggio |

Usato da `stats1.character.pic`, `sidebar.character.pic` e
`f_CharacterUnlockScreen`.

## 6. lobby.swf

| Cosa | Sprite | Frame | Formula |
|---|---|---|---|
| ritratti selezione (`portrait_top/mid/bot`) | #180 | 176 | `p + 3` / `p + 103` — **già iniettato da HookCrashers** |
| riquadro `portrait` | #46 (in #48) | 177 | stato del riquadro (join/fail), non personaggio |
| colore LED | `controller_colors` | — | vedi main |

## 7. menu.swf / pause.swf

| Cosa | Sprite | Frame | Formula |
|---|---|---|---|
| ritratto scheda | menu #357 `portrait` (in #647) | 142 (label `player_new` 101) | `portraitnum` impostato dal nativo; slot skin 36 |
| ritratto | menu #47 (in #49) | 177 | stesso layout del lobby #180 (da confermare) |
| elmi nemici pausa/menu | vari | — | valori fissi, non per personaggio: skip |

---

## 8. Struttura cartella (un unico SWF per personaggio)

```
mods/<NomeMod>/characters/<id>/
  character.json      # base, colori, flag classic/fresh
  character.swf       # TUTTA la grafica, sprite esportati per nome
```

Nomi export dentro `character.swf` (il loader li cerca per nome; se uno
manca usa il frame del personaggio `base`):

| Export | Destinazione |
|---|---|
| `portrait_classic` | lobby #180 (frame classic); anche mappa se manca `map_classic` |
| `portrait_fresh` | lobby #180 (frame fresh); anche mappa se manca `map_fresh` |
| `map_classic` / `map_fresh` | map #290 / map_new #763 (scala diversa dal lobby in classic) |
| `hud_classic` / `hud_fresh` | main #167 (`helmet` / `helmet+100`) |
| `hud_bg` / `hud_itembg` | main #98 / #231 |
| `menu_classic` / `menu_fresh` | menu #357, ritratto della scheda giocatore (`stats`) |
| `menu_icon` | menu #47, icona sopra la scheda in Fresh (`pbp_charicons_stats`) |
| `new_slot01` … `new_slot39` | player_new, slot skin 1–39 (sezione 2) |
| `new_helmet`, `new_belt` | player_new, le due parti senza slot skin (elmo e cintura). Il nome non dipende dagli id degli sprite, che cambiano tra versioni del gioco; `new_<sprite id>` funziona ancora come alternativa |
| `old_<id>` (es. `old_76`, `old_968`, `old_138`, `old_102`) | player classic, per sprite id vanilla (sezione 3) |

Per ogni addon il log dice quante parti del corpo vengono da `character.swf` e
quali usano la grafica del personaggio `base`
(`Character 'x' player_new: 39/41 body parts from character.swf; base character art for: ...`).

Il loader, per ogni movie che si carica, fa `Import` dal solo
`character.swf` degli export che servono a quel movie (player_new prende solo
`new_*`, lobby solo `portrait_*`, ecc.) e li piazza con `AddPlacement` nel
frame dell'addon. Un unico file da distribuire e da aprire in Flash/JPEXS.

`character.json` (estratto):

```json
{
  "base": 1,
  "magic": 4,
  "color": "#3FA535",
  "controller_color": "#00FF00"
}
```

- `base`: personaggio originale (1–32) da cui viene la grafica mancante.
- `magic`: personaggio originale (1–32) di cui l'addon usa la magia; se manca
  vale 7 (le frecce del ladro).
- `effect`: `"bleed"` fa sanguinare i nemici colpiti dalla magia (sotto).
- `color` / `controller_color`: colore del personaggio e luce del controller.

### Magia propria

Danno, elemento, suoni, scia e mosse sono quelli della magia scelta con
`magic`. Questi export ne sostituiscono i disegni (quelli mancanti restano
originali):

| Export | Cosa disegna | Durata |
|---|---|---|
| `magic_splash` | magia a terra, un passo della catena | una volta |
| `magic_projectile` | proiettile in aria | si ripete |
| `magic_impact` | dove il proiettile colpisce | una volta |
| `magic_jump` | salto magico | una volta |
| `magic_bleed` | effetto sul nemico che sanguina, con `"effect": "bleed"` | una volta, ripetuto a caso sul corpo |

- Ogni export è uno sprite animato; con un fotogramma solo resta visibile 20
  fotogrammi. L'origine (0, 0) di splash e salto è a terra, y negativa in alto;
  proiettile e impatto sono centrati. Si disegna rivolto a destra.
- In `magic_splash` le etichette di fotogramma `hit` e `chain` dicono quando
  colpisce e quando parte il passo successivo, 65 px più avanti (senza
  etichette: fotogrammi 3 e 5). L'area colpita è quella delle frecce.
- `magic_splash` non vale per i personaggi la cui magia a terra non è una
  catena: 2, 11, 12, 15, 19, 29, 30, 31 e 32 (il log lo segnala).
- Il sanguinamento è il veleno (stessa durata, forza e resistenze dei nemici)
  con tinta rosso scuro e gocce di sangue, o `magic_bleed`, al posto delle bolle
  verdi. Lo causa solo la magia senza elemento: con `magic` 1, 2, 3, 4, 11, 24 o
  26 non funziona (il log lo segnala). Se le gocce sono disattivate nelle
  impostazioni del gioco si vedono le sue scintille.

## 9. Regole per chi disegna

- Ogni export si disegna **nello spazio dello sprite di destinazione** (matrice
  identità): apri il frame vanilla in JPEXS e disegna sopra le stesse coordinate.
- L'export sostituisce solo il *disegno* del frame (shape e sprite di sola
  grafica); bandiera, ali, sotto-parti e istanze con nome restano.
- Se un export manca si usa il frame del personaggio `base` di `character.json`.
- Per far sparire un pezzo esporta una shape trasparente.
- `portrait.swf` / `portrait_classic.swf` (vecchio formato) funzionano ancora
  nel lobby; gli export `portrait_*` hanno la precedenza.
- Menu: il nativo manda la scheda (#357) e l'icona (#47) al frame `p` (Classic)
  o `p + 100` (Fresh); i frame Fresh degli addon sono inseriti dopo il 132 (gli
  slot workshop seguono), quelli Classic sono `33 + k`.
- Mod Lee Mirea: `mods/LeeMirea/tools/MakeCharacter.cpp` prende tutti i pezzi
  del Green Knight dagli SWF del gioco e li ricolora viola; il ritratto viene da
  `art/portrait.svg`, convertito in forme vettoriali da `tools/svg2swf.py`.
