# CueDMX - Manual de Usuario

CueDMX es una consola de iluminación escénica en tiempo real, de código abierto (C++20, interfaz Dear ImGui).
Un motor determinista calcula la salida a 40 Hz (un ciclo cada 25 ms) para hasta 256 universos DMX y la
transmite por Art-Net 4, por sACN (ANSI E1.31) y por USB-DMX (Enttec DMX USB Pro y Enttec Open DMX / FTDI),
solas o combinadas. Se maneja desde una línea de comandos, una interfaz gráfica de escritorio (cuedmx-gui, con
Modo Simple para docencia y Modo Pro para operación avanzada), controladoras MIDI y un control remoto web para
móvil o tablet (CueDMX Remote, puerto 8080). Además comparte con el resto de la Suite Cue el libreto de la obra
(`.cuescript.md`) y reporta por OSC el cue en escena.

Este manual se puede leer desde la propia aplicación en **Ayuda -> Manual de Usuario**.

## Primeros pasos

### Programas incluidos

- `cuedmx-engine`: motor sin interfaz gráfica, con consola de comandos. Ideal para servidores o pruebas.
- `cuedmx-gui`: aplicación de escritorio completa (Modo Avanzado y Modo Simple). Incluye el mismo motor.
- `cuedmx-converter`: conversor de librerías de aparatos, sin interfaz de red (ver "Conversor de librerías").
- **CueDMX Remote**: página web servida por el motor en `http://<ip>:8080` para operar desde el móvil.

### Arranque

```
cuedmx-engine [ip_artnet] [puerto_http]
cuedmx-gui [--simple | --pro] [--ip <ip_artnet>] [--port <http>] [--no-web]
```

Por defecto la salida Art-Net va a `127.0.0.1:6454` y el control remoto escucha en el puerto 8080.
Al iniciar, el motor parchea tres aparatos de demostración en el universo 1:

- Fixture 1: dimmer convencional (dirección 1).
- Fixture 2: par LED RGBW (direcciones 2 a 5).
- Fixture 101: cabeza móvil básica con Pan/Tilt de 16 bits (direcciones 11 a 18).

### Conceptos básicos

- **Fixture**: un aparato parcheado (con ID, nombre, universo y dirección DMX).
- **Perfil**: la descripción de los canales de un modelo de aparato (8 o 16 bits).
- **Programador**: zona de trabajo donde se seleccionan fixtures y se les dan valores.
- **Preset**: valores guardados reutilizables (color, posición, beam...).
- **Cue**: un estado de escena grabado, con tiempos de fundido.
- **Cuelist**: la secuencia de cues que se reproduce con GO.
- **Ejecutor**: un reproductor de cuelist con fader, botones GO / PAUSE / FLASH.
- **Celda**: cada sección independiente de un aparato multicelda (barras LED, paneles); se direcciona como `1.3`.
- **Grupo**: conjunto de fixtures con nombre que se selecciona de una vez (`Group 2`).
- **Efecto**: modulación matemática (círculo, onda de dimmer, arcoíris...) que corre a 40 Hz sobre la selección.
- **Layout**: una vista de planta 2D con sus propias posiciones, cámara y objetos.

## Línea de comandos

La línea de comandos es idéntica en la consola de `cuedmx-engine`, en la ventana **Command Line** de la GUI
y en el control remoto web. No distingue mayúsculas de minúsculas (salvo en los nombres).
Se puede terminar un comando con `Please` o `Enter`. En la GUI, las flechas arriba/abajo recuperan comandos anteriores.

### Selección de fixtures

```
Fixture 1
Fixture 1 Thru 10
Fixture 1 Thru 10 - 5
Fixture 1 + 3 + 101
```

Un comando que empieza por `Fixture` reemplaza la selección actual. `Thru` define rangos, `+` añade y `-` quita.

Aparatos multicelda (celdas): un aparato es un **Master** (instancia 0) más N celdas. Se direccionan con punto:

```
Fixture 1            (el aparato completo: Master y todas sus celdas)
Fixture 1.3          (solo la celda 3; también 1.3 a secas)
Fixture 1.1 Thru 1.12   (celdas 1 a 12 del aparato 1)
Fixture 1.0          (solo el Master; también 1.Main)
```

Ver "Aparatos multicelda".

### Valores

```
Fixture 1 At 50          (dimmer al 50 %)
Fixture 1 At Full        (100 %)
Fixture 1 At Zero        (0 %)
Fixture 2 Red At 100     (atributo concreto)
Pan At 30                (sobre la selección actual)
Fixture 2 Preset 3       (aplica el preset 3, referenciado)
```

Atributos disponibles: dimmer, pan, tilt, red, green, blue, white, amber, uv, cyan, magenta, yellow,
colorwheel, shutter, gobo, goborotation (o gobo_rot), gobo2, gobo2_rot, prism, prism_rot, focus, zoom, iris,
frost, speed, control, warmwhite y coldwhite. Los perfiles también admiten pan_fine, tilt_fine y dummy, que no
se programan directamente (ver "Familias de atributos").

### Sintaxis híbrida: numérica rápida, estándar de comando y paletas directas

La misma línea de comandos entiende tres estilos (sintaxis numérica rápida, sintaxis estándar de comando y atajos de paletas directas); se pueden mezclar. Mientras escribes, la línea muestra debajo si la
sintaxis es correcta (o el error del parser) antes de pulsar Enter.

```
Sintaxis numérica rápida (teclado numérico)
1 Thru 5 @ 50 Enter      (selecciona y asigna; "@" equivale a "At")
2 + 4 @ Full             (@ Full, @ Zero)
@ 80                     (sobre la selección actual)
1 . 3 @ 50               (celda 3 del aparato 1, igual que 1.3)
. 2 Thru 4 @ 50          (prefijo ".": celdas 2 a 4 de los aparatos ya seleccionados)

Sintaxis estándar de comando
Fixture 1 Thru 10 At 80 Please
Group 2 At Preset 1.3 Please      (Preset <tipo>.<id>: 1 Intensity, 2 Position, 3 Color, 4 Beam)
Fixture 1 + 3 + 5 Color "Rojo"    (preset de Color con ese nombre, o color básico, o #RRGGBB)

Atajos de paletas directas (aplicación inmediata)
P3 | Pal 3 | Palette 3        (aplica el preset 3 a la selección)
Fixture 2 Thru 6 P3
Group 2 P3
Fixture All | All             (todos los fixtures del patch)
```

El tipo de `Preset 1.3` se comprueba: si el preset 3 no es de Intensidad, el comando falla sin tocar nada.
Los colores básicos (rojo, verde, azul, blanco, amarillo, cian, magenta, naranja, ámbar, rosa, violeta, lavanda,
celeste, negro, también en inglés) se escriben en los canales RGB de la selección; antes se busca un preset de
Color con ese nombre. `Blind`, `Oops` y el resto de comandos siguen igual.

Comandos de selección y ayuda al programador:

```
Odd | Even | Thirds [1|2|3]    (filtran la selección actual por posición: impares, pares, tercios)
Knockout                       (quita lo programado en los fixtures seleccionados, sin tocar el resto)
Invert Pan | Invert Tilt       (v -> 1 - v en la selección)
Park | Unpark | Unpark All     (congela la salida DMX actual de la selección; Unpark la libera)
Clear All                      (borrado total inmediato, sin los tres pasos)
Off Exec 3 | Go Exec 2.5       (Exec <n>: página 1; Exec <página>.<n>: otras páginas, p. ej. 2.5 = fader 5 de la página 2)
Delay 2.5                      (espera 2,5 s: solo tiene efecto dentro de un macro o de un CMD de cue)
```

Park es transitorio: no se guarda en el show y se libera al crear un show nuevo.

### Familias de atributos

Los atributos se agrupan en seis familias:

| Familia | Atributos |
|---------|-----------|
| Dimmer | dimmer |
| Position | pan, pan_fine, tilt, tilt_fine (8 y 16 bits) |
| Gobo | gobo, gobo_rot, gobo2, gobo2_rot |
| Color | red, green, blue, white, amber, uv, colorwheel, cyan, magenta, yellow, warmwhite, coldwhite |
| Beam | focus, zoom, iris, frost, shutter, prism, prism_rot |
| Control | control (reset / lámpara), speed (vector), dummy |

- **Pan/Tilt de 16 bits**: un canal de 16 bits (Coarse + Fine en el perfil) o dos canales de 8 bits
  (`pan` + `pan_fine`). En el segundo caso el canal Fine sale solo del valor de Pan: se programa Pan y CueDMX
  emite los dos bytes.
- **Dummy**: canal de relleno que reserva una dirección DMX con su valor por defecto fijo (normalmente 0). No lo
  cambian el programador, los cues, el Master General, el Apagón, Resaltar, Foco ni Clear.

### Programador

```
Clear                    (1º selección, 2º valores, 3º patch a valores por defecto)
Highlight On | Off
Solo On | Off
Blind | Blind On | Off
Align | Align < | > | >< | <> | Off
Oops                     (deshacer)
ProgramTime <s> | ProgramTime Off
```

### Cues y cuelist

```
Record Cue 1
Record Cue 3.1 Fade 3 Delay 1
Record Cue 2 Overwrite | Merge
Record Cue 2 CueOnly
Update | Update Cue 4 | Update CueOnly
Edit Cue 2
Delete Cue 3.1
Label Cue 2 Solo de guitarra
Renumber | Renumber Start 1 Step 1
Renumber Cue 5 Thru 9 At 20 Step 2     (renumera solo el rango 5 a 9 como 20, 22, 24...)
Go | Pause | Back
Go Cue 3.1 | Goto Cue 3.1 | Goto 3.1
List Cues | Cuelist
```

### Comando embebido en un cue (CMD)

Cada cue puede llevar una **línea de comandos** que se ejecuta sola cuando el cue se dispara (con GO, por
trigger de Tiempo o de Seguimiento; volver con ATRÁS no la ejecuta). Se escribe en la columna **CMD** de la
hoja de cues del Modo Pro (doble clic, Enter guarda, Escape cancela) o en el campo CMD del editor de cues del
Modo Simple. Se guarda en el show (`"cmd"` del cue). La sintaxis se valida al guardar.

```
Go Exec 2                 (dispara otro ejecutor)
Off Exec 1.3              (apaga el ejecutor 3)
Macro 4                   (invoca un macro del pool o de fábrica)
Go Exec 2; Delay 5; Off Exec 2     (varios comandos separados por ';', con esperas)
```

El CMD se ejecuta en el ciclo de 40 Hz siguiente al disparo, como un macro.

### Presets, grupos y efectos desde la línea de comandos

```
Record Preset 1 Rojo
Record Preset 5 Type Position       (tipo: Dimmer, Position, Color o Beam)
Update Preset 1
Edit Preset 1                       (vuelca el preset al programador)
Label Preset 1 Rojo teatro | Color Preset 1 #FF0000
Delete Preset 1

Store Group 3 Frontales             (guarda la selección actual como grupo 3)
Group 3 | Update Group 3 | Label Group 3 Contras | Color Group 3 #3B82F6 | Delete Group 3

Fixture 1 Thru 8 Stomp Dimmer      (frena los efectos: Dimmer, Position, Color o All)
Macro 4
```

### Ejecutores y maestros

```
Select Exec 3
Record Exec 3 | Record Exec 3 Cue 2 Fade 1
Go Exec 3
Go Exec 101 | Off Exec 101 | Select Exec 101 | Record Exec 101 | Delete Exec 101    (botones: 101..199, 201..299, 301..)
Go Exec 2.5 | Flash Exec 2.101 On                                                   (otras páginas, con prefijo)
Flash Exec 102 On | Flash Exec 102 Off
GrandMaster At 80
Blackout | Blackout On | Off
ExecTime <s> | ExecTime Off
```

### Patch y show

```
Label Fixture 2 PAR 1
Save Show nombre
Load Show nombre
```

Los shows se guardan siempre como `shows/nombre.candileja.json` (la carpeta `shows/` se crea sola). Si el nombre
incluye carpetas, se descartan: todos los shows quedan en `shows/`.
Comandos propios de la consola: `stats` (estadísticas del motor), `dmx` (primeros canales) y `exit` / `quit`.

## Programador y modos

### Clear de tres pasos

Cada `Clear` hace lo siguiente, en orden:

1. Si hay fixtures seleccionados, los deselecciona.
2. Si no hay selección pero hay valores en el programador, los borra.
3. Si todo está limpio, devuelve el patch a sus valores por defecto (y apaga Highlight y Solo).

