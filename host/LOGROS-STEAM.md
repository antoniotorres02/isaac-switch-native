# Logros de Steam desde la Switch: estudio de viabilidad

Fecha: 2026-12-10. Sólo investigación: no se ha escrito código en el repo ni se ha
hecho logon en Steam con ninguna cuenta. La única llamada a Steam fue anónima, al
endpoint público `GetGlobalAchievementPercentagesForApp` (sin clave ni cuenta).

## Veredicto: **sí, con condiciones**

El cliente CM que ya lleva el NRO (websocket TLS, logon con *refresh token*,
cabeceras protobuf con `jobid_source`) basta para hablar el protocolo de
estadísticas del cliente de Steam. Hacen falta dos mensajes nuevos
(`ClientGetUserStats` 818 y `ClientStoreUserStats2` 5466), un parser de
KeyValues binario para el *schema* y un lector de la sección 1 de las partidas.
ASF Achievement Manager hace exactamente eso con SteamKit2, sin estar "en juego".
En el schema en caché de Isaac **ningún logro tiene `permission`**, así que el
cliente puede marcarlos todos (no hay logros "protegidos").

Condiciones:

1. **Términos de uso.** El SSA prohíbe emular protocolos de Valve (§2.G) y
   "falsear estadísticas de juego" (§4.C). La sync de Cloud ya incumple lo
   primero. Subir logros ganados de verdad en la consola es defendible, pero es
   una zona gris y la cuenta queda expuesta (§4.D).
2. **Mods.** El port aplica el parche de upstream "round 81": `SetReadOnly` se lee
   siempre como falso y los logros se desbloquean **también con mods**, cosa que
   el juego de PC no permite hasta vencer a Mom. Antes de subir nada hay que
   decidir qué hacer con eso (ver Riesgos).
3. **Sentido único al empezar**: consola → Steam y sólo añadir bits, nunca
   quitarlos. Steam → consola sólo después y como opción, porque reescribe la
   partida.
4. Probarlo antes con una cuenta desechable y un juego gratuito (ver Verificación).
   El primer `Store` real sobre 250900 sólo puede hacerse con la cuenta del
   usuario, ya que una cuenta desechable no tiene el juego.

## Qué hay ya en el port y en upstream

| Pieza | Dónde | Reutilizable para |
| --- | --- | --- |
| TLS, websocket, framing `[emsg\|0x80000000][hlen][hdr][body]`, Multi con gzip | `native/native_steamcm.c`, `native_steamproto.c` | todo el transporte |
| Logon `CMsgClientLogon` 5514 (token en el campo 108, `client_os_type` 16) | `cm_logon()` | sin cambios |
| Cabecera con `steamid`(1), `client_sessionid`(2), `jobid_source`(10) | `cm_header()` | 818/5466 necesitan un job id |
| Mensaje "plano" con espera por EMsg y eresult en el cuerpo | `cm_owns()` (857→858) | patrón exacto para 818→819 y 5466→821 |
| Escritor y lector protobuf (`isaac_pbw_*`, `isaac_pbr_*`) | `native_steamproto.h` | cuerpos de 818/5466 y respuesta 819 |
| Motor de sync, ciclo pull/push, panel − y + | `native_steamsync.c`, `native_switch.c` | en qué momento llamar |
| Prototipo Python del cliente CM | `steam_cloud_cm.py` (`pb()`, `pb_decode()`, `CM.logon`) | probar primero en host |
| Formato de `rep+persistentgamedataN.dat` | upstream `scripts/recomp/assets/make_unlocked_save.mjs`, `native/decomp/pgd_pure_helpers.*` | leer los logros |
| Checksum de la partida (CRC no estándar) | upstream `scripts/decomp/pgd-pure-model.mjs` | sólo para Steam → consola |

