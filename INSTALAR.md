# Guía de instalación (paso a paso)

*In English: [INSTALL.md](INSTALL.md).*

Esta guía te lleva de "tengo Isaac en Steam" a "Isaac está en el menú HOME de mi
Switch". No hace falta saber programar: un programa hace el trabajo y tú pulsas
botones.

## Míralo primero

Dos vídeos cortos enseñan cada clic, con rótulos y sin voz. Son de la versión
0.2.5: la ventana ahora se ve distinta y además puede quitar el DRM con
Steamless (paso 2, más abajo).

| | Español | English |
| --- | --- | --- |
| **Windows** (9 min) | [Ver / descargar](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-windows-es.mp4) | [Watch / download](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-windows-en.mp4) |
| **Linux** (7 min) | [Ver / descargar](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-linux-es.mp4) | [Watch / download](https://github.com/antoniotorres02/isaac-switch-native/releases/download/tutorial/tutorial-linux-en.mp4) |

## Qué necesitas

1. **The Binding of Isaac: Rebirth** en Steam con **todas las expansiones**
   (Afterbirth, Afterbirth+, Repentance y Repentance+), instalado y actualizado.
2. **El ejecutable del juego sin el DRM de Steam.** Si no lo tienes, el programa
   puede sacarlo de una copia de tu `isaac-ng.exe` con
   [Steamless](https://github.com/atom0s/Steamless), una herramienta de terceros (de
   atom0s, licencia CC BY-NC-ND 4.0) que sólo descarga si tú lo pides y aceptas el
   aviso. Quitar el DRM es decisión y responsabilidad tuya: hazlo sólo con tu propia
   copia comprada y comprueba antes que la ley que te aplica lo permite.
3. Una **Switch con Atmosphère y sigpatches** (homebrew). Cómo prepararla no se
   explica aquí.
4. Un **PC con Windows 10/11 o Linux**, 8 GB de RAM y 10 GB libres.
5. La **tarjeta SD** de la Switch y una forma de meterla en el PC (un lector de
   tarjetas).

## 1. Descarga el programa

Entra en la [última versión](https://github.com/antoniotorres02/isaac-switch-native/releases/latest)
y, en **Assets**, descarga:

- Windows: `isaac-switch-builder.exe`. Si Edge avisa, elige **Conservar** (y
  después **Conservar de todos modos**).
- Linux: `isaac-switch-builder-linux`. Clic derecho → **Propiedades** → activa
  **Ejecutable como programa**.

## 2. Sigue las páginas del programa

Ábrelo con doble clic. Tiene seis páginas; en cada una haz lo que dice y pulsa
**Siguiente**. Sale en español si tu sistema está en español.

1. **El juego**: encuentra Isaac en Steam él solo.
2. **El ejecutable sin DRM**: pulsa **Buscar automáticamente**. Si no lo tienes,
   pulsa **Quitar el DRM con Steamless…**, lee el aviso y, si estás de acuerdo, marca
   sus tres casillas y pulsa **Acepto**: descarga Steamless (unos 600 KB) y, al empezar el build, lo aplica a una copia del
   `isaac-ng.exe` de Steam. Tu carpeta de Steam no se toca.
3. **Docker** (sólo la primera vez): el programa usa Docker para construir.
   - Windows: pulsa **Instalar Docker Desktop**, después **Instalar WSL** si lo
     pide, y **Reiniciar Windows** una vez. Luego vuelve a abrir el programa.
   - Ubuntu/Debian: pulsa **Copiar el comando**, pégalo en una terminal
     (Ctrl+Alt+T y luego Ctrl+Mayús+V), pulsa Intro y escribe tu contraseña. Cierra
     la sesión y vuelve a entrar.
   - Después pulsa **Descargar la imagen** (unos 230 MB, sólo una vez).
4. **Preparado**: pulsa **Comprobar todo** y luego **Empezar el build**.
5. **Construyendo**: tarda **de 10 a 40 minutos**, según el PC. Puedes pulsar
   **Parar** y más tarde **Continuar donde iba**.
6. **¡Hecho!**: mete la SD de la Switch en el PC, pulsa **Actualizar** y después
   **Copiar a la SD**. Expulsa la tarjeta con seguridad y vuelve a meterla en la
   Switch.

## 3. Instálalo en la Switch

1. Abre el **menú homebrew**: mantén pulsado **R** mientras abres cualquier juego
   desde el menú HOME, hasta que aparezca el menú homebrew.
2. Elige **ISAAC RECOMP INSTALLER** y pulsa **A**.
3. Pulsa **A** para instalar. En un minuto más o menos dice **Installed**.
4. Pulsa **X** para borrar los ficheros de instalación (ocupan 1 GB) y luego **+**
   para salir.
5. El juego ya está en el menú HOME como **ISAAC REPENTANCE+ NS1 RECOMP**.

El instalador está en inglés, como la pantalla de inicio del juego.

### En otra consola: un .nsp independiente (opcional)

Para poner el juego en otra Switch tuya, pulsa **Y** en el instalador en lugar de
(o después de) **A**. Guarda
`sdmc:/switch/isaac-recomp/isaac-repentance-ns1-recomp.nsp` (unos 1,1 GB). Copia ese
fichero a la otra consola e instálalo con el instalador de NSP que uses allí (DBI,
Awoo Installer, Sphaira...). El instalador avisa de que la firma NCA no es válida, como
con cualquier homebrew: acéptalo (en Awoo, **Sí, entiendo el riesgo**). Esa consola
también necesita sigpatches. Es tu copia del juego: no la compartas.

(También vale copiar el instalador y la carpeta `install` a la SD de la otra consola
y abrir allí el instalador.)

## 4. Juega

Ábrelo desde el menú HOME y pulsa **Play** en la primera pantalla.

Para salir, pulsa **HOME** y luego **X (Cerrar)**: el juego se cierra bien y guarda
tu progreso.

## Dónde está cada cosa en la SD

| Qué | Dónde |
| --- | --- |
| Tus partidas | `sdmc:/switch/isaac-recomp/saves/` |
| **Mods** | `sdmc:/switch/isaac-recomp/mods/<carpeta del mod>/` |
| Opciones | `sdmc:/switch/isaac-recomp/settings.ini` |

Estas carpetas se crean la primera vez que abres el juego.

Si jugaste antes con la versión homebrew antigua (el NRO), tus mods están en
`sdmc:/switch/isaac-recomp/guest/mods/`. El juego instalado los lee de ahí mientras
`mods/` esté vacía, pero es mejor moverlos a `mods/`.

## Mods

Los mods del Workshop de Steam funcionan, también los de Lua (probado con 17 a la
vez).

1. En el PC, suscríbete al mod en el Workshop de Steam y abre el juego una vez.
   Steam deja cada mod en la carpeta `mods` del juego (en Steam: clic derecho en el
   juego → **Administrar** → **Ver archivos locales** → `mods`).
2. Copia la carpeta de cada mod, **sin cambiarle el nombre**, a
   `sdmc:/switch/isaac-recomp/mods/` en la SD.
3. Abre el juego. Los mods se activan y desactivan en el menú **Mods** del propio
   juego, como en PC.

Para quitar un mod, borra su carpeta.

**EID y Mod Config Menu.** Usa las versiones normales del Workshop: no hay que
descargar ninguna versión especial. Antes fallaban en este port (EID no salía en Mod
Config Menu, las opciones de Mod Config Menu no se podían cambiar, las descripciones
de EID aparecían y desaparecían). Las causas estaban en el port, no en los mods, y el
port ya las corrige:

- el juego no encontraba el `metadata.xml` de los mods, así que se cargaban en mal
  orden y guardaban sus ajustes en otra carpeta;
- una lectura de pantalla que usan los mods (EID depende de ella) devolvía el
  fotograma anterior;
- en Mod Config Menu, **A** elige y **B** vuelve atrás, como se espera en una
  Switch.

Los mods que necesitan REPENTOGON no funcionan: REPENTOGON modifica el juego de
Windows, y aquí no hay juego de Windows. Colecciones de mods muy grandes pueden no
caber en la memoria de la Switch.

## Pasar tus partidas del PC (opcional)

Cierra el juego en el PC y deja que Steam termine de sincronizar. Tus partidas están
en la carpeta de Steam: `Steam/userdata/<un número>/250900/remote/`.

1. Abre el juego en la Switch una vez, para que cree sus carpetas, y ciérralo.
2. Copia estos ficheros de `remote/` a
   `sdmc:/switch/isaac-recomp/saves/documents/my games/binding of isaac repentance+/`,
   **quitando `rep+` del principio de cada nombre**:
   - `rep+persistentgamedata1.dat` → `persistentgamedata1.dat` (y lo mismo con 2 y
     3): tus desbloqueos y progreso;
   - `rep+gamestate1.dat` → `gamestate1.dat` (y 2, 3), si existen: partidas a
     medias.

Esto sustituye las partidas de la consola en esos huecos. No copies el `options.ini`
del PC. En [PLAYING.md](PLAYING.md#moving-your-pc-saves) hay un script que lo hace,
también con los ajustes de los mods.

## Actualizar o desinstalar

- **Actualizar**: vuelve a construir con la versión nueva del programa e instala
  igual. Tus partidas y mods se quedan. Puede que el menú HOME siga mostrando la
  imagen antigua del juego; el juego sí es el nuevo.
- **Desinstalar**: en el menú HOME, selecciona el juego, pulsa **+** → **Gestión de
  datos** → **Borrar el programa**. Tus partidas y mods se quedan en la SD.

## Si algo falla

- **El instalador dice "Install FAILED"**: tu Atmosphère necesita **sigpatches**.
- **El juego no aparece en el menú HOME**: vuelve a abrir el instalador y espera a
  que diga **Installed**.
- **La primera pantalla dice que faltan ficheros**: vuelve a copiar a la SD y a
  instalar; puede que la copia se cortara.
- **El programa no consigue arrancar Docker**: en Windows, abre Docker Desktop una vez
  y espera a que diga que está funcionando; en Linux, cierra la sesión y vuelve a
  entrar después de instalarlo.
- Más: [PLAYING.md](PLAYING.md) (controles, opciones, problemas, en inglés) y
  [host/builder/README.md](host/builder/README.md) (el programa en detalle, en inglés).

**No compartas lo que construyes**: lleva dentro el ejecutable del juego.