### Highlight y Solo

- **Highlight** lleva los fixtures seleccionados a su valor de foco (definido en el perfil) sin tocar los
  valores grabables. Sirve para enfocar.
- **Solo** apaga la intensidad de todos los fixtures que no están seleccionados.

### Blind

Con **Blind** activo, los valores del programador (y Highlight/Solo) no salen al escenario: el público sigue
viendo los cues en reproducción. Los valores editados a ciegas aparecen en color cian en la Fixture Sheet.
Al desactivar Blind, el programador vuelve a salir.

### Align (abanico)

Align reparte un valor entre los fixtures seleccionados, en el orden de selección:

- `<`  sube de 0 al valor.
- `>`  baja del valor a 0.
- `><` extremos al valor, centro a 0.
- `<>` centro al valor, extremos a 0.

En Pan y Tilt el abanico es simétrico alrededor del centro.

### Program Time

Con Program Time activo, cada valor nuevo del programador hace un fundido del tiempo indicado en lugar de
aplicarse al instante. Se controla desde la ventana **Special Masters** o con `ProgramTime <s>`.

### Oops (deshacer)

`Oops` (o el botón OOPS) deshace la última acción de programación o borrado: selección, valores, Clear,
Highlight, Solo, Blind, Align, grabación o borrado de presets y cues, Update, Edit, Label Cue y Renumber.
Guarda hasta 64 pasos. No deshace el transporte (Go/Back), los ejecutores ni los cambios de patch.
Al cargar un show el historial se vacía.

## Cues, tiempos y tracking

### Números decimales

Los cues admiten números decimales para insertar escenas entre otras: Cue 3, Cue 3.1, Cue 3.2, Cue 4.
La cuelist siempre se ordena por número. `Renumber Start 1 Step 1` vuelve a numerar la secuencia en orden
(1, 2, 3...) conservando valores, nombres, tiempos y triggers.

### Tracking

Un cue solo guarda los valores que cambian. Lo que no cambia se **arrastra** (tracking) desde los cues
anteriores. Por eso, al grabar con tracking, un cambio continúa en los cues siguientes que no lo modifican.

### Tracking ON / Cue Only por ejecutor

Cada ejecutor decide cómo se comporta su cuelist:

- **Tracking ON** (rótulo `TRACKING`, o `CONTINUO` con la terminología escolar): lo grabado en un cue sigue en los
  cues siguientes hasta que otro cue lo cambie. Es el modo por defecto.
- **Cue Only** (`CUE ONLY`, o `SOLO ESCENA`): cada cue es una foto aislada; lo que un cue no graba vuelve a cero o al
  valor por defecto del aparato. Nada se propaga al cue siguiente.

El modo es una propiedad de cada ejecutor, rige la reproducción (salida, previsualización) y la grabación, y se
guarda con el show. El botón está junto al selector de ejecutor del reproductor del Modo Simple y en su diálogo
Grabar (campo «Modo»); para evitar cambios accidentales hay que **mantenerlo pulsado 1,5 s** (se rellena una
barra). El Modo Simple arranca todos los ejecutores en Cue Only. En el Modo Pro, el diálogo Store elige
Tracking o Cue Only al grabar y la consola acepta `Record Cue 2 CueOnly` y `Update CueOnly`. El rótulo (jerga
técnica o español escolar) se elige en **Configuración -> Preferencias Generales**.

### Grabar sobre un cue existente

En la GUI, grabar sobre un cue que ya existe abre el diálogo **Store**:

- **Overwrite**: reemplaza todo el contenido del cue por el programador.
- **Merge**: fusiona el programador con lo que ya tenía el cue.
- **Tracking / Cue Only**: con Cue Only, el cue siguiente conserva lo que heredaba antes, así el cambio
  no se propaga por el resto del show.

En la consola, sin indicar modo, se fusiona (Merge).

### Edit y Update

- `Edit Cue <n>` carga en el programador los valores del cue y selecciona sus fixtures.
- `Update` fusiona el programador en el cue en edición (o en el cue activo) conservando sus tiempos.

### Tiempos y triggers

Cada cue tiene **Tiempo de Entrada** (Fade In: subidas de intensidad y atributos), **Tiempo de Salida** (Fade Out: bajadas de intensidad) y
**Espera** (Delay). Los atributos de movimiento y color usan una curva suave. Cada cue puede llevar además
**Notas / Info** para el operador; se guardan en el show.

Disparo (columna Disparo de la Lista de Cues):

- **Manual (GO)**: el cue se lanza a mano.
- **Seguir** (Follow): se lanza solo cuando termina el fundido del cue anterior, tras esperar su Espera.
- **Tiempo** (Time): se lanza solo N segundos después de que arrancó el cue anterior.

Los triggers automáticos se activan con Go/Goto y se desactivan con Back.

## Presets

Un preset guarda valores para reutilizarlos. El tipo (Color, Posición, Beam, Intensidad o All) se deduce
de los atributos grabados.

- `Record Preset <id> [nombre]` graba los valores del programador.
- `Fixture 2 Preset 1` aplica el preset a la selección **como referencia**.
- `Update Preset <id>` fusiona el programador en el preset existente.

Cuando un cue se graba con valores que vienen de un preset, guarda la referencia al preset. Si después se
modifica el preset, todos los cues que lo usan adoptan los valores nuevos automáticamente, incluso el cue que
se está reproduciendo. Si el preset se elimina, el cue usa el último valor que conocía.

## Macros

Un macro es una secuencia de comandos de la línea de comandos (hasta 32 líneas). Se guardan en el show
(**Pool de Macros**) y se disparan con un clic en su celda o con `Macro <n>`. Un macro puede llevar esperas:
la línea `Delay <segundos>` pausa solo a ese macro (el resto de la consola sigue funcionando) y después
continúa con la línea siguiente. Las líneas `Macro n` dentro de un macro se ignoran para evitar bucles.

En el **Pool de Macros**:

- **+ Nueva macro** (o clic derecho en una celda libre) abre el editor: una fila por comando con su
  **Espera (s)** opcional, botones para subir, bajar y quitar, y las líneas con sintaxis inválida en rojo.
  «Guardar y ejecutar» la prueba al instante.
- Clic derecho sobre una macro: editar, **Vincular a Ejecutor** (el botón de ese ejecutor dispara
  `Macro <n>`), color y borrar.
- **Macros de fábrica** (sección desplegable, siempre disponibles, con ID 9001 y siguientes): «Ejecutar» o
  «Copiar al pool» para editarlas.

| Macro de fábrica | Comandos | Qué hace |
|------------------|----------|----------|
| All Off | `Fixture All At Zero` | Intensidad a 0 en todos los fixtures |
| Stomp Effects | `Fixture All Stomp All; Clear` | Detiene todos los efectos en marcha |
| Odd / Even | `Odd` / `Even` | Se queda con los fixtures impares / pares de la selección |
| Thirds 1/3, 2/3, 3/3 | `Thirds n` | Un tercio de la selección (1, 4, 7... / 2, 5, 8... / 3, 6, 9...) |
| Clear Active | `Knockout` | Quita lo programado en la selección y la mantiene |
| Knockout | `Knockout; Clear` | Igual, y además la deselecciona |
| Invert Pan / Invert Tilt | `Invert Pan` / `Invert Tilt` | Espejo del eje en la selección |
| Park / Unpark / Unpark All | `Park` / `Unpark` / `Unpark All` | Congela / libera la salida DMX de la selección |
| Clear All | `Clear All` | Borrado total inmediato |

Los botones ejecutores con destino Macro y el CMD de los cues aceptan también varios comandos separados por
`;` y esperas con `Delay`.

## Ejecutores

### Página de ejecutores

Los **faders** y los **botones** tienen memorias físicas separadas: un botón nunca comparte cuelist, nombre ni
configuración con un fader y arranca como «Sin asignar». El **ejecutor 1 (Main)** es la cuelist principal; los demás
tienen su propia cuelist. Se direccionan por **páginas y bloques**:

| | Página 1 (base, sin prefijo) | Página 2 y siguientes (con prefijo) |
|---|---|---|
| Faders | `1` a `99` | `2.1` a `2.99`, `3.1` a `3.99`... |
| Botones, bloques base | `101` a `199` y `201` a `299` | `2.101` a `2.199` y `2.201` a `2.299`... |
| Botones, bloques extra | `301` a `399`, `401` a `499`... hasta `901` a `999` | los mismos, con el prefijo de la página |

- **+ Bloque** agrega el siguiente bloque de 99 botones a la página en pantalla, sin cambiar de página ni tocar lo ya
  programado.
- **+ Página** agrega una página nueva (hasta 10) para separar actos o escenas sin mezclar memorias; arranca con
  sus 99 faders y sus dos bloques de botones. Agregar páginas o bloques nunca borra ni renumera lo anterior.
- La **página activa** se ve en la cabecera (`< Página 2 / 3 >`) y es la misma en las ventanas Ejecutores y
  Botones de Ejecutores y en el Modo Simple. Un show nuevo vuelve a la página base con sus dos bloques; las
  páginas y los bloques habilitados se guardan con el show y los shows anteriores se abren sin cambios (sus botones
  siguen siendo 101..132, 201..232 y 301..332).
- En la consola, la página 1 se escribe sin prefijo (`Go Exec 5`, `Go Exec 101`) y las demás con él (`Go Exec 2.5`,
  `Flash Exec 2.101`). Si la página o el bloque todavía no existe, el comando avisa «no existe» y no hace nada.

La ventana **Ejecutores** muestra los faders de la página activa en grupos de 8, 16 o 24 (`<` `1..8` `>`). Cada
ejecutor tiene:

- **Franja de color** arriba (ver "Color de ejecutores").
- **SELECT**: lo vincula al transporte principal y a la Playback Sheet.
- **GO**, **||** (pausa) y **OFF**.
- **Fader** de nivel: escala su intensidad (HTP).
- **FLASH**: lo lleva al 100 % mientras se mantiene pulsado (si estaba parado, lo arranca y lo apaga al soltar).
- **ET**: sigue el Exec Time maestro.

### Ejecutor seleccionado

`Select Exec <n>` (o el botón SELECT) hace que Go/Pause/Back y Record/Update/Edit/Delete Cue actúen sobre
ese ejecutor. La Playback Sheet muestra su cuelist.

**SELEC (Teclas de Comando)**: pulsa SELEC y el botón queda en ámbar parpadeando; el siguiente clic sobre
cualquier ejecutor (fader de la ventana Ejecutores, botón de Botones de Ejecutores o Acceso Rápido del Modo
Simple) lo selecciona **sin dispararlo**: ese clic no hace GO, FLASH ni mueve el fader. ESC, LIMPIAR (que en
este caso no borra el programador) o SELEC de nuevo cancelan la espera. El reproductor del Modo Simple tiene
su propio botón SELEC.

### Color de ejecutores

Clic derecho sobre un ejecutor (nombre o fader en Ejecutores, botón en Botones de Ejecutores o Acceso Rápido
en el Modo Simple) -> **Cambiar Color**. Es la misma paleta que usan las Vistas, los Presets, los Grupos y los
Macros (ver "Sistema de colores"):

- 10 colores teatrales clásicos (Rojo, Ámbar, Amarillo, Verde, Cian, Azul, Lavanda, Magenta, Rosa y Blanco cálido).
- **Libre**: selector de color con transparencia.
- **Sin color**: vuelve al aspecto neutro.

El color se ve como franja superior y tinte del fader; en Botones de Ejecutores y en los Accesos Rápidos del
Modo Simple el botón aparece atenuado mientras el ejecutor está apagado y pleno, con borde blanco, cuando está
activo. Se guarda en el show
(`"color": "#RRGGBBAA"`); los shows anteriores se abren sin color.

### Mezcla de varios ejecutores

- **Intensidad (HTP)**: gana el valor más alto, escalado por el fader de cada ejecutor.
- **Resto de atributos (LTP)**: gana el ejecutor activado más recientemente (atributo por atributo).
- El programador va por encima de todos.

### Grabar en un ejecutor

- `Record Exec <n>` añade un cue al final del ejecutor.
- `Record Exec <n> Cue <m>` graba en el cue indicado.
- En la Playback Sheet, el botón "Arrastrar cuelist a un ejecutor" copia la cuelist principal al ejecutor
  donde se suelte.

### Button Executors

