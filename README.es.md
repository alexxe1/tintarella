# Tintarella

*Read in English: [README.md](README.md)*

Tintarella es un cuaderno raster para tomar apuntes y resolver ejercicios con tableta gráfica. Tiene lienzo infinito, capas y presión del lápiz, y la interfaz está pensada para usar con lápiz: todos los botones son lo bastante grandes como para acertarles sin apuntar.

La hice porque estudio con una Wacom en Linux y extrañaba Leonardo, un cuaderno para Windows cuyo flujo de trabajo me gustaba. Nada en Linux me resultaba cómodo con lápiz, así que armé el que quería. Es un proyecto joven y lo uso todos los días, así que puede tener aristas sin pulir.

<!-- Capturas: poné las imágenes en docs/screenshots/ y descomentá.
![Ventana principal](docs/screenshots/main.png)
![Opciones de herramienta](docs/screenshots/options.png)
![Tema oscuro](docs/screenshots/dark.png)
-->

## Qué tiene

**Lienzo.** No tiene bordes. Se puede mover y hacer zoom del 5% al 3200%, y elegir fondo liso, punteado, cuadriculado o rayado. Solo gastan memoria las zonas donde dibujaste.

**Pincel y goma.** La presión cambia el grosor del trazo. El suavizado viene activado: el pincel sigue al lápiz con un pequeño retraso, y las líneas salen más limpias al escribir rápido. Con Shift se traza una línea recta que se ajusta de a 15°. El tamaño y el suavizado están en el panel de opciones, que se abre al tocar de nuevo la herramienta activa.

**Cubeta de relleno.** Rellena la zona cerrada que está bajo el lápiz, con tolerancia ajustable. Si la zona tiene un hueco, te avisa en vez de pintar toda la hoja. El relleno queda debajo de los trazos, así que los bordes de las líneas siguen suaves.

**Formas.** Línea, rectángulo, elipse y flecha, con borde o rellenas. Shift da cuadrados y círculos, y ángulos de 15° en líneas y flechas.

**Capas.** Agregar, borrar, renombrar, mostrar u ocultar. Agregar y borrar capas se puede deshacer.

**Selección.** Rectángulo y lazo. Con algo seleccionado, el pincel, la goma y el relleno solo actúan adentro. Se puede copiar, cortar, borrar o transformar solo lo seleccionado. Ctrl+A selecciona todo lo de la capa actual. Las selecciones entran en el historial de deshacer.

**Transformación libre.** Al pegar una imagen o apretar Ctrl+T sobre una capa se puede mover, escalar desde las esquinas o rotar tocando un poco más afuera de una esquina (con Shift gira de a 15°). Queda editable hasta que confirmás con Enter, con el botón ✓ o tocando afuera.

**Pegar.** Ctrl+V pega una imagen del portapapeles, útil para copiar la consigna de un PDF al lado de tu trabajo.

**Selector de color.** Un aro de tono con un cuadrado de saturación/valor, entrada en HSV, RGB o hexadecimal, y seis colores rápidos. Hay un color principal y uno secundario (X los alterna), y el cuentagotas escribe en el que esté activo.

**Temas e idiomas.** Claro, oscuro o según el sistema. Inglés y español.

**Preferencias.** El tamaño del pincel, el suavizado, el tamaño de la goma, la tolerancia del relleno, las opciones de formas y el fondo se recuerdan entre sesiones. Cada panel de opciones tiene un botón "Restablecer valores".

## Atajos

| Tecla | Acción |
| --- | --- |
| Espacio (mantener) | Mover la vista |
| Ctrl + Espacio, arrastrar | Zoom |
| Shift | Línea recta / forma proporcional |
| B / E | Pincel / goma |
| G / U | Cubeta / formas |
| I | Cuentagotas (vuelve a la herramienta anterior) |
| H | Mano |
| M / L | Selección rectangular / lazo |
| X | Alternar color principal y secundario |
| Ctrl+Z, Ctrl+Shift+Z | Deshacer, rehacer |
| Ctrl+A, Ctrl+D | Seleccionar todo, deseleccionar (Esc también deselecciona) |
| Ctrl+C, Ctrl+X, Ctrl+V | Copiar, cortar, pegar |
| Supr | Borrar la selección |
| Ctrl+T | Transformar la capa o la selección |
| Enter, Esc | Confirmar, cancelar una imagen flotante |
| Ctrl+S, Ctrl+O, Ctrl+N | Guardar, abrir, nuevo |
| Ctrl+Shift+E | Exportar PNG |
| Ctrl+0 | Zoom al 100% |

El botón derecho del mouse (o un botón lateral del lápiz configurado como tal) toma un color del lienzo.

## Archivos

Los documentos se guardan como `.tnt`, un formato propio: las capas se guardan como tiles PNG. El guardado es atómico, así que si algo falla mientras se guarda no se corrompe el archivo. Para compartir un dibujo, usá Archivo > Exportar PNG.

## Compilar

Hace falta un compilador C++20, CMake 3.21 y Qt 6 (Widgets y Svg). En Ubuntu o Debian:

```bash
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev libgl-dev
```

Después:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
./build/tintarella
```

Para instalarla en tu usuario, con ícono y entrada en el menú de aplicaciones:

```bash
cmake --install build --prefix ~/.local
```

## Notas sobre la tableta

La desarrollo y la pruebo en Ubuntu 24.04 con X11 y una Wacom Intuos Draw (CTL-490). Es la única configuración que puedo garantizar. Debería compilar en Windows y macOS porque es Qt común, pero no lo probé.

Si Ctrl+Espacio no hace zoom, probablemente tu método de entrada (IBus, por ejemplo) usa ese atajo. Se cambia en la configuración del método de entrada.

## Qué falta

Sumar o restar a una selección con Shift y Alt, mover solo el contorno de una selección, exportar a PDF, render con OpenGL y soporte HiDPI. Se aceptan aportes y reportes de errores.

## Agregar un idioma

Los textos de la interfaz están en inglés en el código y se traducen con `resources/i18n/es.json`, donde cada clave es el texto en inglés. Copiá ese archivo, traducí los valores y agregá una entrada al menú Ver > Idioma en `src/MainWindow.cpp`.
