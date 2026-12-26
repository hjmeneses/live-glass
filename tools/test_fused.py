"""Pruebas del vidrio fundido contra un OBS abierto.

Usa la misma escena de prueba que test_glass.py (no toca las escenas del usuario).

  F1 fusión: dos bloques con un hueco de 20 px. Con distancia 10 el hueco sigue abierto; con 40 se cierra.
  F2 orillas: con el vidrio fundido, las orillas rectas lejos de las esquinas no se mueven (<= 1 px).
  F3 trazos delgados: una línea de 5 px no desaparece ni se adelgaza con la distancia al máximo.
  F4 identidad: con el vidrio en neutro se ve el fondo exacto dentro de la forma fundida, también con la
     fuente movida, escalada y girada.
  F5 colores: con «Fundir colores» cada bloque toma su color y en la unión sale la mezcla.
  F6 apagado: volver a apagar el modo deja la imagen igual que antes de encenderlo.

Uso: python tools/test_fused.py [carpeta-de-capturas]
     OBS_CONFIG_DIR=<carpeta obs-studio> para un OBS portátil.
"""
import os, sys, tempfile, time

import numpy as np
from PIL import Image, ImageDraw

from test_glass import DEFAULTS, FLAT, OBS, SCENE, SHAPE, Rig

RED, BLUE = (230, 40, 40, 255), (40, 60, 230, 255)
OFF = {"fused_glass": False, "fuse_color": 0.0}


def make_shape(path, gap=20):
    """Dos bloques de 220 x 240 separados por `gap` y, abajo, una línea de 5 px."""
    im = Image.new("RGBA", (600, 400), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    left = (600 - 440 - gap) // 2
    d.rectangle([left, 30, left + 219, 269], fill=RED)
    d.rectangle([left + 220 + gap, 30, left + 439 + gap, 269], fill=BLUE)
    d.rectangle([60, 350, 539, 354], fill=(255, 255, 255, 255))
    im.save(path)


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="live-glass-fused-")
    os.makedirs(folder, exist_ok=True)
    o = OBS()
    if o.call("GetStreamStatus")["outputActive"] or o.call("GetRecordStatus")["outputActive"]:
        sys.exit("OBS está transmitiendo o grabando: no se corren las pruebas.")
    ok = True

    def report(code, passed, text):
        nonlocal ok
        ok &= bool(passed)
        print(f"[{'PASA' if passed else 'FALLA'}] {code}  {text}")

    with Rig(o, folder) as r:
        path = os.path.join(folder, "bloques.png")
        make_shape(path)
        o.call("SetInputSettings", inputName=SHAPE, inputSettings={"file": path.replace("\\", "/")})
        X, Y = 400, 300
        r.place(x=X, y=Y)
        r.show(False)
        ref = r.grab()
        r.show(True)

        def shot(name, **kw):
            r.glass(**kw)
            r.grab()
            time.sleep(0.2)
            img = r.grab()
            r.save(img, name)
            return img

        # Tinte negro opaco: donde hay vidrio la escena queda en negro y la cobertura se lee directa
        solid = dict(FLAT, tint_amount=1.0, tint_color=0xFF000000, saturation=0.0)

        def cover(name, **kw):
            img = shot(name, **dict(solid, **kw))
            return 1.0 - (img.sum(2) + 1.0) / (ref.sum(2) + 1.0)

        before = shot("f0_normal", **dict(DEFAULTS, **OFF))
        base = cover("f0_forma", **OFF)
        near = cover("f1_10", fused_glass=True, fuse_distance=10.0)
        far = cover("f1_40", fused_glass=True, fuse_distance=40.0)
        cy, cx = Y + 150, X + 300
        report("F1", near[cy, cx] < 0.05 and far[cy, cx] > 0.95,
               f"hueco de 20 px: cobertura {near[cy, cx]:.2f} con 10 (<0.05), {far[cy, cx]:.2f} con 40 (>0.95)")

        # Orillas de arriba, abajo e izquierda, a 100 px de las esquinas: suma de cobertura que las cruza
        cuts = [(slice(Y, Y + 100), X + 170), (slice(Y + 200, Y + 310), X + 170), (Y + 150, slice(X, X + 150))]
        shift = max(abs(float(far[c].sum() - base[c].sum())) for c in cuts)
        report("F2", shift <= 1.0, f"orillas rectas: se mueven {shift:.2f} px (<=1)")

        worst = 9.0
        for dist in (20.0, 60.0, 120.0):
            c = cover(f"f3_{int(dist)}", fused_glass=True, fuse_distance=dist)
            worst = min(worst, float(c[Y + 335:Y + 370, X + 100:X + 500].sum(0).min()))
        report("F3", worst >= 4.0, f"línea de 5 px: ancho mínimo {worst:.1f} px (>=4)")

        err = 0.0
        for k, tr in enumerate(({"x": X, "y": Y}, {"x": 913, "y": 417}, {"x": 700, "y": 200, "sx": 1.6, "sy": 1.3},
                                {"x": 900, "y": 300, "rot": 30.0})):
            r.place(**tr)
            img = shot(f"f4_{k}", **dict(FLAT, tint_color=0xFFFFFFFF, fused_glass=True, fuse_distance=40.0))
            err = max(err, float(np.abs(img - ref).mean(2).max()))
        report("F4", err <= 3.0, f"identidad: peor píxel {err:.2f} (<=3)")
        r.place(x=X, y=Y)

        img = shot("f5", fuse_color=1.0, fuse_distance=60.0)
        a, m, b = img[cy, X + 110], img[cy, cx], img[cy, X + 490]
        mix = (np.array(RED[:3]) + np.array(BLUE[:3])) / 2.0
        e = max(np.abs(a - RED[:3]).max(), np.abs(b - BLUE[:3]).max(), np.abs(m - mix).max())
        report("F5", e <= 12.0, f"colores: rojo {a.astype(int)}, unión {m.astype(int)}, azul {b.astype(int)} (error {e:.0f}, <=12)")

        after = shot("f6", **dict(DEFAULTS, **OFF))
        e = float(np.abs(after - before).max())
        report("F6", e <= 1.0, f"apagado: diferencia máxima {e:.0f} (<=1)")

    print(f"\nCapturas en {folder}")
    print("Todo pasa" if ok else "HAY FALLAS")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
