# Capturas y GIFs para los README

Cada archivo va en esta carpeta con el nombre exacto de la lista. En `README.md` y `README.es.md` hay un comentario `<!-- GIF N -->` donde va cada uno, con la línea `<img>` ya escrita y comentada: cuando tengas el archivo, borrá los `<!--` y `-->` de esa línea en los dos README.

## Antes de grabar

- Interfaz en inglés (Ver > Idioma), así sirve para los dos README.
- Ventana de unos 1280×800. Grabá solo la ventana, sin barra de tareas ni otras apps.
- Tema claro para todos los GIFs salvo que se diga otra cosa. Fondo punteado.
- Movimientos tranquilos: dejá medio segundo quieto al principio y al final de cada acción, para que se entienda qué pasó.
- Cada GIF de 5 a 12 segundos, como mucho 5 MB.

Para convertir un video a GIF:

```bash
ffmpeg -i clip.mp4 -vf "fps=15,scale=800:-1:flags=lanczos,split[a][b];[a]palettegen[p];[b][p]paletteuse" clip.gif
```

(para el hero usá `scale=1000:-1`; si pesa mucho, bajá a `fps=12` o a `scale=700:-1`)

## Lista

### 1. `hero.gif` (arriba de todo, 6 a 10 s)
Lo primero que ve alguien que entra al repo. Tema oscuro. Escribí a mano algo corto de tus apuntes (una fórmula, un título subrayado), que se note el grosor variable por la presión. Terminá con una línea recta con Shift subrayando algo. Nada de menús: solo escribir.

### 2. `brush.gif` (pincel con presión y suavizado, ~10 s)
1. Tocá el pincel (ya activo) para abrir el panel de opciones.
2. Bajá Smoothing a 0 y escribí una palabra rápido.
3. Subí Smoothing a ~60 y escribí la misma palabra al lado: se tiene que ver más prolija.
4. Cerrá el panel tocando el lienzo.

### 3. `fill-shapes.gif` (cubeta y formas, ~10 s)
1. U: dibujá un rectángulo y una elipse (en una de las dos, mantené Shift para que salga cuadrado o círculo).
2. Una flecha apuntando a una de las dos.
3. G: rellená el rectángulo con un color y la elipse con otro.
4. Tocá con la cubeta fuera de las formas: aparece el aviso de que la zona no está cerrada.

### 4. `transform.gif` (selección y transformación, ~10 s)
Partí de algo ya dibujado (dos o tres palabras o un dibujito).
1. L: rodeá una parte con el lazo.
2. Ctrl+T: movela, agrandala desde una esquina y rotala agarrando un poco más afuera de la esquina.
3. Enter para confirmar.
4. Ctrl+Z para mostrar que vuelve a como estaba (opcional).

### 5. `paste.gif` (pegar la consigna, ~10 s)
1. Con un PDF de ejercicios abierto al lado, copiá un ejercicio al portapapeles (captura de una zona con Shift+Imprimir pantalla en Ubuntu).
2. En Tintarella, Ctrl+V: aparece flotando.
3. Achicala desde una esquina, ubicala arriba a la izquierda y confirmá con ✓.
4. Empezá a resolverlo al lado (dos o tres trazos alcanzan).
Si el PDF es de una cátedra, fijate que no tenga datos personales ni nada que no se pueda publicar.

### 6. `color.gif` (selector de color, ~8 s)
1. Tocá el color activo para abrir el selector.
2. Mové el aro de tono y después el cuadrado.
3. Cambiá a Hex y escribí un código.
4. Cerrá, trazá una línea, apretá X para pasar al secundario y trazá otra.
5. I (cuentagotas) sobre la primera línea: el color activo cambia.

### 7. `themes.png` (imagen fija)
Dos capturas de la misma página de apuntes, una en tema claro y otra en oscuro, puestas lado a lado en una sola imagen (por ejemplo con GIMP, o `convert claro.png oscuro.png +append themes.png`).