Lo que **no** sirve: la API de Steam del juego está anulada. `host_shims_steam.c`
devuelve NULL en cualquier accesor `SteamXxx()` salvo los dos del init, así que el
juego toma su rama de "Steam no está" y nunca llama a `SetAchievement`/`StoreStats`.
Interceptar esas llamadas exigiría una vtable falsa de `ISteamUserStats` con las
limpiezas de pila correctas (upstream ya se quemó con `ISteamApps`, que tenía pops
distintos), o un hook en `TryUnlock` (`0x0093eeb0` en la 1.9.7.20; `0x00929a20` en la
.17), que depende de la versión. **Es más sencillo y robusto leer la partida** al
sincronizar: los bytes de logro ya están en el disco.

### Formato de los logros en la partida (de upstream, sin verificar en consola)

- Cabecera de 16 bytes `ISAACNGSAVE09R…`. La sección 1 lleva el id en el offset 20
  (=1, logros), la capacidad en el 24 y el número de entradas en el 28. Los bytes
  empiezan en el 32, uno por logro.
- Recuento compilado: `0x282` = 642 (índice 0 centinela + logros 1..641). Un byte
  con signo `> 0` significa desbloqueado; el escritor pone 1.
- Checksum: el último dword, calculado sobre `[0x10, len-4)` (sólo hace falta al escribir).

### Correspondencia con Steam (medida)

- `GetGlobalAchievementPercentagesForApp?gameid=250900` (público) devuelve **641
  nombres de API, todos numéricos, "1".."641", sin huecos**. La wiki dice que en PC
  "cada logro de Steam corresponde exactamente a un secreto". Por tanto el byte `i`
  de la sección 1 corresponde al logro de API `"i"`. Es una deducción; confirmarla
  con un logro conocido (ver Verificación).
- El schema que el cliente de Steam de este PC tiene en caché
  (`appcache/stats/UserGameStatsSchema_250900.bin`, 177.117 bytes, `version` 31; sólo
  se leyó el schema, no las estadísticas del usuario) contiene 22 stats: 21 de tipo
  `ACHIEVEMENTS` (32 bits cada una, la última con 21) y la stat 7 `INT "version"`. Hay
  641 bits, **ninguno con `permission`**. El orden **no es aritmético**: 477 de los
  641 no siguen `(stat-1)*32+bit+1`. Hay que leer el schema para pasar de `"N"` a
  `(stat_id, bit)`.

## Cómo funcionaría, paso a paso (consola → Steam)

Se haría después de un push correcto (al cerrar el juego y con la A del panel), en
la misma sesión CM, que ya está autenticada y con la propiedad comprobada:

1. **Leer la consola.** Para cada `rep+persistentgamedata{1,2,3}.dat` existente y con
   checksum válido, leer la sección 1 y unir los bits 1..641. Los logros de Steam son
   por cuenta y en PC desbloquear en cualquier ranura los concede.
2. **Pedir el estado a Steam**: EMsg **818** `CMsgClientGetUserStats`. Cabecera con
   `jobid_source`. Cuerpo: `game_id`(1, fixed64) = 250900, `crc_stats`(2) = 0 la
   primera vez (o el crc guardado), `schema_local_version`(3) (opcional),
   `steam_id_for_user`(4, fixed64) = steamid propio.
3. **Respuesta**: EMsg **819** `CMsgClientGetUserStatsResponse`. **El eresult va en el
   cuerpo (campo 2)**, no en la cabecera (13): es el mismo fallo que ya hubo con el
   logon. También trae `crc_stats`(3), `schema`(4, bytes: KeyValues binario),
   `stats`(5) con `{stat_id(1), stat_value(2)}` repetido y `achievement_blocks`(6) con
   `{achievement_id(1), unlock_time(2) fixed32 repetido}`.
4. **Parsear el schema** (KeyValues binario, tipos 0/1/2/3/7 y fin 8, unas 150 líneas
   de C): `stats/<stat_id>/type == ACHIEVEMENTS|4` → `bits/<bit>/name` (= "N") y
   `permission`. Si un bit trae `permission & 3`, **no tocarlo** (es la regla de SAM).
   Construir la tabla N → (stat_id, bit) y guardarla en la SD junto al `crc_stats`.