La ventana **Botones de Ejecutores** muestra los 99 botones del bloque elegido como celdas táctiles. Arriba están la
página activa (`< Página 1 / 1 >`, `+ Página`) y los bloques de esa página (`101..199`, `201..299`... y `+ Bloque`).
Un botón se direcciona por su número: `Go Exec 101`, `Flash Exec 102 On`, `Off Exec 201`, `Delete Exec 301` y, en la
página 2, `Go Exec 2.101`. En el **Modo Simple**, la pestaña **Botones** muestra 4 botones amplios: se elige la
página (`<` `>` y `+ Página`), el bloque (selector con `+ Agregar bloque de botones`) y el banco de 4 con
`<` `101..104` `>`.

Con clic derecho se elige el **modo** del botón:

- **Alternar**: un toque arranca, otro apaga.
- **Flash**: encendido al 100 % mientras se mantiene pulsado.
- **Temporal**: encendido a su nivel de fader mientras se mantiene pulsado.
- **Go**: cada toque avanza un paso de su cuelist.

Y el **destino**: una **Cuelist** propia, un **Cue** concreto (salta a ese número) o un **Macro** (la línea de
comandos se encola y la ejecuta el hilo de 40 Hz). Un botón también puede llevar un **efecto** (modo Alternar,
Flash o Temporal). Son ideales para humo, estrobos o golpes de luz.

### Modos de ejecutor

Un ejecutor no solo reproduce cuelists. En su menú contextual (clic derecho), **Función del fader** elige:

- **Playback**: reproductor de cuelist con nivel HTP (el comportamiento normal).
- **Velocidad 1 a 4**: su fader es un Speed Master de 20 a 240 BPM (con TAP) que gobierna los efectos que lo siguen.
- **Rate Master**: escala el tiempo de todas las cuelists de 0,25x a 4x (escala logarítmica).
- **Exec Time**: fuerza el tiempo de fundido de los ejecutores, de 0 a 10 s.
- **Prog Time**: tiempo de transición del programador, de 0 a 10 s.

Cada ejecutor Playback puede además vincularse a uno de los Speed Masters para que los efectos de sus cues corran a
ese BPM (**Vínculo de velocidad**: Off o Velocidad 1 a 4). El modo y el vínculo se guardan en el show. En el Modo
Simple cada columna tiene un selector Playback / Speed / Rate / Time. El mismo menú permite elegir cómo mezcla el
dimmer del ejecutor: **HTP (Mezclar)** o **LTP Override (Pisar)**, con la opción «Auto-off al quedar cubierto».

## Maestros

- **Master General** (Grand Master): escala toda la intensidad de salida entre 0 y 100 %. En aparatos sin canal
  de dimmer escala su color. Está en la barra superior del Modo Avanzado (GM) y en la columna **MASTER** del
  Modo Simple.
- **APAGÓN GENERAL** (Blackout, BO): corta toda la intensidad al instante. Mientras está activo parpadea en rojo.
- **LIMPIAR TODO** (fila inferior del Modo Simple): en un solo paso deselecciona las luminarias, vacía el
  programador y apaga Resaltar. Se puede deshacer.
- **Masters Especiales** (Vista -> Ventanas): dos controles, cada uno con interruptor `MANUAL` / `ACTIVO` y un
  fader de 0 a 10 s.
  - **Tiempo del Programador** (Program Time): fundido de los valores del programador.
  - **Tiempo de Ejecutores** (Exec Time): sustituye los tiempos de los ejecutores que lo siguen.
- **FOCO** (Modo Simple, pestaña Intensidad / Color): lleva la selección al 100 % en blanco con el obturador abierto,
  incluso con el Master o el Apagón a cero; un segundo toque restituye los valores.
- **Control Master** (Vista -> Control Master): fader de Grand Master, `BLACKOUT` y `FLASH GM` (100 % mientras se mantiene).

## Interfaz gráfica: Modo Avanzado

El Modo Avanzado organiza el trabajo en paneles acoplables. Se pueden mover, apilar como pestañas, cerrar con
la X y volver a abrir desde **Vista -> Ventanas**. Al final de ese submenú, **Restablecer Layout por Defecto**
recupera la disposición original con todos los paneles y **Cerrar Todas las Ventanas** despeja el área de trabajo.
Un **Show nuevo** (o el arranque con un show limpio) empieza sin paneles abiertos: abre los que necesites desde
Vista -> Ventanas. En Windows, macOS y X11 los paneles se pueden arrastrar fuera de la ventana a otros monitores.

### Barra de Vistas (View Bar)

En el Modo Avanzado, la barra de menús incluye a la derecha de **Herramientas** una fila de botones de **vistas**
(`Vista 1`, `Vista 2`...) y un botón **[ + ]** al final. Una vista es una disposición de ventanas guardada: qué
paneles están abiertos, su posición, su tamaño y cómo están acoplados. Sirve para pasar en un clic de, por
ejemplo, "Programación" (Presets, Grupos, Hoja de Luminarias) a "En vivo" (Ejecutores, Lista de Cues).

- **Crear una vista:** deja las ventanas como las quieres y pulsa **[ + ]**. Se guarda la disposición actual en
  una vista nueva (hasta 64); no hay un tope de cinco.
- **Cambiar de vista:** un clic sobre su botón restaura de inmediato la disposición guardada (la vista activa se
  resalta en ámbar). La reproducción y la salida DMX no se interrumpen al cambiar.
- **Clic derecho sobre el botón de una vista:**
  - **Renombrar Vista...**: le pone un nombre propio (por ejemplo "En vivo", "Cues" o "Parche").
  - **Cambiar color**: asigna un color de acento al botón (ver "Sistema de colores").
  - **Guardar Disposición Actual**: sobrescribe esa vista con las ventanas tal como están ahora, conservando su
    nombre y color.
  - **Borrar Vista**.
- **Muchas vistas:** a partir de la sexta aparecen los botones **<** y **>** para paginar la barra de 5 en 5 (V1-V5, V6-V10...).
- Las vistas se guardan **dentro del show** (junto con sus nombres, colores y paneles abiertos), así que viajan con
  el archivo y con las copias a pendrive.

**Vista -> Ventanas -> Colores de Ventana...** permite además dar a cada panel un color de acento (cabecera,
pestaña y borde) para reconocerlos de un vistazo: por omisión, magenta para Color, verde para Posición, naranja
para Grupos y azul para Ejecutores. Estos colores también se guardan en el show.

### Sistema de colores

Todos los menús **Cambiar color** (clic derecho en Ejecutores, Vistas, Presets, Grupos y Macros) ofrecen lo mismo:

- **Paleta teatral:** Rojo, Ámbar, Amarillo, Verde, Cian, Azul, Lavanda, Magenta, Rosa y Blanco cálido.
- **Libre:** un selector de color con campo hexadecimal para cualquier otro tono.
- **Sin color:** vuelve al aspecto neutro.

El color se guarda en el show como `"#RRGGBBAA"`; los shows anteriores se abren sin color. También se puede fijar
desde la línea de comandos: `Color Preset <id> #RRGGBB`, `Color Group <n> #RRGGBB` (o `Off` para quitarlo).

### Paneles

- **Hoja de Luminarias**: luminarias con sus valores reales de salida. Clic, Ctrl+clic, Shift+clic y caja de
  arrastre para seleccionar. Doble clic o clic derecho para renombrar. Botones TODOS, DESELECCIONAR e INVERTIR.
- **Vista de Escenario**: planta 2D. Cada luminaria es un círculo con su brillo y color reales. Arrastrar la
  mueve (o toda la selección); arrastrar en el fondo selecciona por caja. Debajo del nombre se ve su intensidad.
  Las posiciones se guardan en el show. La casilla "Mostrar referencias de escenario" dibuja zonas editables
  (por ejemplo "Proscenio", "Calle 1" o "Frente"): ver **Zonas de escenario** más abajo.
- **Hoja del Programador**: solo las luminarias y atributos activos en el programador.
- **Hoja de Tracking**: matriz del ejecutor seleccionado. Las filas son luminaria (o celda) + atributo y las
  columnas son los cues; la columna final **Programador** muestra lo que aún no se grabó (en amarillo). El cue en
  escena y el próximo se resaltan en toda su columna. Código de colores:
  - Cian: el valor sube o cambia respecto al cue anterior.
  - Verde: el valor baja respecto al cue anterior.
  - Magenta: valor heredado por tracking (no grabado en ese cue).
  - Ámbar: valor grabado de forma explícita en ese cue, sin cambio.
- **Lista de Cues**: cue actual y siguiente, GO / PAUSA / ATRÁS y la lista editable del **ejecutor
  seleccionado** (nombre, Tiempo de Entrada, Tiempo de Salida, Espera, disparo y **Notas / Info**; doble clic
  en el número para ir a ese cue; clic derecho para Editar, Actualizar o Eliminar). Los cambios van siempre a
  la lista del ejecutor que se está mostrando. "Renombrar" cambia el nombre del ejecutor.
- **Línea de Comandos** y **Teclas de Comando**: línea de comandos y botonera (LIMPIAR, RESALTAR, SOLO, CIEGO,
  ALINEAR, GRABAR, ACTUALIZAR, EDITAR, BORRAR, DESHACER, ATRÁS, PAUSA, GO, SELEC). GRABAR, EDITAR y BORRAR
  escriben en la línea de comandos (Enter la ejecuta); SELEC elige un ejecutor con el próximo clic.
- **Atributos por Familia**: pestañas Dimmer, Position, Gobo, Color, Beam y Control sobre la selección (las
  familias que la selección no tiene aparecen atenuadas).
  - **Position**: pad XY (Pan en horizontal, Tilt en vertical; con Shift el arrastre es fino), deslizadores
    de Pan y Tilt con ajuste fino de 16 bits y botón Centrar.
  - **Gobo**: selector de cada rueda de gobos (un botón por gobo y fader de recorrido completo; ver el
    capítulo **Ruedas de color y de gobos**) y control de rotación de cada rueda.
  - **Color**: deslizadores de los canales de mezcla y, si el aparato tiene rueda de color fija, el mismo
    selector de filtros con fader de recorrido completo.
  - **Beam**: Focus, Zoom, Iris, Frost, Obturador (Abierto / Strobe / Cerrado), Prisma (Abierto / Prisma 1 /
    Prisma 2) y rotación del prisma.
  - Controles de **rotación** (gobo y prisma): Indexación (ángulo 0-360°), Giro horario y Giro antihorario con
    velocidad. Usan la convención habitual (0-50 % índice, 50-75 % horario, 75-100 % antihorario); como cada
    aparato tiene sus propios rangos, el deslizador DMX ajusta el valor exacto. Lo mismo vale para los slots
    de gobo y los tercios del prisma.
- **Presets**: botones por tipo de preset; clic para aplicar, clic derecho para eliminar.
- **Selector de Color**: rueda de color, faders RGBW y colores rápidos en vivo sobre la selección. Si alguna
  luminaria seleccionada tiene canales de **Ámbar**, **UV**, **Blanco cálido** o **Blanco frío**, aparecen sus
  deslizadores (0-100 %) debajo de la rueda.
- **Intensidad / Obturador**: encoder (arrastrar o rueda; Shift para paso fino), fader y botones de nivel.
  Con luminarias que tienen **Obturador** (Shutter) aparece su fader y los botones **Abierto** (255) y
  **Cerrado** (0).
- **Ejecutores**, **Botones de Ejecutores** y **Masters Especiales**: ver sus capítulos. Doble clic en el
  nombre de un ejecutor (o clic derecho -> "Renombrar Ejecutor...") para ponerle un nombre como "Escena 1",
  "Rojo" o "Frontales". El nombre se ve en los dos modos y se guarda con el show.
- **Reloj y Cronómetro**: reloj y cronómetro escénico (INICIAR, PAUSA, REINICIAR).

### Zonas de escenario

Las zonas son rectángulos de referencia con nombre y color que se dibujan en la Vista de Escenario, por debajo
de las luminarias. Sirven para ubicarse ("¿esa luz cae en Calle 1 o en el Frente?") y no afectan a la salida
DMX. Para verlas y editarlas, marca **Mostrar referencias de escenario**; aparecen dos botones:

- **+ Zona**: agrega una zona nueva en el centro, ya seleccionada.
- **Referencias típicas**: reemplaza las zonas por Foro, Centro y Proscenio.

Todo lo demás se hace directamente con el mouse sobre la planta:

- **Seleccionar**: clic sobre el rectángulo o el texto de una zona. Queda con un marco resaltado y un tirador
  (cuadradito blanco) en cada esquina. Un clic en el fondo vacío la deselecciona.
