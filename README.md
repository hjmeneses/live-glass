# Live Glass

*A glass filter for OBS Studio that goes straight on a source and refracts whatever is underneath it.*

Filtro para **OBS Studio** que convierte una fuente en vidrio: la forma de la fuente (texto, PNG con transparencia, figuras…) refracta, desenfoca y tiñe la escena que tiene debajo. Se pone directo en la fuente, sin escenas aparte: si mueves, escalas, rotas o recortas la fuente, el vidrio la sigue.

*[English below](#english)*

![Título «Live Glass» con el filtro: refracta y difumina el fondo y el texto que tiene detrás](images/live-glass.png)

## Descarga e instalación

Descarga el último [release](https://github.com/hjmeneses/live-glass/releases/latest) (compilado para OBS 33):

- **Windows:** con OBS cerrado, descomprime el `.zip` en `C:\ProgramData\obs-studio\plugins`.
- **Ubuntu:** `sudo apt install ./live-glass-<versión>-x86_64-linux-gnu.deb`.
- **macOS:** instala el `.pkg` (compilado para macOS pero sin probar).

En la fuente: **Filtros → + → Vidrio vivo** (en inglés, **Live Glass**).

## Cómo funciona

Un filtro de OBS solo ve los píxeles de su propia fuente, así que el vidrio no puede leer lo que hay debajo. Este filtro lo resuelve dibujando él mismo la escena donde está la fuente, en una textura aparte y sin la fuente (si no, se vería a sí misma). Con la posición, escala, rotación y recorte de la fuente en esa escena sabe qué parte del fondo cae bajo cada píxel, y ahí aplica el vidrio de [Schnusky Liquid Glass](https://github.com/hjmeneses/schnusky-liquid-glass) (`liquid-glass-forma.shader`): bisel con refracción, desenfoque, dispersión de color, tinte y brillo de borde.

- **Escena que refracta:** en automático usa la escena al aire si la fuente está en ella; si no, la primera escena que la tenga. También puedes elegirla.
- **Qué se ve a través:** toda la escena menos la propia fuente, incluidas las capas que estén encima de ella.
- **Costo:** dibuja la escena una vez más por cada fuente con el filtro.
- **Grupos:** el filtro toma en cuenta el grupo cuando la fuente está dentro de uno y refracta la escena de afuera, no solo el grupo. Si la fuente está en una escena anidada, el vidrio refracta esa escena anidada, no la de afuera.

## Propiedades

Las distancias van en píxeles de la escena, así el vidrio se ve igual aunque escales la fuente.

| Propiedad | Qué hace |
|---|---|
| Escena que refracta | Automática o una escena elegida |
| Desenfoque | Radio del desenfoque del fondo |
| Ancho del bisel / Perfil del bisel | Qué tan ancha es la orilla que refracta; 0 = perfil suave, 1 = convexo tipo iOS, 2 = canto squircle con ley de Snell (técnica de [kube.io](https://kube.io/blog/liquid-glass-css-svg)) |
| Refracción | Cuánto se desvía el fondo en el bisel (negativo = lupa) |
| Magnificación del interior | Zoom del interior hacia el centro de la fuente |
| Dispersión de color | Separa rojo, verde y azul en el bisel |
| Saturación | Saturación del fondo a través del vidrio |
| Tinte | Liso, degradado lineal o degradado radial |
| Color del tinte / Segundo color del tinte | El tinte liso usa el primero; los degradados van del primero al segundo (el radial, del centro a las esquinas) |
| Ángulo del degradado / Giro del degradado | Dirección del degradado lineal (0° = de izquierda a derecha, 90° = de arriba abajo) y cuántos grados por segundo gira |
| Centro del degradado (horizontal / vertical) / Tamaño del degradado | Desde dónde arranca y cuánto mide, en % de la caja de la fuente: con 50 / 50 / 100 el lineal va de borde a borde; con centro horizontal 20 y tamaño 40 va del 0 % al 40 % del ancho. El centro puede quedar fuera de la fuente (-50 a 150) |
| Cantidad de tinte / Tinte en el bisel | Cuánto tiñe el vidrio; el último lo desvanece hacia la orilla |
| Brillo de borde / Ángulo de la luz / Giro de la luz / Luz del lado opuesto | Reflejo en la orilla |
| Filo de luz | Línea nítida en el canto con un brillo suave hacia dentro, como el vidrio de macOS 26; más fuerte en los cantos de frente a la luz y en el opuesto. Se ve mejor con **Bisel suave** |
| Adaptar al fondo | Oscurece el vidrio sobre fondos claros y lo aclara sobre oscuros, según el brillo de la escena alrededor, para que lo que va encima se lea |
| Grano de escarcha | Vidrio esmerilado |
| Ondulación líquida / Velocidad | Deformación animada |
| Bisel suave | Sin facetas en formas curvas, a cambio de más lecturas |
| Vidrio fundido | Funde las partes cercanas de la fuente, como gotas que se juntan. Usa su propio bisel, así que esconde **Bisel suave** |
| Distancia de fusión | El hueco más grande que se cierra entre dos orillas rectas, en cualquier dirección; entre curvas hace falta un poco más |
| Fundir colores | El vidrio toma los colores de la propia fuente, y donde dos partes se unen se mezclan |
| Sombra / Tamaño de la sombra | Sombra suave debajo del vidrio. Para dibujarla la fuente crece 1.3 × el tamaño por cada lado: alineada al centro no se mueve; arriba a la izquierda se corre ese margen |
| Contenido encima | Pone los colores de la propia fuente sobre el vidrio en modo trama (el negro no aporta, lo claro queda encima). Con el filtro Notch de [Schnusky Notch](https://github.com/hjmeneses/schnusky-notch) antes de este, la isla es vidrio con su contenido; con **Adaptar al fondo** el texto blanco se lee también sobre fondos claros |

## Vidrio fundido

![Dos círculos y un rectángulo de colores unidos en una sola pieza de vidrio](images/vidrio-fundido.png)

Con **Vidrio fundido**, las partes cercanas de la fuente se unen con un cuello en vez de quedar como piezas sueltas. Para fundir varias fuentes, mételas en un grupo y pon el filtro en el grupo.

- Los huecos chicos se cierran (el de una «e», por ejemplo) y las esquinas se redondean: sube la distancia poco a poco.
- Los trazos muy delgados conservan su forma y casi no se funden. Luce más con letras gruesas y figuras.
- Con una distancia mucho mayor que las propias partes, estas se vuelven a separar: en un texto, empieza con el tamaño del hueco entre las letras.
- Las fuentes semitransparentes se funden igual que las opacas y el vidrio conserva su opacidad.
- La forma se arma una vez por cuadro en varias pasadas de GPU; **Medir costo en GPU** anota cuánto tarda.

La idea de sacar el contorno y el bisel de la silueta difuminada es de [Plasma UI](https://github.com/CruxGarden/plasma-ui) (MIT, Crux Garden).

## Compilar

Con la [plantilla oficial de plugins de OBS](https://github.com/obsproject/obs-plugintemplate): `cmake --preset windows-x64` y `cmake --build build_x64 --config RelWithDebInfo`. El código está en `src/` y el shader en `data/effects/live-glass.effect`.

`tools/test_glass.py` prueba el filtro contra un OBS abierto (obs-websocket 5): arma su propia escena de prueba y comprueba que con el vidrio en neutro se vea el fondo exacto, también con la fuente movida, escalada, rotada y recortada. `tools/test_pyramid.py` compara los dos tipos de desenfoque contra una gaussiana ideal, revisa que el radio cambie sin escalones y que "Velocidades sin saltos" no brinque al mover una velocidad. `tools/test_fused.py` revisa el vidrio fundido: que cierre los huecos en los dos sentidos, no mueva las orillas rectas, no borre trazos delgados y respete la transparencia. Con `OBS_CONFIG_DIR` apuntan a la carpeta obs-studio de otro OBS (por ejemplo uno portátil).

## macOS y Linux

El plugin se compila en CI para macOS y Ubuntu con cada cambio. Además, su efecto de GPU (`data/effects/live-glass.effect`) se revisó sin abrir OBS con la misma traducción a GLSL que hace OBS en macOS y Linux, compilando el resultado con glslang (el compilador de referencia de OpenGL), y con el compilador de Direct3D: compila en los dos. También se probó en OBS 33 real. El efecto carga sin errores en OpenGL y en Direct3D en Windows, y en OpenGL con Mesa en Ubuntu 26.04 (WSL). En ese Ubuntu el plugin se instaló con el `.deb` de la release, OBS lo cargó y en las capturas refracta y desenfoca lo que tiene detrás. Falta probarlo en una Mac; si algo se ve distinto ahí, abre un issue.

En Linux, el `.deb` instala en `/usr`, donde busca plugins el OBS del PPA de Ubuntu (`ppa:obsproject/obs-studio`). El `.deb` de OBS que se publica en GitHub instala en `/usr/local` y no busca en `/usr`. Con ese OBS, enlaza `/usr/lib/x86_64-linux-gnu/obs-modules/plugins/live-glass.so` en `/usr/local/lib/x86_64-linux-gnu/obs-modules/plugins/` y `/usr/share/obs/obs-modules/plugins/live-glass` en `/usr/local/share/obs/obs-modules/plugins/`.

> **Nota:** hasta la versión 0.4.0, el `.deb` usa la carpeta anterior de OBS: en esas rutas, cambia `obs-modules/plugins` por `obs-plugins`. Las versiones siguientes usan la carpeta nueva y piden OBS 33 o más nuevo.

## Transparencia y uso de IA

Siguiendo las [directrices de recursos de OBS](https://obsproject.com/forum/resources/) y la [política de IA de OBS Studio](https://github.com/obsproject/obs-studio/blob/master/CONTRIBUTING.md#aimachine-learning-policy):

- **Asistencia de IA:** Este plugin se desarrolló con apoyo de asistentes de programación de IA para la implementación en C y del shader, las pruebas, el CI multiplataforma y la documentación, bajo dirección, revisión y pruebas del autor.
- **Verificación y pruebas:** Incluye pruebas automáticas contra OBS (`tools/test_glass.py`), compilación en CI para Windows, macOS y Ubuntu, y pruebas en vivo en OBS Studio 33 (paquete de macOS compilado pero sin probar en hardware).

---

## English

A filter for **OBS Studio** that turns a source into glass: the shape of the source (text, PNG with transparency, shapes…) refracts, blurs and tints the scene underneath it. It goes straight on the source, with no separate scenes: if you move, scale, rotate or crop the source, the glass follows it.

![A "Live Glass" title with the filter: it refracts and blurs the background and the text behind it](images/live-glass.png)

### Download and install

Download the latest [release](https://github.com/hjmeneses/live-glass/releases/latest) (built for OBS 33):

- **Windows:** with OBS closed, unzip the `.zip` into `C:\ProgramData\obs-studio\plugins`.
- **Ubuntu:** `sudo apt install ./live-glass-<version>-x86_64-linux-gnu.deb`.
- **macOS:** install the `.pkg` (built for macOS but untested).

On the source: **Filters → + → Live Glass** (in Spanish, **Vidrio vivo**).

### How it works

An OBS filter only sees the pixels of its own source, so glass cannot read what is underneath it. This filter solves that by drawing the scene the source is in by itself, into a separate texture and without the source (otherwise it would see itself). From the source's position, scale, rotation and crop in that scene it knows which part of the background falls under each pixel, and there it applies the glass from [Schnusky Liquid Glass](https://github.com/hjmeneses/schnusky-liquid-glass) (`liquid-glass-shape.shader`): refracting bezel, blur, colour dispersion, tint and edge highlight.

- **Scene to refract:** on automatic it uses the scene on air if the source is in it; otherwise, the first scene that has it. You can also pick one.
- **What shows through:** the whole scene except the source itself, including the layers above it.
- **Cost:** it draws the scene once more for each source with the filter.
- **Groups:** the filter accounts for the group when the source is inside one and refracts the scene outside, not just the group. If the source is in a nested scene, the glass refracts that nested scene, not the outer one.

### Properties

Distances are in scene pixels, so the glass looks the same even if you scale the source.

| Property | What it does |
|---|---|
| Scene to refract | Automatic or a chosen scene |
| Blur | Radius of the background blur |
| Bezel width / Bezel profile | How wide the refracting edge is; 0 = soft profile, 1 = iOS-like convex, 2 = squircle edge with Snell's law (technique from [kube.io](https://kube.io/blog/liquid-glass-css-svg)) |
| Refraction | How much the background bends at the bezel (negative = magnifier) |
| Interior magnification | Zoom of the inside toward the centre of the source |
| Color dispersion | Splits red, green and blue at the bezel |
| Saturation | Saturation of the background through the glass |
| Tint | Solid, linear gradient or radial gradient |
| Tint color / Second tint color | Solid tint uses the first; gradients go from the first to the second (radial: from the center to the corners) |
| Gradient angle / Gradient spin | Direction of the linear gradient (0° = left to right, 90° = top to bottom) and how many degrees per second it turns |
| Gradient center (horizontal / vertical) / Gradient size | Where it starts and how big it is, in % of the source's box: with 50 / 50 / 100 the linear one runs edge to edge; with horizontal center 20 and size 40 it goes from 0 % to 40 % of the width. The center can sit outside the source (-50 to 150) |
| Tint amount / Tint on the bezel | How much the glass is tinted; the last one fades it toward the edge |
| Edge highlight / Light angle / Light rotation / Light on the opposite side | Reflection on the edge |
| Light rim | Sharp line on the edge with a soft glow inward, like macOS 26 glass; stronger on the edges facing the light and on the opposite one. Looks best with **Smooth bevel** |
| Adapt to background | Darkens the glass over light backgrounds and lightens it over dark ones, from the brightness of the scene around it, so what sits on top stays readable |
| Frost grain | Frosted glass |
| Liquid wave / Wave speed | Animated distortion |
| Smooth bevel | No facets on curved shapes, at the cost of more reads |
| Fused glass | Melts nearby parts of the source together, like drops joining. It has its own bezel, so it hides **Smooth bevel** |
| Fusing distance | The widest gap that closes between two straight edges, in any direction; curved ones need a little more |
| Blend colors | The glass takes the source's own colors, and where two parts join they mix |
| Shadow / Shadow size | Soft shadow under the glass. To draw it the source grows 1.3 × the size on each side: centered it stays put; aligned top-left it moves by that margin |
| Content on top | Puts the source's own colors over the glass in screen mode (black adds nothing, light colors stay on top). With the Notch filter from [Schnusky Notch](https://github.com/hjmeneses/schnusky-notch) before this one, the island is glass with its content; with **Adapt to background** white text stays readable over light backgrounds too |

### Fused glass

![Two circles and a rectangle in different colors joined into a single piece of glass](images/vidrio-fundido.png)

With **Fused glass**, nearby parts of the source join through a neck instead of staying separate. To fuse several sources, put them in a group and add the filter to the group.

- Small holes close up (the one in an "e", for example) and corners get rounder: raise the distance little by little.
- Very thin strokes keep their shape and barely fuse. It looks best with heavy letters and solid shapes.
- With a distance much larger than the parts themselves, they come apart again: for text, start with the size of the gap between letters.
- Semi-transparent sources fuse just like opaque ones, and the glass keeps their opacity.
- The shape is built once per frame in several GPU passes; **Measure GPU cost** logs how long that takes.

The idea of taking the outline and the bezel from the blurred silhouette comes from [Plasma UI](https://github.com/CruxGarden/plasma-ui) (MIT, Crux Garden).

### Build

With the official [OBS plugin template](https://github.com/obsproject/obs-plugintemplate): `cmake --preset windows-x64` and `cmake --build build_x64 --config RelWithDebInfo`. The code is in `src/` and the shader in `data/effects/live-glass.effect`.

`tools/test_glass.py` tests the filter against a running OBS (obs-websocket 5): it builds its own test scene and checks that with the glass set to neutral the exact background shows, also with the source moved, scaled, rotated and cropped. `tools/test_pyramid.py` compares both blur types against an ideal Gaussian, checks that the radius changes without steps and that "Speeds without jumps" does not jump when a speed moves. `tools/test_fused.py` checks the fused glass: that it closes gaps in both directions, keeps straight edges in place, does not erase thin strokes and respects transparency. `OBS_CONFIG_DIR` points them at another OBS's obs-studio folder (a portable one, for example).

### macOS and Linux

The plugin is built in CI for macOS and Ubuntu on every change. Its GPU effect (`data/effects/live-glass.effect`) was also checked without opening OBS, using the same GLSL translation OBS performs on macOS and Linux and compiling the result with glslang (the OpenGL reference compiler), as well as with the Direct3D compiler: it compiles on both. It was also tried in real OBS 33. The effect loads without errors on OpenGL and Direct3D on Windows, and on OpenGL with Mesa on Ubuntu 26.04 (WSL). On that Ubuntu the plugin was installed from the release `.deb`, OBS loaded it, and in the captures it refracts and blurs what is behind it. It still needs a try on a Mac; if something looks different there, please open an issue.

On Linux, the `.deb` installs to `/usr`, where the OBS from the Ubuntu PPA (`ppa:obsproject/obs-studio`) looks for plugins. The OBS `.deb` published on GitHub installs to `/usr/local` and does not look in `/usr`. With that OBS, link `/usr/lib/x86_64-linux-gnu/obs-modules/plugins/live-glass.so` into `/usr/local/lib/x86_64-linux-gnu/obs-modules/plugins/` and `/usr/share/obs/obs-modules/plugins/live-glass` into `/usr/local/share/obs/obs-modules/plugins/`.

> **Note:** up to version 0.4.0, the `.deb` uses the previous OBS folder: in those paths, replace `obs-modules/plugins` with `obs-plugins`. Later versions use the new folder and require OBS 33 or newer.

### Development Transparency & AI Disclosure

In compliance with the [OBS Project Resource Guidelines](https://obsproject.com/forum/resources/) and the [OBS AI/Machine Learning Policy](https://github.com/obsproject/obs-studio/blob/master/CONTRIBUTING.md#aimachine-learning-policy):

- **AI Assistance:** This plugin was developed with the assistance of AI coding tools for the C and shader implementation, tests, cross-platform CI, and documentation, under the author's direction, review, and testing.
- **Verification & Testing:** Includes automated tests against OBS (`tools/test_glass.py`), CI builds for Windows, macOS and Ubuntu, and live testing in OBS Studio 33 (macOS package built but not tested on hardware).

## License

GPL-2.0, like OBS Studio.