5. **Calcular el diff**: bits que tiene la consola y Steam no. Si está vacío, terminar.
6. **Escribir**: EMsg **5466** `CMsgClientStoreUserStats2` con cabecera con
   `jobid_source` y cuerpo `game_id`(1) = 250900, `settor_steam_id`(2) =
   `settee_steam_id`(3) = steamid propio, `crc_stats`(4) = el de 819,
   `explicit_reset`(5) = false, y `stats`(6) con `{stat_id, stat_value}` sólo para las
   stats afectadas. **`stat_value` es el valor de 32 bits de 819 con los bits nuevos
   añadidos (OR)**, nunca un valor construido de cero. No tocar la stat 7.
   Todo va en un único mensaje (21 stats como mucho): la doc de StoreStats pide
   frecuencia "de minutos".
7. **Respuesta**: EMsg **821** `CMsgClientStoreUserStatsResponse` con `eresult`(2),
   `crc_stats`(3), `stats_failed_validation`(4) `{stat_id, reverted_stat_value}` y
   `stats_out_of_date`(5). Con `eresult` 1 y sin fallos, registrar
   "N logros subidos". Con `out_of_date` o un fallo de validación, volver al paso 2
   **una vez** y abandonar si se repite. Puede llegar además un `ClientStatsUpdated`
   (5467) que se ignora.
8. **No enviar `ClientGamesPlayed`** (742/5410). ASF Achievement Manager no lo envía
   y su `aset` funciona. Enviarlo cambia el estado "jugando" del perfil y suma horas,
   y eso entra en "falsear tiempo de juego" (§4.C).

Detalles del port que hay que cambiar:

- **Tamaño de los buffers**: el schema ocupa unos 177 KB. Con `WS_RECV_MAX` y
  `REPLY_MAX` de 64 KiB (`native_steamcm.c:76-79`), un 819 sin comprimir se descarta
  como demasiado grande y uno dentro de un Multi gzip se descomprime (`GUNZIP_MAX`
  256 KiB) pero `cm_on_msg` lo tira por `blen > REPLY_MAX`. **En los dos casos se
  pierde sin avisar.** Hay que subirlos (512 KiB a 1 MiB en BSS) o evitar el schema
  enviando el `crc_stats` guardado. Que Steam omita el schema cuando el crc coincide
  es **suposición sin verificar**.
- `cm_wait_for(…, NULL, …)` actualiza el `session_id` con cualquier mensaje que
  espere sin método. Para 819/821 conviene comprobar `jobid_target`(11) en la cabecera.
- Interfaz nueva en `native_steamsync`: un `achievements_push(save_dir)` con el mismo
  patrón de transporte que `cm_owns`, un ajuste `steam_achievements=1` en
  `settings.ini`, una línea en el panel y en `browsing-last-run.txt`, y un fichero
  `saves/steam-achievements-state.txt` con lo último subido (para no reintentar en
  bucle).

## Steam → consola (opcional, segunda fase)

