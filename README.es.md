# CueDMX

[English](README.md) · **Español**

CueDMX es una consola de iluminación escénica en tiempo real, de código abierto y escrita en C++20, pensada para el
teatro independiente y la educación técnica. Un motor determinista a 40 Hz maneja hasta 256 universos DMX por
Art-Net y sACN, más uno por USB.

## Por qué CueDMX

Las salas chicas, los espacios de ensayo y las escuelas técnicas necesitan una consola que funcione en las
computadoras que ya tienen, que no cueste dinero y que se pueda estudiar y modificar. CueDMX ofrece dos formas de
trabajar sobre el mismo motor:

- **Modo Simple**: vista táctil y guiada para estudiantes y operadores ocasionales (faders de grupos, escenas
  rápidas, GO / PAUSA / ATRÁS).
- **Modo Pro**: consola acoplable con línea de comandos, familias de atributos, ejecutores y hoja de tracking.

## Funciones

- **Salida**: Art-Net 4 y sACN (E1.31) hasta 256 universos; USB DMX (Enttec DMX USB Pro, Open DMX / FTDI) para un
  universo.
- **Cues**: tracking con *Cue Only*, tiempos individuales de fade y espera, disparo GO / Follow / Time, Move In Black,
  comandos y notas por cue.
- **Programación**: línea de comandos, presets, grupos, macros, páginas de ejecutores y plano 2D del escenario.
- **Motor de efectos**: phasers sobre dimmer, posición y RGB con Speed Masters en BPM.
- **Luminarias**: importación GDTF, editor propio, aparatos multicelda y conversor de librerías (CueDMX, GDTF,
  XML de grandMA2, QLC+, Freestyler).
- **CueDMX Remote**: interfaz web táctil para teléfonos y tablets, servida por la aplicación en el puerto 8080, con
  descubrimiento en la red local.
- **Superficies de control**: MIDI USB con modo aprendizaje y feedback (Windows y Linux).
- **Libreto**: ventana de guion y notas vinculada a los cues de luces.

## Descargas

Los instaladores y las versiones portables están en [Releases](https://github.com/mablaiotta/cuedmx/releases).

| Sistema | Instalador | Portable |
| --- | --- | --- |
| Linux (x86_64) | `.deb` | `.tar.gz` |
| Windows | `_setup.exe` | `.zip` |
| macOS (Universal, firma ad-hoc) | `.dmg` | `.zip` |

## Inicio rápido

```sh
cuedmx-gui                    # consola de escritorio
cuedmx-gui --simple           # forzar Modo Simple
cuedmx-engine                 # motor headless con línea de comandos
```

El paquete `.deb` instala la consola de escritorio como `cuedmx`; el portable de Linux la inicia con `./cuedmx.sh`.

Con el programa en marcha, abrí `http://<ip-del-equipo>:8080` desde un dispositivo de la misma red para usar CueDMX
Remote. La guía completa es el [manual de usuario](docs/MANUAL_DE_USUARIO.md), también disponible desde el menú
Ayuda.

## Compilación

Requisitos: CMake 3.25 o superior, un compilador C++20 (GCC 11+, Clang 14+ o MSVC 2022) y, para la interfaz, OpenGL.
Se usa el GLFW del sistema si está instalado; si no, CMake descarga GLFW 3.4. Dear ImGui (docking) se descarga
siempre con CMake.

En Debian / Ubuntu (`libasound2-dev` es opcional y habilita MIDI):

```sh
sudo apt install build-essential cmake libgl1-mesa-dev libglfw3-dev libasound2-dev
```

```sh
cmake -B build
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
```

Opciones de CMake: `-DCUEDMX_BUILD_GUI=OFF` compila solo el motor headless; `-DCUEDMX_BUILD_TESTS=OFF` omite las
pruebas. Los binarios quedan en `build/`.

## Arquitectura y pruebas

| Parte | Target | Rol |
| --- | --- | --- |
| Motor | `cuedmx_core`, `cuedmx-engine` | Patch, programador, cuelists, tracking y salida DMX en un hilo a 40 Hz (25 ms). |
| Escritorio | `cuedmx-gui` | Dear ImGui + GLFW + OpenGL 3. |
| CueDMX Remote | `src/net/remote/` | HTML, CSS y JavaScript embebidos en el binario; funciona sin internet. |
| Conversor | `cuedmx-converter` | Conversor de librerías de luminarias por línea de comandos. |

El núcleo no depende de la interfaz y solo usa la biblioteca estándar de C++, sockets nativos y APIs del sistema.

El repositorio tiene 21 suites de pruebas. Incluyen una de estrés que parchea los 256 universos y mide tiempo de
ciclo, asignaciones y overruns, y una simulación de una función de 90 minutos. Esas dos quedan fuera del workflow de
publicación en CI; se ejecutan localmente con `ctest`. Con `CUEDMX_STRICT_BUDGET=1`, exceder el presupuesto de tiempo
real es un fallo.

## Seguridad

**CueDMX Remote no tiene contraseña ni cifrado.** Cualquiera que llegue al puerto 8080 puede controlar las luces.
Usalo solo en redes de confianza y aisladas, y nunca lo expongas a internet. `cuedmx-gui --no-web` lo desactiva.

## Estado del proyecto y contribuciones

Versión actual: 1.0.0. Áreas donde se agradece ayuda:

- Traducción al inglés de la interfaz y el manual.
- Soporte MIDI en macOS.
- Autenticación opcional para CueDMX Remote.

Los reportes de errores y pull requests se reciben por GitHub. Mantené el núcleo independiente de la interfaz, sumá o
actualizá pruebas con cada cambio de comportamiento y evitá dependencias nuevas salvo necesidad clara. Contacto:
<contacto@matiasblaiotta.ar>.

## Licencia

CueDMX es software libre bajo la [GNU Affero General Public License v3.0 o posterior](LICENSE). Los componentes de
terceros figuran en [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

**Sección 13 (interacción remota por red).** CueDMX Remote permite que otras personas usen el programa a través de la
red. Si modificás CueDMX y ofrecés esa versión de esta forma, tenés que ofrecerles su código fuente. La interfaz web
lo hace con un enlace en el pie de página; en una versión modificada, apuntá ese enlace (en
`src/net/remote/remote.html`) a tu propio código.

CueDMX no está afiliado ni respaldado por MA Lighting (grandMA2, grandMA3), el proyecto QLC+ ni Freestyler. Esos
nombres se usan solo para describir la compatibilidad de formatos.

Copyright © 2026 Matías Alejandro Blaiotta.