- **Mover**: arrastra la zona a cualquier lugar del escenario; no puede salirse de los bordes de la planta.
- **Redimensionar**: arrastra uno de los tiradores de las esquinas para cambiar el ancho y el alto. El puntero
  cambia de forma para indicarte si vas a mover o a redimensionar.
- **Menú contextual** (clic derecho sobre la zona):
  - **Editar Zona...** (también con doble clic): cambia la etiqueta (por ejemplo "Calle 1" o "Frente") y el
    color. El borde y el texto usan ese color y el fondo el mismo color translúcido; la barra de transparencia
    del selector permite hacerla más o menos visible. **Aplicar** (o Enter) guarda; **Cancelar** (o Esc) descarta.
  - **Eliminar Zona**: la borra al instante.
- **Tecla Supr** (Delete): borra la zona seleccionada, con el foco en la Vista de Escenario.

Las luminarias están siempre por encima: un clic sobre un círculo selecciona la luminaria, no la zona que tiene
debajo. Cada cambio marca el show como modificado (asterisco en el título) y, al guardar, las zonas quedan en
el archivo del show con su posición (`x`, `y`), tamaño (`w`, `h`), etiqueta y color (`"#RRGGBBAA"`). Los shows
anteriores, sin color, se abren con el color por defecto.

### Monitor de Lista de Cues (ventana flotante)

**Vista -> Ventanas -> Monitor de Cuelist (Ventana Flotante)** (o F3), en Modo Avanzado y en Modo Simple. Es una
ventana independiente pensada para una pantalla secundaria (arrástrala al otro monitor y maximízala). No tiene
controles de grabación ni edición; la Lista de Cues de la ventana principal sigue igual.

- Encabezado en vivo: **Cue Actual** grande (número, nombre y tiempo en escena), **Próximo Cue** con su
  disparo, barra de fundido en tiempo real y botones ATRÁS, PAUSA y GO.
- Tabla con todas las cues del ejecutor seleccionado: Número, Nombre, Fade In, Fade Out, Delay, Disparo y
  Notas completas. La fila del cue actual se resalta en ámbar y la del próximo en verde; la tabla se desplaza
  sola al cue en escena.
- Mientras el monitor está abierto la interfaz no reduce su refresco, aunque el foco esté en otra ventana o
  en otra aplicación.

### Herramientas

- **Editor de Luminarias** (Herramientas -> Editor de Luminarias, Ctrl+E): ventana independiente para los perfiles.
  - **Crear Perfil**: perfil nuevo con un canal de Dimmer.
  - **Editar Perfil...**: abre uno de la librería `fixtures/` o el de una luminaria del show.
  - **Exportar JSON**: guarda el perfil en `fixtures/<fabricante>_<aparato>.cdjf` (o en la ruta escrita). `.cdjf`
    (CueDMX Fixture) es el formato actual; los `.candileja-fixture.json` y `.json` anteriores se siguen leyendo.
  - **Importar...**: selector de archivos propio (carpeta actual, Subir, Librería) con el filtro
    `Perfiles de Luminaria (*.cdjf, *.gdtf, *.json;*.candileja-fixture.json)`.
  - Para pasar una librería antigua al formato nuevo: `scripts/migrar_a_cdjf.sh [carpeta]` renombra en masa
    `*.candileja-fixture.json` a `*.cdjf` (no pisa archivos existentes).
  - El combo de atributo agrupa por familia; los canales de 8 o 16 bits definen Coarse y Fine.
- **Importador GDTF** (`.gdtf`): descomprime el archivo en memoria, lee `description.xml` y convierte cada
  modo DMX en un perfil: canales, nombres de atributo, resolución (8/16 bits; 24/32 bits reservan los bytes
  extra como Dummy), valor por defecto y de highlight. Si hay varios modos, pide elegir uno. Los atributos sin
  equivalente se importan como Dummy y se listan en "Avisos de la importación GDTF"; también se avisa de los
  canales en DMXBreak distinto de 1, que se omiten. Las geometrías referenciadas (aparatos multicelda) se
  repiten una vez por celda. De las ruedas de color y de gobos se importan los **tramos con nombre**: el nombre
  de cada filtro o gobo, su rango DMX y, en las ruedas de color, el color real del filtro.
- **Asignación de Luces (Parcheo)** (Ctrl+P): solo la asignación operativa.
  - **Perfil:** elige un perfil de la librería o uno que ya esté en el show.
  - **ID inicial:**, **Cantidad:**, **Universo:** y **Dirección:** se ajustan con `[-] [valor] [+]` (ver el
    capítulo **Campos numéricos y diálogos**). **Siguiente libre** propone el primer ID y la primera dirección
    libres para la cantidad indicada.
  - **Nombre:** y **Parchear** dan de alta las luminarias (con varias, el nombre se numera: "Frontal 1",
    "Frontal 2"...).
  - La tabla "Luminarias asignadas" renombra, cambia universo y dirección (con los mismos botones `-` / `+`) o
    quita luminarias.
- **Configuración -> Red y Nodos**: selector de salida (Automático / Nodo USB / Red), modo Art-Net / sACN, destinos
  Art-Net (IP, puerto y universos, por ejemplo "1-4"), salida USB-DMX, IP local del equipo y dirección de CueDMX
  Remote (ver "Red y salidas DMX").
- **Configuración -> Preferencias Generales**: se guardan en `config_local.json` (junto a `cuedmx-gui.ini`).
  - **Vista por omisión al iniciar**: Modo Simple o Modo Pro. Con Modo Simple (escuelas), cuedmx-gui abre
    directamente la vista simple y el paso al Avanzado pide el PIN. `--simple` o `--pro` al arrancar mandan
    sobre la preferencia.
  - **Auto-guardado**: cada 2, 5 o 10 minutos (por defecto 5) o desactivado. Si el show tiene cambios sin
    guardar, se escribe en segundo plano una copia en `shows/.backup/<NombreShow>_autosave.cdj.json` y aparece
    el aviso "Copia de respaldo guardada" en la esquina inferior derecha. La copia no reemplaza al show ni quita
    el asterisco de cambios pendientes; para recuperarla, cópiala a `shows/` y ábrela con Cargar show.
- **Show -> Guardar show / Cargar show** (Ctrl+S / Ctrl+O): lista los shows de `shows/` con fecha y tamaño.
  Doble clic o "Cargar" abre uno; para guardar, elige uno de la lista (pide confirmación antes de sobrescribir)
  o escribe un nombre nuevo.
- **Show -> Show nuevo** (conserva el PIN):
  - **Mantener Luces y Parcheo (Patch)**: vacía cues, notas, ejecutores y programador; conserva luminarias,
    canales DMX, universos, presets y la red actual.
  - **Empezar desde cero (Borrar Todo)**: vacía también luminarias, patch y presets, y aplica la red
    predeterminada del equipo.
- En Modo Avanzado, la barra superior muestra el Master General (GM), el Apagón (BO), el isotipo y
  `CueDMX - [Muestra_Final]` (con asterisco, `[Muestra_Final *]`, si hay cambios sin guardar; al guardar
  desaparece) y, a la derecha, el **indicador de transmisión DMX**, igual que en el Modo Simple (ver
  "Indicador DMX ON / DMX OFF"). Los detalles de red quedan en Configuración -> Red y Nodos. Si hay cambios
  pendientes, CueDMX avisa antes de cerrar la aplicación o de crear un Show nuevo.

### Indicador DMX ON / DMX OFF

Los dos modos muestran el mismo indicador en el extremo derecho de la barra superior:

- **● DMX ON** (LED y texto en verde): el motor está transmitiendo a 40 Hz y hay al menos un nodo de salida activo.
- **● DMX OFF** (LED y texto en rojo): el hilo de salida se detuvo o no hay ningún nodo activo; las luces no
  reciben señal. Revisa Configuración -> Red y Nodos (en Modo Avanzado).

Al pasar el mouse por encima aparece la **IP de emisión activa** (por ejemplo `2.0.0.15` o `127.0.0.1`). Así la
barra queda limpia y el dato técnico sigue a mano cuando hace falta.

## Layout 2D y Pool de Layouts

La **Vista de Escenario** (Layout 2D) es el plano libre donde se colocan las luminarias. Cada show tiene un **Pool de
Layouts** (siempre al menos uno): cada layout guarda sus propias posiciones por luminaria, su cámara (encuadre y
zoom) y sus objetos. El selector de la cabecera permite cambiar de layout; el botón `+` crea uno **vacío** o una
**copia del actual**, y también hay renombrar y eliminar (el último layout no se puede borrar; eliminar uno pierde sus
posiciones, cámara y objetos, pero no toca las luminarias). Un show antiguo con un solo plano se abre con un layout
**General** que muestra todo el patch.

### Cámara y zoom

- **Rueda del mouse**: desplaza el plano en vertical. **Mayús + rueda**: en horizontal. **Ctrl + rueda**: zoom
  (de 50 % a 300 %) centrado en el puntero.
- **Botón central** del mouse, o la herramienta **Mano** con el botón izquierdo: arrastra el plano.
- **[ - ] [ % ] [ + ]**: zoom por pasos; un clic en el porcentaje vuelve al 100 % y centra. **Fit** encuadra todas las
  luminarias y objetos.
- La grilla es continua y cubre todo el panel, también con zoom menor al 100 %.

### Etiquetas según el zoom

Para que el plano siga legible, el rótulo de cada luminaria se adapta al espacio libre que tiene frente a sus
vecinas (LOD tipográfico dinámico):

- **Con espacio (60 px o más)**: nombre completo e intensidad.
- **Espacio medio (35 a 59 px)**: nombre acortado con puntos suspensivos.
- **Espacio escaso (menos de 35 px)**: solo el ID dentro del aro y la intensidad. El nombre completo sigue en el tooltip.

### Herramientas del plano

- **Snap**: ajusta el arrastre a la grilla (paso configurable); Ctrl o Mayús invierten su estado mientras se arrastra.
- **Alinear H / Alinear V**: igualan la X o la Y de la selección a las del primer foco seleccionado.
- **Distribuir**: reparte la selección en forma pareja entre los dos extremos.
- **Objetos del mapa** (menú **Herramientas...**): etiquetas de texto, rectángulos escénicos y **botones** que seleccionan
  un grupo o aplican un preset con un clic. Se guardan con el layout.
- **Aparatos multicelda**: se dibujan como un bloque con sus celdas. Un clic en el borde selecciona el aparato
  entero; un clic en una celda selecciona `1.k`.

## Aparatos multicelda (celdas)

Una barra LED o un panel de varios segmentos se trata como un **Master** (instancia 0) más **N celdas**. El
programador, los cues, los presets, los efectos y la reproducción trabajan sobre cada celda por separado.

```
Fixture 1            (el aparato completo)
1.3                  (la celda 3)
1.1 Thru 1.12        (celdas 1 a 12)
1.0   o   1.Main     (solo el Master)
. 2 Thru 4 @ 50      (celdas 2 a 4 de los aparatos ya seleccionados)
```

- La Hoja de Luminarias muestra filas hijas desplegables por celda; la Hoja de Tracking tiene una fila por celda y atributo.
- El **Grand Master** escala el dimmer Master del aparato; si no lo tiene, los dimmers de las celdas (nunca ambos a la vez).
- Un perfil GDTF con varias referencias de geometría se importa con una celda por referencia.

## Grupos y pools

La ventana **Grupos** muestra una rejilla de celdas con páginas (de 8 a 64 celdas por página). Un grupo guarda la
selección actual con un nombre y un color:

- **Clic en la celda**: selecciona el grupo. **Clic derecho**: actualizar, renombrar, cambiar color o borrar.
- Por consola: `Store Group 3 Frontales`, `Group 3`, `Update Group 3`, `Label Group 3 Contras`,
  `Color Group 3 #3B82F6`, `Delete Group 3`.

Los demás pools usan la misma rejilla: **Pool Dimmer**, **Pool Posición**, **Pool Color** y **Pool Gobo y Beam** (un
preset de cada tipo; `Record Preset 5 Type Position`), **Pool de Efectos** y **Pool de Macros**. Un preset puede llevar color
de identificación (`Color Preset 1 #FF0000`) y `Edit Preset <id>` lo vuelca al programador para retocarlo
(`Update Preset <id>` lo sobrescribe).

## Efectos (FX Engine)