Los bits que Steam tiene y la ranura no se ponen a 1 en la sección 1, se recalcula el
checksum (`pgd-pure-model.mjs`, CRC con tabla propia) y se hace antes de que el juego
abra las partidas, después del pull. Es lo mismo que hace en PC Alt+F2 en el menú de
secretos ("si tienes logros de Steam de secretos no desbloqueados en el juego, se
desbloquean"). Riesgos: reescribir una partida que luego sube la sync de Cloud, ranuras
vacías que no hay que crear, y un desbloqueo sin el progreso asociado. Debe ser opcional,
por ranura, con copia en `save_backups/` y probado antes en el juego de PC (la
partida editada tiene que cargar sin "CORRUPT DATA").

## Estimación (horas de trabajo de agente/desarrollador)

| Tarea | Horas |
| --- | --- |
| Prototipo en `steam_cloud_cm.py`: `stats-get` (sólo lectura, volcado del schema y diff con las partidas) y `stats-set --dry-run` | 4–6 |
| Pruebas con cuenta desechable y juego gratuito (Store real) | 2–3 |
| C: parser KeyValues binario + tests contra el `.bin` en caché | 3–4 |
| C: buffers, 818/819/5466/821, eresult en el cuerpo, comprobación del job | 3–4 |
| C: lector de la sección 1 (y validación del checksum) + unión de ranuras | 2–3 |
| Integración: push, panel, settings, estado, log, `--no-steam` sin nada de esto | 4–6 |
| Tests de host con un Steam falso (ampliar `tools/test_switch_steamsync.py`) | 3–4 |
| Consola: build, envío y verificación con la cuenta real | 2–3 |
| Documentación (`STEAM-CLOUD.md`, AGENTS) | 1–2 |
| **Total consola → Steam** | **24–35 h** |
| Steam → consola (checksum en C, escritura segura, pruebas en PC y consola) | +8–12 h |

## Riesgos

- **Cuenta (SSA)**: §2.G (no emular protocolos), §4.B/§4.C (software de terceros no
  autorizado; "falsear estadísticas"; "progreso sin intervención humana real") y §4.D
  (Valve puede cerrar la cuenta sin aviso). SAM y los plugins de ASF llevan años
  haciéndolo; no se ha encontrado ninguna ola de baneos documentada por logros en juegos
  sin VAC, pero eso **no es una garantía**. Isaac no tiene VAC.
- **Mods en el port**: el parche round 81 (en `versions/1.9.7.20/upstream.patch`,
  `0x0093ee74`) deja desbloquear con mods antes de Mom, y los mods de Lua pueden pedir
  desbloqueos. Que la API de Repentance+ exponga `TryUnlock` a mods **no está
  verificado** (REPENTOGON sí la tiene). Opciones: no subir logros de sesiones con mods
  activos hasta que la partida tenga el logro de Mom's Heart, o quitar el parche para
  los builds con sync de logros. Lo tiene que decidir el usuario.
- **Subida masiva**: si las partidas de la consola vienen de un PC o tienen mucho
  progreso nuevo, el primer push desbloquea decenas de logros con la misma marca de hora.
  El protocolo no permite poner fecha. Webs como AStats/Steam Hunters marcan esos
  perfiles. Hay que avisar en pantalla antes de la primera subida.
- **Pisar bits**: un `stat_value` construido sin el valor actual borraría logros. Por
  eso se hace siempre OR sobre el 819 recién leído, nunca `explicit_reset`, y nunca se
  escribe una stat que no cambia.
- **Irreversible en la práctica**: quitar un logro exige otro Store (SAM puede hacerlo),
  pero las notificaciones a amigos y las fechas ya habrán salido.
- **Límite de frecuencia**: StoreStats "puede tener límite; del orden de minutos". Una
  subida por sesión y por pulsación de A en el panel.
- **Schema que cambia**: si un parche añade logros, cambian el crc y la tabla. Nunca hay
  que usar una tabla vieja con un crc nuevo.
- **Token**: el mismo *refresh token* en claro de la SD ahora también puede escribir
  logros.

## Qué verificar antes de publicarlo, y cómo hacerlo sin riesgo

1. **Sólo lectura con la cuenta real** (inocuo): `steam_cloud_cm.py stats-get` muestra
   el eresult de 819, el tamaño del schema y si llega dentro de un Multi gzip, la tabla
   N→(stat, bit), si alguna `permission` es distinta de cero y el diff con las partidas
   de `build/`. Comprobar que la tabla coincide con el `.bin` en caché.
2. **Cuenta desechable + juego gratuito sin VAC y con logros** (comprobar en SteamDB
   que no tiene VAC ni logros protegidos): un logro → 821 `eresult 1` → visible en el
   perfil. Repetir el mismo Store (idempotente), subir un segundo logro de otra stat y
   comprobar que el primero sigue, y mandar a propósito un `crc_stats` incorrecto para
   ver la respuesta. Así se confirma también que no hace falta `ClientGamesPlayed` en
   2026.
3. **Correspondencia byte i ↔ logro "i"**: elegir un logro concreto (p. ej. el 641
   "Item Info" que cita upstream), comprobar que su byte en la partida está a 1 y que
   el nombre de API 641 es ese logro en la página de estadísticas.
4. **Cuenta real, un solo logro**, con permiso explícito del usuario: si el diff no está
   vacío, subir sólo el primero, comprobarlo en el perfil y después el resto.
5. **Consola**: NRO con `steam_achievements=1`. El panel muestra "N logros subidos", el
   log tiene el eresult, y un segundo push dice 0. Probar también sin red y con el token
   revocado.
6. Build `--no-steam`: ningún símbolo ni cadena de stats (como se mide hoy).

## No verificado

- Que Steam acepte hoy 5466 sin `ClientGamesPlayed` (sólo se sabe que ASF AM no lo envía).
- Que 819 omita el schema cuando el `crc_stats` coincide, y el tamaño real del 819 por CM
  (el `.bin` en caché es lo que guarda el cliente de Steam, posiblemente idéntico).
- Que el schema en caché (versión 31, julio de 2026) siga sin `permission` hoy.
- La correspondencia byte i ↔ logro "i" (deducida por los 641 nombres numéricos y la wiki).
- Que el juego de PC suba por sí solo a Steam los logros de una partida al arrancar. La
  wiki sólo documenta Alt+F2 en sentido Steam → partida. Si lo hiciera, "subir la partida
  a Cloud y abrir el juego en un PC" ya sería una vía oficial sin código nuevo. Es
  **sin verificar** y merece la pena comprobarlo primero.
- Las citas del SSA se obtuvieron con un extractor automático: revisar el texto exacto.

## Fuentes

- Protobufs: <https://github.com/SteamDatabase/Protobufs/blob/master/steam/steammessages_clientserver_userstats.proto>
- EMsg 818/819/820/821/5466/5467/742/5410: <https://github.com/SteamRE/SteamKit/blob/master/SteamKit2/SteamKit2/Base/Generated/SteamLanguage.cs>
- ASF Achievement Manager (818 → schema KeyValues → 5466 con OR de bits, `permission`, sin GamesPlayed; último commit 2026-12-07): <https://github.com/Rudokhvist/ASF-Achievement-Manager> (`ASFAchievementManager/AchievementHandler.cs`)
- ASF AchievementsBooster (mismos mensajes; juega al juego y espacia desbloqueos de 30 a 60 min): <https://github.com/omyto/ASF-AchievementsBooster>
- Steam Achievement Manager (usa el cliente local; protegido = `permission & 3`): <https://github.com/gibbed/SteamAchievementManager> (`SAM.Game/Manager.cs`)
- SteamKit2, login con QR → token en el logon (como el port): <https://github.com/SteamRE/SteamKit/tree/master/Samples/001_AuthenticationWithQrCode>
- node-steam-user (`refreshToken` desde la v4.25; trae los .proto de stats pero no tiene API de alto nivel): <https://github.com/DoctorMcKay/node-steam-user>
- ValvePython/steam (sólo los .proto y los EMsg): <https://github.com/ValvePython/steam>
- Web API: `SetUserStatsForGame` necesita la clave de editor y "nunca desde clientes": <https://partner.steamgames.com/doc/webapi/ISteamUserStats>
- "Set By" Client/GS/Official GS, y "lo que fijan los servidores no lo puede fijar el cliente": <https://partner.steamgames.com/doc/features/achievements>
- StoreStats: límite de frecuencia e `InvalidParam`: <https://partner.steamgames.com/doc/api/ISteamUserStats>
- Steam Subscriber Agreement: <https://store.steampowered.com/subscriber_agreement/>
- Wiki de Isaac (641 secretos, 1:1 con Steam, Alt+F2, condiciones que bloquean): <https://bindingofisaacrebirth.wiki.gg/wiki/Achievements>
- Nombres de API públicos de 250900: <https://api.steampowered.com/ISteamUserStats/GetGlobalAchievementPercentagesForApp/v2/?gameid=250900>
- Locales: `host/STEAM-CLOUD.md`, `native/native_steamcm.c`,
  `native/native_steamproto.h`, `versions/1.9.7.20/upstream.patch`. Upstream (fuera de Git):
  `build/browsing-port-20/repo/scripts/recomp/assets/make_unlocked_save.mjs`,
  `native/decomp/pgd_pure_helpers.{h,cpp}`, `docs/HANDOFF.md` (rounds 81–82, accesores de Steam a NULL).
