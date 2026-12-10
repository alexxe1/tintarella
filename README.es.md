<p align="center">
  <img src="resources/icons/app.svg" width="96" alt="Logo de Tintarella">
</p>

<h1 align="center">Tintarella</h1>

<p align="center">Un cuaderno raster para tableta gráfica: lienzo infinito, capas y presión del lápiz.</p>

<p align="center"><a href="README.md">Read in English</a></p>

<p align="center"><img src="docs/screenshots/hero.gif" width="800" alt="Escribiendo en Tintarella con lápiz"></p>

Estudio con una Wacom en Linux y extrañaba Leonardo, un cuaderno para Windows cuyo flujo de trabajo me gustaba. Nada en Linux me resultaba cómodo con lápiz, así que armé el cuaderno que quería: botones grandes a los que se les acierta sin apuntar, trazos suaves y una hoja que no se termina. Lo uso todos los días para apuntes y ejercicios.

## Qué tiene

### Pincel con presión y suavizado

La presión cambia el grosor del trazo. El suavizado viene activado. Filtra el temblor de la mano pero nunca se atrasa más que unos pocos píxeles detrás del lápiz, así que las letras no se deforman al escribir rápido, y los puntos se unen con curvas en vez de con rectas. Con Shift se traza una línea recta que se ajusta de a 45°. Tocando de nuevo la herramienta activa se abren sus opciones (tamaño, suavizado, sensibilidad a la presión), que se recuerdan entre sesiones.

<img src="docs/screenshots/smoothing.gif" width="700" alt="Opciones del pincel y suavizado">

### Formas, cubeta y colores

Las formas son línea, rectángulo, elipse, flecha y ejes con escala (eligiendo el rango y el paso de cada eje, y si llevan cuadrícula), con borde o rellenas; Shift da cuadrados, círculos y ángulos de 15°. Una forma nueva conserva sus manijas hasta que la confirmás, así podés agrandarla o moverla antes. La cubeta rellena zonas cerradas, con tolerancia ajustable. Si la zona tiene un hueco te avisa en vez de pintar toda la hoja, y el relleno queda debajo de las líneas para que sus bordes sigan suaves.

El selector de color tiene un aro de tono con un cuadrado de saturación/valor, entrada en HSV, RGB o hexadecimal y seis colores rápidos. Hay un color principal y uno secundario (X los alterna), y el cuentagotas escribe en el que esté activo.

<img src="docs/screenshots/colors.gif" width="700" alt="Dibujando formas, rellenándolas y eligiendo colores">

### Selección, transformación, pegar y capas

Se selecciona con un rectángulo, con el lazo o con la varita mágica (un toque selecciona un objeto dibujado entero). Con Shift se suma a la selección y con Alt se resta. Editar > Voltear (y los botones de voltear que aparecen al transformar) espeja la selección en horizontal o vertical. Con algo seleccionado solo se pinta adentro, y Ctrl+T permite mover, escalar o rotar solo esa parte (para rotar se agarra un poco más afuera de una esquina). Las selecciones entran en el historial de deshacer.

Ctrl+V pega una imagen del portapapeles como un objeto flotante que se puede ubicar y achicar antes de confirmarlo. Yo lo uso para copiar el ejercicio de un PDF y resolverlo al lado. La imagen pegada queda en su propia capa; las capas muestran una miniatura y se pueden agregar, borrar, renombrar, ocultar, duplicar, reordenar, bloquear, atenuar con un control de opacidad y unir (con la de abajo, o todas las elegidas).

<img src="docs/screenshots/transform.gif" width="700" alt="Selección con lazo, transformación, pegar una imagen y capas">

### Texto

La herramienta Texto (T) pone cada texto en su propia capa de texto. Tocando un texto de nuevo se cambia lo escrito, la fuente, el tamaño o el color, y arrastrándolo se mueve. Las capas de texto se guardan como texto en el archivo `.tnt`; si pintás encima de una, Tintarella primero pregunta si convertirla en píxeles.

### Y además

- Lienzo infinito con hoja lisa, punteada, cuadriculada o rayada, y zoom del 5% al 3200%
- Modo espejo: el pincel y la goma repiten tus trazos respecto de un eje vertical y/o horizontal que se puede arrastrar, útil para dibujos simétricos
- Cuentagotas con lupa que muestra el color exacto antes de tomarlo
- Tema claro, oscuro o según el sistema
- Actualizador integrado: busca una versión nueva en GitHub (una vez por día, se puede apagar en Acerca de) y se reemplaza sola
- Interfaz en inglés y español
- Formato propio `.tnt` con guardado atómico, ícono propio para los archivos y menú Abrir reciente, y exportación a PNG y PDF

## Atajos

| Tecla | Acción |
| --- | --- |
| Espacio (mantener) | Mover la vista |
| Ctrl + Espacio, arrastrar | Zoom |
| Shift | Línea recta / forma proporcional |
| B, E | Pincel, goma |
| G, U | Cubeta, formas |
| T | Texto |
| I | Cuentagotas (vuelve a la herramienta anterior) |
| M, L, W | Selección rectangular, lazo, varita mágica |
| X | Alternar color principal y secundario |
| Ctrl+T | Transformar la capa o la selección |
| Ctrl+V | Pegar imagen |
| Ctrl+Z, Ctrl+Shift+Z | Deshacer, rehacer |

Ctrl+A selecciona todo lo de la capa, Ctrl+D deselecciona, Enter y Esc confirman o cancelan una imagen flotante, y Ctrl+Shift+E exporta un PNG y Ctrl+Shift+P un PDF (solo la selección, si hay una). El botón derecho del mouse toma un color.

## Compilar

Hace falta un compilador C++20, CMake 3.21 y Qt 6 (Widgets, Svg y Network). En Ubuntu o Debian:

```bash
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev libgl-dev
```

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

La desarrollo y la pruebo en Ubuntu 24.04 con X11 y una Wacom Intuos Draw (CTL-490). Es la única configuración que puedo garantizar. Es Qt común, así que debería compilar en Windows y macOS, pero no lo probé.

Si Ctrl+Espacio no hace zoom, probablemente tu método de entrada (IBus, por ejemplo) usa ese atajo. Se cambia en la configuración del método de entrada.

## Cómo funciona

Cada capa es un mapa disperso de tiles de 256×256 que solo se crean donde dibujás; por eso el lienzo es infinito sin gastar memoria de más. Deshacer guarda copias de los tiles que tocó un trazo y las vuelve a intercambiar. El pincel estampa círculos del tamaño que marca la presión a lo largo del recorrido, el suavizado es un filtro que se mide en distancia y no en tiempo (así el atraso queda acotado a cualquier velocidad), y los puntos suavizados se unen con curvas Catmull-Rom centrípetas. Los archivos se guardan con `QSaveFile`: si algo falla a mitad del guardado, el archivo anterior queda intacto.

## Próximamente

- Mover el contorno de una selección sin sus píxeles
- Render con OpenGL y soporte HiDPI
- Ejecutables para más plataformas (la página de Releases trae paquetes para Linux, Windows y macOS)

Se aceptan reportes de errores y pull requests. Ver [CONTRIBUTING.md](CONTRIBUTING.md).

## Licencia

MIT. Ver [LICENSE](LICENSE).