Los efectos son modulaciones matemáticas calculadas a 40 Hz sobre **Dimmer, Pan, Tilt y color RGB**. Se aplican a la
selección desde la ventana **Efectos (FX Engine)** o desde el Pool de Efectos y se guardan con el show.

- **Forma** de onda: Sine, Cosine, Saw, Ramp y Pwm (con **Width / Duty Cycle**).
- **Speed (BPM)**, **Size**, **Center**, **Phase** (desfase en abanico entre aparatos) y **Wings (1..4)**, que espeja
  el movimiento. **Groups (0..16)** agrupa los aparatos de a N en bloques que comparten la misma fase (con 10 aparatos, Groups 5 y fase 180°, los 5 primeros van a 0° y los 5 últimos a 180°).
- **Dirección**: Normal, Invertida (Reverse) o Rebote (Bounce).
- Cada componente tiene su amplitud: en un círculo, Pan y Tilt guardan la proporción física 1:2 (540° / 270°), y
  **Link / Proporción** enlaza o desacopla los ejes.
- **Catálogo de fábrica**: círculo, figura 8, pan wave, tilt sweep, wave / chase / pulse de dimmer, rainbow RGB y color chase.
- **Efectos de Usuario**: se definen en la propia ventana (destino Dimmer, Pan, Tilt, Pan-Tilt o Color RGB, onda y
  parámetros base) y quedan en el pool del show.

### Velocidad: Speed Masters y TAP

Hay un **Speed Master global** (BPM con multiplicadores 0.5x / 1x / 2x y botón **TAP** para marcar el pulso con
el dedo) y **cuatro Speed Masters** (Velocidad 1 a 4, de 20 a 240 BPM). Cada efecto elige cuál sigue con **Master de
velocidad**, o va con su propio BPM. Un ejecutor puede vincularse a un Speed Master (ver "Modos de ejecutor").

### STOMP y detener efectos

- `Fixture 1 Thru 8 Stomp [Dimmer | Position | Color | All]` frena la modulación de esa selección y familia de
  atributos. El programador recuerda el valor estático de lo frenado y el **siguiente cue grabado lo fija de forma
  explícita**, de modo que el tracking no arrastre el efecto.
- **Detener / Clear FX** quita los efectos de la selección. **LIMPIAR TODO** (`Clear All`) también detiene los efectos.
- Un botón ejecutor puede llevar un efecto en modo Alternar, Flash o Temporal.
- En el **Modo Simple**, el panel derecho tiene las pestañas **Control** y **Efectos** (efectos rápidos contextuales,
  STOMP, BPM, TAP, fase y master).

## Interfaz gráfica: Modo Simple

El Modo Simple está pensado para docencia y principiantes. No hay vistas que cambiar: todo lo necesario para
dar una función está a la vista a la vez, repartido en cinco zonas fijas.

```
  +------------------------------------------------------------------+--------+
  | Barra superior: show · DMX ON · Acceso Remoto · Modo Pro         |        |
  +-------------------------------------+----------------------------+ MASTER |
  | Planta del escenario (Layout 2D)    | Controles de la selección  |        |
  |                                     |                            | fader  |
  +-------------------------------------+----------------------------+        |
  | Reproductor de la obra              | Accesos rápidos            |   BO   |
  +-------------------------------------+----------------------------+        |
  | Mensajes · Espacio = GO · DESHACER · LIMPIAR TODO                |        |
  +------------------------------------------------------------------+--------+
```

### Barra superior

Solo muestra lo que necesita saber quien opera:

- `CueDMX - [Nombre del show]`, con asterisco (`[Muestra_Final *]`) si hay cambios sin guardar.
- **● DMX ON** en verde cuando las luces reciben la señal; **● DMX OFF** en rojo si el motor se detuvo o no hay
  ningún nodo activo. Al pasar el mouse por encima se ve la IP de emisión; el resto de los datos de red quedan
  en el Modo Avanzado.
- **Acceso Remoto: http://<IP>:8080**: la dirección para abrir CueDMX Remote desde un celular o una tablet
  conectados a la misma red.
- **Modo Pro** (botón con candado): pide el PIN docente para pasar al Modo Avanzado (igual que F1).

### Planta del escenario (izquierda)

La misma planta 2D de la Vista de Escenario. Cada luminaria es un círculo con su número; debajo se leen su
nombre y su intensidad, y el círculo se ilumina con el brillo y el color reales que tiene en escena.

- **Clic** sobre una luminaria: la selecciona (y deselecciona las demás).
- **Ctrl+clic**: suma o quita luminarias de la selección.
- **Arrastrar en el fondo**: dibuja una caja y selecciona todo lo que quede adentro.
- **TODOS**: selecciona todas las luminarias del show.
- **LIMPIAR**: quita la selección. Los valores que ya pusiste se mantienen (para vaciarlos, LIMPIAR TODO).
- **Escenas Frecuentes** (desplegable): ver más abajo.

Las zonas de escenario se ven si el show las tiene activadas; se crean y editan desde el Modo Avanzado.

### Escenas Frecuentes

El desplegable **Escenas Frecuentes**, al lado de TODOS y LIMPIAR, guarda hasta 16 escenas con nombre del show:

- **Clic en una escena**: la pone en los controles (reemplaza los valores y selecciona sus luminarias).
- **+ Guardar escena actual...**: guarda lo que hay en los controles con un nombre, en una ranura libre (o la que
  elijas en el diálogo).
- **...** al lado de cada escena: **Actualizar con los controles actuales**, **Renombrar** o **Eliminar**.

Cada escena vive en un preset del pool (tipo All, visible en el Modo Avanzado). Si grabas un cue después de
recuperar una escena, el cue guarda la referencia a ese preset en vez de los valores sueltos; al actualizar la
escena, todos los cues que la usan cambian al instante (el diálogo avisa cuántos). Los controles que muevas después
de recuperarla quedan como valores propios del cue. Eliminar una escena conserva su preset si algún cue lo usa.

### Controles de la selección (derecha)

Este panel cambia según lo que hayas seleccionado. Arriba muestra el nombre (o la cantidad de luminarias) y el
modelo; debajo, una hilera de **pestañas** grandes, cómodas para tocar con el dedo, que agrupan los controles
por familia. Solo aparecen las pestañas de los canales que tienen **todas** las luminarias seleccionadas: así
nunca hay un control que no hace nada. Cada pestaña usa todo el alto del panel, sin barras de desplazamiento.

**[ INTENSIDAD / COLOR ]** (luminarias con dimmer o con color):

- Fader vertical de intensidad con el porcentaje y los botones **FULL**, **50%** y **0%**. En aparatos de color
  sin canal de dimmer, la intensidad escala el color elegido.
- **FOCO**: pone la selección al 100 % en blanco con el obturador abierto, para enfocar o probar lámparas
  (incluso con el Master o el Apagón a cero). Al pulsarlo de nuevo vuelve al instante a lo que tenía.
- En aparatos con mezcla de color (RGB / RGBW o CMY): rueda de mezcla, colores rápidos (Rojo, Ámbar, Azul,
  CTO...) y, si todos tienen canal blanco, el deslizador **Blanco**. Si tienen **Ámbar**, **UV** o blancos
  adicionales, sus deslizadores aparecen debajo.
- En aparatos con **rueda de color fija** (por ejemplo un cabezal tipo beam): un botón por filtro, pintado con
  su color, y el fader de recorrido completo para medios colores (ver **Ruedas de color y de gobos**). Si el
  aparato tiene mezcla y rueda fija, se ven las dos secciones, una debajo de la otra.

**[ POSICIÓN ]** (cabezales móviles con Pan y Tilt):

- Pad XY: el eje horizontal es Pan y el vertical es Tilt (arriba = 100 %). Con Shift el movimiento es fino.
- Deslizadores de **Pan** y **Tilt** (grueso) y su ajuste **fino** de 16 bits, con el valor DMX al lado.
- **CENTRAR**: lleva Pan y Tilt al 50 %, la posición central del cabezal.

**[ HAZ / BEAM ]** (luminarias con obturador, zoom, foco, iris o frost):

- **Obturador** (Shutter) con los botones **Abierto**, **Estrobo** (velocidad media; se ajusta con el
  deslizador, según el aparato) y **Cerrado**.
- **Zoom**, **Focus**, **Iris** y **Frost**, cada uno con su deslizador de 0 a 100 %.

**[ GOBOS / ÓPTICA ]** (luminarias con rueda de gobos o prisma):

- Selector de **Gobo**: un botón por gobo y el fader de recorrido completo para medios gobos (ver **Ruedas de
  color y de gobos**). Si el aparato tiene una segunda rueda, aparece **Gobo 2**.
- **PRISMA: ON / OFF**: inserta o retira el prisma.
- Controles de **rotación** del gobo y del prisma (ver abajo).

Ejemplo: si seleccionas un dimmer convencional y un par LED RGB, solo verás la pestaña **INTENSIDAD / COLOR**
con el fader y FOCO, porque el dimmer no tiene color. Si seleccionas solo los pares LED, aparece también la
rueda de color. Si seleccionas un cabezal móvil, aparecen además **POSICIÓN**, **HAZ / BEAM** y, si los tiene,
**GOBOS / ÓPTICA**.

### Rotación continua (gobo y prisma)

Los canales de rotación se manejan con un deslizador de **-100 % a +100 %**:

- **Hacia la izquierda** (valores negativos): giro **antihorario**; cuanto más lejos del centro, más rápido.
- **En el centro (0 %)**: **detenido**. El botón **Quieto** lo lleva directo ahí.
- **Hacia la derecha** (valores positivos): giro **horario**, también más rápido hacia el extremo.

El valor actual se lee arriba del deslizador (por ejemplo "Rotación del prisma: +40%"). CueDMX usa la
convención más habitual de estos canales (0-50 % índice, 50-75 % giro horario, 75-100 % antihorario); como cada
aparato tiene sus propios rangos, para un ajuste exacto está la pestaña Beam o Gobo de **Atributos por
Familia**, en el Modo Avanzado.

### Columna MASTER (derecha)

Una columna fija, siempre visible, sin importar qué esté seleccionado:

- **Fader de Grand Master**: escala toda la salida de 0 a 100 % (con la escala marcada al costado). Es grande
  para usarlo con el dedo; **doble clic** lo lleva directo a 100 %.
- **BO** (Blackout, en rojo): apaga toda la intensidad al instante. Mientras está activo el botón parpadea y
  debajo aparece **BLACKOUT ACTIVO**; vuelve a pulsarlo para recuperar la luz.

Ambos siguen al motor en todo momento: si alguien cambia el Master o el Blackout desde la línea de comandos o
desde CueDMX Remote, la columna lo muestra.

### Reproductor de la obra (abajo a la izquierda)

- **Ejecutor: 1 - Obra** (desplegable): elige el **ejecutor activo**. GO, PAUSA, ATRÁS, GRABAR y la edición de cues actúan
  sobre él. La lista muestra siempre los ejecutores 1 a 8 y, además, los que tengan cues.
- **SELEC**: queda parpadeando; el siguiente toque sobre un Acceso Rápido lo convierte en ejecutor activo
  **sin dispararlo**. ESC o SELEC de nuevo cancelan.
- **Renombrar**: cambia el nombre del ejecutor activo (por ejemplo "Obra" o "Acto 2").
- **Editar Cues...**: abre una ventana con la Lista de Cues del ejecutor activo (número, nombre, Entrada,
  Salida, Espera y Notas / Info). Toca un cue para editar su nombre, sus notas (por ejemplo "Entra cuando el
  actor se va") y sus tiempos con los botones -1s, -0.5, +0.5 y +1s. "IR A ESTE CUE" (o doble clic en la fila)
  lo reproduce. Los cambios se aplican al momento, se pueden deshacer y, si el show ya tiene archivo, se
  guardan solos en él.
- **CUE ACTUAL** y **PRÓXIMO**: número y nombre en grande, con la barra de fundido debajo.
- **Fader de cuelist**, con su valor escrito arriba (por ejemplo "Master Exec 1: 100%") y dos funciones:
  - **Master**: nivel de salida (0 a 100 %) del ejecutor activo.
  - **Cruza Manual**: llevas tú el paso al cue siguiente. Al mover el fader de un extremo al otro, la escena
    cruza al ritmo de tu mano (el tiempo del cue no corre); el siguiente recorrido, en sentido contrario, pasa al
    próximo cue. GO sigue funcionando con los tiempos normales.
- **ATRÁS**, **PAUSA** y **GO** (el botón verde grande; también con la barra espaciadora).
- **GRABAR**: ver la sección siguiente.

### Grabar sin escribir comandos

Hay un único botón **GRABAR** que guarda lo que hiciste en los controles en el ejecutor activo:

- Si el ejecutor **todavía no tiene cues**, graba directamente el **Cue 1**. No hay nada que elegir.
- Si **ya tiene cues**, abre un diálogo con botones grandes:
  - **+ Crear Siguiente Cue**: graba una memoria nueva a continuación de la última. Debajo puedes escribirle
    un nombre (por ejemplo "Escena 4") y elegir su **Tiempo** de fundido en segundos.
  - **<-> Sobrescribir Cue Actual**: reemplaza por completo el cue que está en escena con lo que hay ahora.
  - **(+) Fusionar con Cue Actual (Merge)**: agrega al cue en escena solo los cambios que hiciste y conserva el
    resto de lo que ya tenía.
  - **Cancelar** (o Esc): cierra sin grabar.

Sobrescribir y Fusionar necesitan un cue en escena (pulsa GO antes). Si no tocaste ningún control, no hay nada
que grabar: aparece un aviso y no se graba nada.

¿Cuál usar? Para avanzar en la obra, **Crear Siguiente Cue**. Para corregir un cue que salió mal,
**Sobrescribir**. Para retocar una o dos luces sin rehacer todo el cue, **Fusionar**. Y si te equivocas,
**DESHACER** anula la última grabación.

### Accesos rápidos (abajo a la derecha)

Aquí aparecen como botones los **demás ejecutores que tienen cues** (todos menos el activo): el humo, un
estrobo, un efecto de tormenta... Sirven para disparar efectos sin dejar de seguir la obra.

- Cada botón muestra el número y el nombre del ejecutor y cómo se comporta:
  - **ON / OFF** (Alternar): un toque lo enciende y otro lo apaga. Ideal para efectos que quedan andando.
  - **FLASH**: encendido al 100 % solo **mientras lo mantienes presionado**. Ideal para humo o un golpe de
    estrobo.
  - **TEMP** (Temporal): encendido a su nivel mientras lo mantienes presionado.
- **Color Coding**: el botón toma el color asignado al ejecutor; aparece atenuado mientras está apagado y
  pleno, con borde blanco, mientras está activo. Así se reconoce de un vistazo qué está sonando.
- **Clic derecho** sobre un botón: cambiar el modo (Alternar / Flash / Temporal), el color o el nombre.

Para crear un acceso rápido: elige otro ejecutor en el selector (por ejemplo el 2), arma la escena, pulsa
**GRABAR** y vuelve a elegir el ejecutor de la obra. El ejecutor 2 ya aparece como botón.

### Fila inferior

Mensajes de lo último que pasó (en verde si salió bien, en rojo si hubo un problema), el recordatorio
**Espacio = GO** y dos botones:

- **DESHACER**: anula la última grabación (o acción). Es el mismo historial que DESHACER en el Modo Avanzado.
- **LIMPIAR TODO**: deselecciona las luminarias, vacía los valores que pusiste y apaga Resaltar, en un paso.

### Bloqueo con PIN

Desde el Modo Simple no se puede pasar al Modo Avanzado sin PIN (por defecto 1234). F1 o
"Vista -> Modo Avanzado" piden el PIN con un teclado numérico. En Modo Simple también se bloquean las
herramientas de asignación de luces y red.

Para cambiarlo: "Configuración -> Cambiar PIN de Seguridad". Hay que escribir el **PIN actual**, el **nuevo PIN**
(de 4 a 6 dígitos) y **confirmarlo**. Si el PIN actual no es correcto o los nuevos no coinciden, aparece un
aviso en rojo y no se cambia nada. El nuevo PIN se guarda en el show actual (si todavía no se ha guardado
ninguno, se pide un nombre). Un show sin PIN, o con un PIN no válido, usa 1234.
Es un bloqueo docente, no una medida de seguridad: el PIN se guarda sin cifrar dentro del archivo del show.

## Ruedas de color y de gobos

Muchos cabezales móviles no mezclan el color: tienen una **rueda de color** con filtros fijos (rojo, azul,
CTO...) y una o dos **ruedas de gobos** (las figuras que se proyectan). Cada rueda es un único canal DMX: según
el valor, la rueda gira hasta dejar un filtro o un gobo delante de la lámpara. CueDMX las maneja igual en el
Modo Simple (pestañas **INTENSIDAD / COLOR** y **GOBOS / ÓPTICA**) y en el Modo Avanzado (Atributos por
Familia, pestañas **Color** y **Gobo**).

**Botones de selección directa.** Si el perfil del aparato declara los tramos de la rueda (por ejemplo, porque
se importó de un archivo GDTF), aparece un botón por cada tramo con su nombre: "Abierto", "Rojo", "Congo
Blue"... En las ruedas de color, cada botón está pintado con el color real del filtro. Al tocarlo, la rueda va
al centro de ese tramo. El tramo que está en escena se ve con su color pleno y un borde blanco; los demás,
atenuados. Al pasar el mouse por encima de un botón se ve su rango DMX (por ejemplo "Rojo · DMX 10 a 19").

**Fader de recorrido completo.** Debajo de los botones hay un deslizador de **0 % a 100 %** (DMX 0 a 255) que
recorre la rueda entera. Arriba se lee la posición actual, por ejemplo "Rueda de color: 12% · DMX 31 · Rojo".
Sirve para dejar la rueda en un punto intermedio entre dos tramos:

- **Medios colores** ("split colors"): media lente de un color y media del siguiente, un efecto muy usado en
  conciertos.
- **Medios gobos**: dos figuras cortadas a la vez, o un gobo descentrado.
- Corregir la posición exacta de un filtro cuando el aparato no coincide del todo con su perfil.

**Perfiles sin tramos.** Si el perfil no declara los tramos de una rueda (un perfil creado a mano, por ejemplo),
CueDMX reparte la rueda en posiciones iguales: **Abierto**, 1, 2, 3... La cantidad se ajusta con
**Posiciones:** `[-] [8] [+]`. El fader de recorrido completo funciona igual.

**Selección de varios aparatos.** Los botones con nombre aparecen si todas las luminarias seleccionadas tienen
la misma rueda (el mismo modelo, por ejemplo). Si mezclas aparatos con ruedas distintas, se muestran las
posiciones repartidas y el fader, porque un mismo "Rojo" puede estar en valores DMX diferentes en cada modelo.

## Encoders y Faders (panel Atributos por Familia)

La cabecera del panel **Atributos por Familia** tiene el selector `[ Encoders ]` / `[ Faders ]`; la elección se
guarda en `config_local.json` (`"attribute_view": "knobs" | "faders"`) y se recuerda al reiniciar. Afecta a
Dimmer, Pan/Tilt, Color, Gobo y Beam.

- **Encoders**: perillas virtuales de 360° sin tope. Arrastra en vertical desde el centro (200 px por vuelta)
  o en círculo agarrando el aro; la **rueda del mouse** mueve 1 % por paso y **Shift + rueda** 0,1 % (ajuste
  fino). En el centro se lee el porcentaje y el valor DMX (0-255, o 0-65535 en canales de 16 bits como
  Pan/Tilt fino). Las perillas se acomodan en filas según el ancho del panel.
- **Faders**: deslizadores lineales anchos y altos, con un agarre grande pensado para pantallas táctiles, con
  porcentaje y DMX sobre la pista.

## Faders con la rueda del mouse

Todos los faders y deslizadores responden a la **rueda del mouse** (scroll): basta con apoyar el puntero
encima, sin hacer clic.

- Cada paso de la rueda sube o baja el valor un **1 %** de su recorrido.
- Con **Shift** presionado, el paso es de **0,2 %**, para ajustes finos.
- El cambio se aplica al instante: el valor pasa al programador igual que al arrastrar el fader.
- Mientras el puntero está sobre un fader, la rueda mueve el fader y **no desplaza el panel**. Para desplazar
  el panel, apoya el puntero en una zona sin controles.

Funciona en el Grand Master (columna MASTER y barra superior), el fader de cuelist (Master del ejecutor o
Cruza Manual), los faders de intensidad, Pan y Tilt (incluido el ajuste fino), los deslizadores de haz,
rotación y color, las ruedas de color y de gobos, los faders de ejecutores, los Masters Especiales y el Tiempo
del diálogo Grabar. Es muy cómodo para hacer subidas lentas con una sola mano: un paso de rueda por vez.

## Campos numéricos y diálogos

En toda la interfaz los campos se leen en orden natural: primero la **etiqueta** y después el control.

- Los números se ajustan con **`Etiqueta: [-] [valor] [+]`**: `-` resta un paso, `+` suma uno y el valor
  del medio se puede escribir directamente. Si se mantiene presionado `-` o `+`, el valor sigue cambiando.
- Los valores fuera de rango se corrigen solos (por ejemplo, una dirección DMX entre 1 y 512).
- En las tablas con cabecera (por ejemplo Universo y Dirección en "Luminarias asignadas") la etiqueta es el
  título de la columna y la celda muestra solo `[-] [valor] [+]`.

Dónde se ve:

- **Asignación de Luces (Parcheo):** Perfil:, ID inicial:, Cantidad:, Universo:, Dirección: (con el botón
  **Siguiente libre**) y Nombre:.
- **Lista de Cues** (Modo Avanzado), fila Grabar: **Cue:** y **Tiempo (s):**, seguidos de **Grabar Cue**.
- **Botones de Ejecutores:** **Desde ejecutor:** y **Botones:**.
- **Diálogo Grabar** (Modo Simple): **Nombre:** y **Tiempo:**, debajo de "Crear Siguiente Cue".
- **Cambiar PIN de Seguridad:** PIN actual:, Nuevo PIN: y Confirmar nuevo PIN:, alineados en columna.
- **Editar Zona:** Etiqueta: y Color:.
- **Deslizadores de atributos** (Obturador, Zoom, Ámbar...): el nombre va a la izquierda del deslizador, en
  columna, y el porcentaje dentro.

## Libreto y notas de obra

La ventana **CueDMX — Libreto y Notas** (botón **Libreto** en el Modo Simple; **Vista -> Ventanas -> Libreto y
Notas** en ambos modos) reúne el texto de la obra y las notas técnicas. Tiene dos pestañas:

- **Libreto de Obra**: el texto en Markdown plano. Los títulos que empiezan por `acto` o `escena` se ven más
  grandes; una línea `ANA: texto` resalta el nombre del personaje (en mayúsculas, hasta 32 caracteres).
- **Notas Técnicas del Cue Activo**: el **pie técnico** del cue en escena (campo `prompt_text` del cue), que se escribe
  ahí y se guarda con el show. También se muestra bajo el transporte del Modo Simple.

Barra de la ventana: **Seguidor de Libreto** (resalta y desplaza el texto hasta la escena del cue en vivo), **Editar**
(modo de edición del texto), **A -** y **A +** (zoom del texto, de 0,8 a 2,0) y **Maximizar / Restaurar tamaño**.

### Llamadas multidepartamentales

En el texto se escriben llamadas entre corchetes que se convierten en insignias de color. Los dos puntos son
opcionales, no distinguen mayúsculas y el número puede ser entero o decimal (`2`, `2.0`, `12.5`):

| Llamada | Departamento | Qué hace al hacer clic |
|---|---|---|
| `[cue 2.0]` | Iluminación | Ejecuta `Go Cue 2.0` |
| `[dmx: 2.0]` o `[luces: 2.0]` | Iluminación | Ejecuta `Go Cue 2.0` |
| `[audio: 1.0]` (también `play`, `sound`) | Audio | Solo informativa |
| `[video: 3.0]` (también `vid`) | Vídeo | Solo informativa |
| `[global: audio 1.0 luces 2.0]` | Cabina | Dispara la parte de luces (cue 2.0) |
| `[global: 5.0]` (también `all`) | Cabina | Dispara el cue 5.0 de luces |

Las llamadas de iluminación y globales se ven en ámbar; audio y vídeo, en gris azulado. Un texto opcional tras una barra vertical
(por ejemplo `[audio: 1.0 | Ambiente lluvia]`) se muestra como descripción de la memoria. Un corchete que no cumple el
formato queda como texto normal.

### Archivo maestro compartido `.cuescript.md`

El libreto puede vivir en un archivo de texto plano `.cuescript.md` que comparten las aplicaciones de la Suite Cue
(iluminación, audio y vídeo). En el menú **Archivo de Guion**:

- **Abrir archivo .cuescript.md** o crear uno nuevo y vincularlo al show.
- **Guardar Libreto** (escribe el archivo vinculado) y **Desvincular archivo externo** (el texto queda embebido en el show).
- **Exportar como Markdown (.md)**, **como HTML Teatral (.html)** y **como PDF Teatral (.pdf)** (papel A4 o Letter), listos para imprimir.

Si el archivo vinculado existe al cargar el show, **su contenido sustituye al texto embebido**: así todos los departamentos
ven siempre la misma versión.

### Sincronismo OSC

Cada vez que cambia el cue en escena (GO, salto desde el libreto, línea de comandos, MIDI o CueDMX Remote), CueDMX
envía por UDP un mensaje OSC 1.0 con la dirección `/cuedmx/active` y un único argumento de texto con el número del cue
(`"2.0"`, `"12.5"`, siempre con decimal). El destino por defecto es `127.0.0.1` puerto `9000`, pensado para el
seguidor de libreto y el reproductor de audio o vídeo que corren en el mismo equipo; el envío no bloquea el ciclo
de 40 Hz y, si nadie escucha, falla en silencio. El destino no se cambia desde la interfaz.

## Controladores MIDI

CueDMX acepta controladoras MIDI USB (faders, pads y botones) para manejar la consola sin tocar la
pantalla. Se configura en **Configuración -> Entradas Físicas (MIDI)** (Modo Avanzado).

1. Conecta la controladora y elígela en **Dispositivo**; **Refrescar** vuelve a buscarla y **Desconectar** la suelta.
   El dispositivo y las asignaciones se guardan en `config_local.json` (preferencias del equipo; no viajan con el show).
2. En **Asignaciones**, elige la función, pulsa **Aprender** (MIDI Learn) y mueve el fader o pulsa el botón de la
   controladora: el siguiente mensaje compatible queda asignado. El monitor de **Actividad MIDI** muestra lo que llega.

Funciones asignables:

| Función | Mensaje esperado |
|---|---|
| Grand Master | Fader (CC o Pitch Bend) |
| Fader de ejecutor (1..99, 2.1..) | Fader (CC o Pitch Bend) |
| Blackout | Nota (alterna) o CC (>= 64 activa) |
| Go, Pausa, Atrás, Flash, Off de un ejecutor | Nota o CC |
| Botón de ejecutor | Nota o CC; respeta su modo (Alternar, Flash, Temporal o Go) y su destino |
| Cue: Go, Pausa, Atrás, Off (cuelist principal) | Nota o CC |

- **Notas:** Note On pulsa y Note Off suelta (los pads con velocidad 0 cuentan como Note Off).
- **CC como botón:** un valor >= 64 es pulsado y < 64 suelto; actúa en el flanco.
- **Canal:** la asignación recuerda el canal MIDI de la controladora.
- **Páginas:** en **Salida MIDI (feedback)** se indica la **página de la superficie** y cuántos ejecutores
  controla cada página; con 8 faders físicos y la página 3, los faders gobiernan los ejecutores 17 a 24.
  El desplazamiento recorre faders con faders y botones con botones dentro de la misma página de ejecutores (no
  pasa del fader 99 a un botón ni de la página 1 a la 2).
- **Número de ejecutor:** el campo **Ejecutor** de una asignación se escribe como en la consola (`5`, `101`, `2.5`,
  `2.101`). Las asignaciones guardadas antes de las páginas se migran solas al abrir la aplicación.

**Feedback hacia la controladora.** Si eliges un puerto en **Salida**, la consola devuelve el estado: los LED
de pads y botones se encienden con el ejecutor en marcha (o en flash, pausa o blackout) y los **faders
motorizados** se reposicionan con el nivel del ejecutor. Al cambiar de página se reenvía todo. Solo se transmiten
los cambios.

En Linux la entrada y la salida usan ALSA (se necesita `libasound2-dev` al compilar); en Windows, WinMM. En
macOS no hay soporte MIDI todavía.

## Almacenamiento USB (pendrives)

CueDMX detecta de forma automática los pendrives conectados y los usa para copias de seguridad y para
llevar shows y perfiles de luminaria a otro equipo:

- **Windows:** unidades removibles D: a Z:.
- **Linux:** los volúmenes montados en `/media/<usuario>` y `/run/media/<usuario>`.

En cada pendrive se crea (si falta) la carpeta `CueDMX/` con dos subcarpetas: `shows/` para los shows
(`*.candileja.json`) y `fixtures/` para perfiles (`*.cdjf`, `*.candileja-fixture.json` y `*.gdtf`).

- **Guardar show (Ctrl+S):** el selector **Destino** ofrece "Almacenamiento local" y cada pendrive detectado. Con
  un pendrive, el show se guarda en `shows/` y además se copia a `CueDMX/shows/` del pendrive. La copia se
  escribe de forma atómica y sobrescribe una anterior con el mismo nombre.
- **Cargar show (Ctrl+O):** elige el pendrive en **Destino** para listar sus shows (con fecha y tamaño); al
  cargar uno se copia primero a `shows/` y se abre desde ahí.
- **Editor de Luminarias:** **Exportar a USB** e **Importar de USB** copian perfiles contra
  `CueDMX/fixtures/`.
- **Refrescar** vuelve a buscar los pendrives sin cerrar el diálogo (útil si lo conectas con el diálogo abierto).

Para un respaldo completo antes de una función, guarda el show en el pendrive y guarda un segundo archivo con
otro nombre; el auto-guardado (`shows/.backup/`) es una red de seguridad local y no sustituye a la copia externa.

## Red y salidas DMX

La ventana **Configuración -> Red y Nodos** reúne todas las salidas. El motor calcula 256 universos a 40 Hz y los
envía por **Art-Net**, **sACN** y/o **USB-DMX**. En la interfaz los universos se numeran desde 1 (Universo 1 =
Port-Address 0 de Art-Net).

### Selector de salida: Automático / Nodo USB / Red

Arriba de la ventana, tres opciones simples para quien no es técnico:

- **Automático**: mantiene la salida de red configurada y, además, **conecta solo el nodo USB** si lo detecta: el
  puerto guardado, si sigue presente, o el único puerto serie encontrado. Si no hay nodo USB, se queda en red y lo
  indica. El botón **Buscar nodo USB** repite la búsqueda. Con varios puertos y ninguno guardado, no elige por
  su cuenta: indica que elijas uno en «Nodo USB».
- **Nodo USB**: protocolo, puerto, universo y **Conectar / Desconectar** con estado claro (ver más abajo). La red
  sigue emitiendo según su modo.
- **Red (Art-Net / sACN)**: solo red; si había un puerto USB abierto, se cierra para dejarlo libre a otros programas.

La elección y el último puerto USB se guardan en `config_local.json` (`output_mode`: `auto`, `usb` o `network`).
Una configuración anterior sin ese dato conserva su comportamiento: con USB habilitado entra en «Nodo USB»; si no, en «Red».

### Art-Net

- Cada nodo Art-Net tiene IP de destino, puerto (6454) y lista de universos (por ejemplo "1-2, 5";
  vacío = todos). Un mismo nodo puede recibir varios universos.
- Los cambios se aplican al momento: al marcar/desmarcar "Activo", agregar o quitar un nodo, o al terminar de
  escribir una IP, puerto o universos.
- **La red se guarda dentro del show**. Al cargar un show con red guardada, sus nodos se aplican solos; un
  show antiguo sin red conserva la que ya estaba.
- **"Guardar como red predeterminada de este equipo"** la guarda en `config_red_default.json` (junto a
  `cuedmx-gui.ini`). Se aplica al abrir CueDMX y en cada Show nuevo, así no hay que reconfigurar la red
  en cada clase. Sin ese archivo, CueDMX emite en broadcast a 2.255.255.255, Universo 1.
- Arrancar con `--ip <dirección>` ignora la red predeterminada y usa un único nodo con todos los universos.
- La ventana de red avisa de los universos con luminarias que no llegan a ningún nodo.

### sACN (ANSI E1.31)

El **Modo de red** elige **Solo Art-Net**, **Solo sACN** o **Ambos**. sACN sale por multicast
`239.255.x.x` puerto 5568, con prioridad 100, y el universo n del motor es el universo sACN n. El campo
**Universos sACN** (por ejemplo `1-4`; vacío = todos) filtra cuáles se transmiten. Ambos ajustes se guardan en
`config_local.json`.

### Anuncio en la red local (CueRemote)

CueDMX se **anuncia solo** en la red local para que **CueRemote** (la app de control remoto de la Suite Cue para
Android, iOS y escritorio) lo encuentre sin escribir la IP. Se activa con **Anunciar CueDMX en la red local** en la
ventana de Red y se guarda en `config_local.json` (`discovery_enabled`, activado por defecto). Solo funciona si
CueDMX Remote está en marcha (no hay nada que controlar sin él).

- **Baliza UDP** (puerto 47800): cada 3 s, por cada tarjeta de red activa, y como respuesta inmediata a la consulta de
  CueRemote. Informa de `role` (`cuedmx`), nombre, show cargado, versión y el puerto de CueDMX Remote. Al cargar o
  guardar otro show, el cambio sale al instante.
- **mDNS / Bonjour** (servicio `_cuesuite._tcp`, puerto = el de CueDMX Remote): con registros `role`, `show` y
  `version`. Al cerrar CueDMX se envía la despedida y el servicio desaparece de inmediato.
- A la derecha de la casilla se ve el estado: `UDP + mDNS · 2 interfaces`, `solo UDP` o `desactivado`.
- **No afecta a la salida DMX**: corre en un hilo aparte y nunca toca el ciclo de 40 Hz. Si una tarjeta no admite
  broadcast o multicast, se ignora y el resto sigue; el anuncio nunca interrumpe Art-Net, sACN ni USB-DMX.
- Línea de comandos: `--no-discovery` lo desactiva y `--no-mdns` deja solo la baliza UDP (`cuedmx-gui` y
  `cuedmx-engine`).

Si tu red bloquea broadcast y multicast (algunos routers Wi-Fi o redes con aislamiento de clientes), CueRemote no
verá a CueDMX solo: usa **Red > Conexión manual** en CueRemote con la IP del equipo y el puerto 8080. Hay que permitir
en el cortafuegos UDP 47800 y 5353 de entrada. Si en el equipo corre Avahi o Bonjour, conviven sin problema (CueDMX usa
su propio nombre de host `cuedmx-<equipo>.local`).

### Salida USB-DMX

Transmite **un universo** del motor (por defecto el 1; se cambia con **Universo**) junto a la red. Admite dos
protocolos: **Enttec Pro** (Enttec DMX USB Pro) y **Open DMX** (Enttec Open DMX / adaptadores FTDI directos, 250 kbaud
8N2 con BREAK).

1. Conecta el adaptador. Al abrir la ventana, o al pulsar **Escanear / Refrescar**, CueDMX lista los puertos serie
   sin que tengas que escribir `COM3` a mano; si hay un único puerto y no hay otro válido elegido, lo preselecciona.
   También se puede **Escribir manualmente...** un puerto.
2. Elige el protocolo y pulsa **Conectar**. El estado se lee en pantalla: `Conectado · COM3 · transmitiendo Universo 1`
   o `Desconectado`.
3. Cambiar de protocolo o de puerto con el puerto abierto lo desconecta; pulsa **Conectar** para aplicar.

Puertos que se detectan, en orden natural (COM2 antes que COM10):

- **Windows**: los puertos COM del registro del sistema (COM1 a COM999).
- **Linux**: `/dev/ttyUSB*` y `/dev/ttyACM*`.
- **macOS**: `/dev/cu.usbserial-*` y `/dev/cu.usbmodem*` (se prefieren los `cu.` a sus gemelos `tty.`).

La apertura del puerto la hace la interfaz, nunca el ciclo de 40 Hz: si el puerto está ocupado o falla, el motor
no reintenta en cada cuadro.

### Si el nodo USB no conecta

Cuando no hay puertos o falla la apertura, la ventana muestra el motivo en rojo y dos desplegables de ayuda:

| Motivo | Qué significa y qué hacer |
|---|---|
| Puerto no encontrado | No hay puerto COM expuesto. En Windows, revisa «Cargar VCP» (abajo) y reconecta el USB. En Linux y macOS, comprueba que el adaptador esté conectado. |
| Puerto ocupado | Otro programa DMX lo tiene abierto (en Windows aparece como acceso denegado). Ciérralo y vuelve a conectar. |
| Sin permisos (Linux y macOS) | En Linux, ejecuta `sudo scripts/install_udev_rules.sh` y reconecta el adaptador, o añade tu usuario al grupo `uucp` o `dialout` (`sudo usermod -a -G uucp $USER`) y vuelve a iniciar sesión. En macOS, revisa los permisos del dispositivo. |
| No se pudo configurar | El puerto abrió pero no aceptó la configuración serie: no es un adaptador USB-DMX o el driver no es el correcto. |

**¿Cómo activar puerto COM en Windows?** (desplegable de la ventana):

1. Conecta el adaptador USB-DMX y abre el **Administrador de dispositivos**.
2. Despliega **Controladoras de bus serie universal** y haz doble clic en **USB Serial Converter**.
3. Abre la pestaña **Avanzadas** y marca **Cargar VCP** (Virtual COM Port). Acepta.
4. Desconecta el cable USB, vuelve a conectarlo y pulsa **Escanear / Refrescar**.

**Linux**: `sudo scripts/install_udev_rules.sh` instala la regla `99-cuedmx-usb.rules` (adaptadores FTDI 0403:6001, acceso
de lectura y escritura para todos los usuarios); después, reconecta el adaptador. **macOS**: si el adaptador no aparece, instala el driver FTDI VCP del fabricante y reconecta.

## Control remoto web

Abre `http://<ip-del-equipo>:8080` desde un móvil o tablet en la misma red (la dirección se ve en la barra superior del
Modo Simple y en Configuración -> Red y Nodos). **CueDMX Remote** funciona sin Internet, en una red local aislada, con
una estética oscura antirreflejo y botones amplios para dedos. Nunca interviene en el ciclo de 40 Hz: si el navegador
se cuelga o se desconecta, la salida DMX sigue igual.

### Cabecera fija

Siempre visible, en todas las vistas:

- Nombre del show (con asterisco si tiene cambios sin guardar), punto de conexión (verde = conectado; si se pierde aparece
  una franja roja y se reintenta solo).
- Estado de la salida: **DMX ON / DMX OFF**, el protocolo (Art-Net, sACN o ambos) y si hay nodo USB, además del ejecutor
  seleccionado.
- **Cue actual** y **Próximo cue** con sus nombres y la barra de fundido.
- **BLACKOUT** con protección anti-toque accidental. Por omisión hay que **mantenerlo pulsado 1 s** (se llena una barra);
  en la vista Comandos, «Ajustes del Remote», se puede cambiar a **pulsar dos veces** o a **directo**. Soltar el
  blackout (cuando está activo) es siempre inmediato.
- Selector de las seis vistas.

### Las seis vistas

- **Layout**: el plano del layout activo (selector si hay varios) con cada aparato en su posición, con su intensidad y su
  color reales en vivo; los aparatos multicelda se dibujan como bloque de celdas. Se desplaza con un dedo, se hace zoom
  con dos dedos (o los botones `+` / `−`) y **Fit** encuadra todo. Un toque selecciona un aparato (o una celda, tocando
  dentro del bloque); con **Múltiple** activado, cada toque suma o quita de la selección. Los botones de grupo y de preset
  del mapa funcionan al tocarlos. Debajo: **Dimmer** (deslizador y `0%` / `50%` / `100%`), **colores rápidos**, **rueda de
  color** del sistema, **Highlight**, **Todo** y **Limpiar selección** (solo quita la selección, no borra valores).
- **Cues**: la lista del ejecutor seleccionado con el cue **actual** (ámbar) y el **próximo** (verde) destacados, tiempos de
  entrada, salida y espera, disparo, **notas** del cue y el pie técnico del cue en curso. **ATRÁS**, **PAUSA** y **GO**
  grandes; para saltar, toca un cue de la lista y pulsa **IR A CUE** (no salta con un toque suelto). La lista se desplaza
  sola al cue en escena.
- **Faders**: faders táctiles de ejecutores por **página** (`< Página 1 / 2 >`) en grupos de 3 a 8 según el ancho de la
  pantalla. La página 1 es `1..99` y las demás `2.1..2.99`, `3.1..3.99`...; cada fader tiene **FLASH** (mientras se
  mantiene), **GO** y **OFF**, su color y su estado en marcha.
- **Botones**: los 99 botones del **bloque** elegido de la página activa (`101..199`, `201..299`, `301..399`...), con su
  nombre, modo y destino. Respetan el modo de cada botón (Alternar, Flash, Temporal o Go) y su destino. Faders y botones
  son memorias separadas.
- **Masters**: Grand Master, masters especiales (Prog Time y Exec Time, con su interruptor MANUAL / ACTIVO), los cuatro
  **Speed Masters** (BPM de 20 a 240 y TAP) y **ALL STOP** (pide confirmación; detiene todos los ejecutores y efectos sin
  tocar el programador). Para evitar cambios accidentales, esta vista arranca **bloqueada**: se desbloquea con el botón
  superior durante 20 s de inactividad.
- **Comandos**: botones agrupados. *Selección*: Todo, Limpiar, Prev, Next, Impar, Par. *Intensidad y foco*: At Full, At 50%,
  At 0, Highlight, Blind / Ciego, Park, Unpark y Stomp. Debajo, la **línea de comandos** con la misma sintaxis que la
  consola y un teclado numérico plegable.

### Seguridad y límites

El control remoto no tiene contraseña: úsalo solo en redes de confianza. Desde el remoto no se puede salir del programa ni
guardar/cargar shows con rutas. Para no cargar la red ni el motor, el Remote muestra hasta 2048 aparatos y 600 cues.
Si recargas la página o cambias de pestaña se conserva la vista, la protección del Blackout y el modo de selección.

## Atajos de teclado

| Tecla | Acción |
|-------|--------|
| F1 | Modo Avanzado (pide PIN desde Simple) |
| F2 | Modo Simple |
| F3 | Monitor de Lista de Cues (ventana flotante) |
| Espacio | Master GO |
| P / Pause | Pausa de la cuelist |
| S | Store / Record (compone `Record Cue` en la línea de comandos) |
| U | Update Cue |
| B | Blind (alternar) |
| H | Highlight (alternar) |
| Supr (Delete) | CLEAR dual: toque corto = un paso de Clear; mantenida 2 s = Clear All inmediato |
| Ctrl+S | Guardar show |
| Ctrl+O | Cargar show |
| Ctrl+E | Editor de fixtures |
| Ctrl+P | Gestor de patch |
| Flechas arriba/abajo | Historial de la línea de comandos |
| Escape | Cancelar diálogo / SELEC / limpiar selección en la Fixture Sheet |
| Supr (Delete) con una zona seleccionada | Eliminar la zona de escenario (Vista de Escenario), en lugar de CLEAR |
| Rueda del mouse sobre un fader | Subir / bajar 1 % por paso |
| Shift + rueda del mouse sobre un fader | Ajuste fino: 0,2 % por paso |

### Gestor de atajos y Supr dual

Las teclas de acción (Store, Update, Blind, Highlight, GO, Pausa y CLEAR) se pueden reasignar en
**Configuración -> Atajos de Teclado...**: «Reasignar» y pulsar la tecla nueva (Escape cancela), «+» añade una
tecla secundaria (clic derecho sobre una tecla la quita), y las colisiones con otra acción se rechazan con un
aviso. **Restablecer valores de fábrica** vuelve a S, U, B, H, Espacio, P / Pause y Supr. F1-F3 y Ctrl+S/O/E/P
están reservadas. Los atajos no actúan mientras se escribe en un campo de texto ni con un diálogo abierto.

Se guardan en `~/.config/cuedmx/shortcuts.json` (Linux/macOS) o `%APPDATA%\CueDMX\shortcuts.json`
(Windows); el archivo se crea con los valores de fábrica la primera vez. Un archivo ilegible no se
sobrescribe: se usan los valores de fábrica hasta que se corrija.

**CLEAR dual (Supr por defecto)**: un **toque corto** (menos de 2 s) avanza un paso: 1º Clear Selección, 2º
Clear Activo (valores del programador), 3º Clear All. Si se **mantiene 2 s**, ejecuta de inmediato `Clear All`
sin esperar a soltar. El botón LIMPIAR muestra una barra de progreso mientras se mantiene (con la tecla o con
el clic sostenido).

## Archivos

- `*.candileja.json`: show completo (patch, perfiles, presets, cuelist, ejecutores, posiciones de la
  Layout View, zonas de escenario y PIN). Se escribe de forma atómica: un fallo nunca deja un show a medias.
- `fixtures/*.cdjf`: librería de perfiles de fixture (también se leen `*.candileja-fixture.json` y `*.json`). Los canales de rueda pueden llevar sus
  tramos con nombre en `"slots"` (`name`, `from` y `to` de 0 a 1, y `color` opcional en `"#RRGGBBAA"`).
- `*.gdtf`: archivos GDTF que se importan desde el Editor de Luminarias.
- `shows/.backup/*_autosave.cdj.json`: copias de respaldo del auto-guardado.
- `config_local.json`: preferencias de este equipo (vista al iniciar, auto-guardado, terminología, apariencia, modo de red y
  universos sACN, selector de salida, puerto y protocolo USB-DMX, MIDI y vista Encoders / Faders).
- `*.cuescript.md`: libreto maestro compartido de la Suite Cue (Markdown plano; ver "Libreto y notas de obra").
- `shortcuts.json`: atajos de teclado (ver "Gestor de atajos y Supr dual").
- `cuedmx-gui.ini`: distribución de paneles de la interfaz.

### Entrada rápida de teclado y atajos de usuario

- `A` dos veces seguidas (< 300 ms): `At Full` sobre la selección. `A` y un número (`A` `5`, `A` `5` `0`): `At 5`, `At 50`.
- `.` (punto o punto del teclado numérico): `At Zero`. `C` y un número (`C` `2`) o la línea `C2`: paleta de color 2.
- Configuración > Atajos de Teclado: catálogo por categorías (Intensidad, Transporte, Vistas, Macros, Sintaxis) y botón
  `[ + Añadir Atajo ]` para ligar una tecla a una Macro, una función nativa o un comando libre (se guarda en `shortcuts.json`).
- Vista > Control Master: fader vertical de Grand Master (rueda del ratón), BLACKOUT y FLASH GM (100 % mientras se mantiene).

### Conversor de librerías

Herramientas > Conversor de Librerías, o el binario independiente `cuedmx-converter` (sin red ni Art-Net):

```
cuedmx-converter --in ./fixtures/ --out qlc --dest ./export/
cuedmx-converter --in foco.cdjf --out gdtf --dest ./
```

Formatos (entrada y salida): CueDMX `.cdjf`, GDTF `.gdtf` (ZIP con `description.xml`), perfiles `.xml`, QLC+ `.qxf` y
Freestyler `.fxt` (`--out cdjf|gdtf|xml|qlc|fxt`). Una
carpeta se convierte entera. Las celdas (multi-instancia) se aplanan al exportar a GDTF.

En la GUI (**Herramientas -> Conversor de Librerías**) se usa el **explorador de archivos interno** de CueDMX, sin
diálogos del sistema: se navega por carpetas, se eligen archivos o una carpeta completa, el formato de salida y la
carpeta de destino. El mismo panel es el que usa el binario autónomo.

## Licencia y Créditos

CueDMX es software libre, publicado bajo la **GNU Affero General Public License v3.0 (AGPLv3)**. El texto
completo de la licencia se encuentra en el archivo `LICENSE` en la raíz del repositorio, y también puede
consultarse desde **Ayuda -> Acerca de CueDMX...** dentro de la propia aplicación.

Esto significa que cualquier escuela, teatro independiente o sala de ensayo puede usar, estudiar, copiar,
modificar y redistribuir CueDMX libremente, siempre que las versiones derivadas se compartan bajo
los mismos términos de la AGPLv3. No hay costo de licencia ni restricciones de uso comercial o educativo.

La AGPLv3 suma una condición pensada para el servidor web remoto (CueDMX Remote, puerto 8080): si
modificas CueDMX y ofreces esa versión a otras personas a través de la red, debes ponerles a
disposición también su código fuente.

El software se distribuye con la esperanza de que sea útil, pero sin ninguna garantía; ni siquiera la
garantía implícita de comerciabilidad o idoneidad para un fin determinado.

**Autor y Desarrollador Original:** Matías Alejandro Blaiotta
**Licencia:** GNU Affero General Public License v3.0 (AGPLv3)
**Contacto:** contacto@matiasblaiotta.ar
