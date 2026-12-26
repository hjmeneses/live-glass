"""Pruebas del vidrio fundido contra un OBS abierto.

Usa la misma escena de prueba que test_glass.py (no toca las escenas del usuario).

  F1 fusión: dos bloques con un hueco de 20 px. Con distancia 10 el hueco sigue abierto; con 40 se cierra.
  F2 orillas: con el vidrio fundido, las orillas rectas lejos de las esquinas no se mueven (<= 1 px).
  F3 trazos delgados: una línea de 5 px no desaparece ni se adelgaza con la distancia al máximo.
  F4 identidad: con el vidrio en neutro se ve el fondo exacto dentro de la forma fundida, también con la
     fuente movida, escalada y girada.
  F5 colores: con «Fundir colores» cada bloque toma su color y en la unión sale la mezcla.
  F6 apagado: volver a apagar el modo deja la imagen igual que antes de encenderlo.
  F7 en vertical: con la misma figura acostada, el hueco y la línea dan lo mismo que en F1 y F3.
  F8 transparencia: la figura al 40 % da la misma silueta que opaca, y el vidrio sale al 40 %.
  F9 letras: barras de 22 px separadas 14 px, como los trazos de un texto, se unen con distancia 30.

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


def make_bars(path):
    """Cinco barras de 22 x 240 separadas 14 px."""
    im = Image.new("RGBA", (600, 400), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for k in range(5):
        d.rectangle([200 + 36 * k, 60, 221 + 36 * k, 299], fill=(255, 255, 255, 255))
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

        def use(file):
            o.call("SetInputSettings", inputName=SHAPE, inputSettings={"file": file.replace("\\", "/")})

        use(path)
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

        opaque = Image.open(path)
        tall = os.path.join(folder, "bloques-vertical.png")
        opaque.transpose(Image.Transpose.TRANSPOSE).save(tall)
        use(tall)
        near = cover("f7_10", fused_glass=True, fuse_distance=10.0)
        far = cover("f7_40", fused_glass=True, fuse_distance=40.0)
        a, b = near[Y + 300, X + 150], far[Y + 300, X + 150]
        thin = float(far[Y + 100:Y + 500, X + 335:X + 370].sum(1).min())
        report("F7", a < 0.05 and b > 0.95 and thin >= 4.0,
               f"en vertical: hueco {a:.2f} con 10, {b:.2f} con 40; línea de 5 px: {thin:.1f} px (>=4)")

        faint = os.path.join(folder, "bloques-40.png")
        r8, g8, b8, a8 = opaque.split()
        Image.merge("RGBA", (r8, g8, b8, a8.point(lambda v: round(v * 0.4)))).save(faint)
        use(path)
        full = cover("f8_opaca", fused_glass=True, fuse_distance=40.0)
        use(faint)
        part = cover("f8_40", fused_glass=True, fuse_distance=40.0)
        inner = float(np.median(part[full > 0.95]))
        moved = 100.0 * float(((full > 0.5) != (part > 0.2)).sum()) / float((full > 0.5).sum())
        report("F8", abs(inner - 0.4) <= 0.03 and moved <= 1.0,
               f"transparencia: vidrio al {100 * inner:.0f} % (40 ± 3), silueta distinta en {moved:.1f} % (<=1)")

        bars = os.path.join(folder, "barras.png")
        make_bars(bars)
        use(bars)
        c = cover("f9", fused_glass=True, fuse_distance=30.0)
        low = float(min(c[Y + 180, X + 229 + 36 * k] for k in range(4)))
        report("F9", low > 0.95, f"letras: cobertura mínima en los huecos {low:.2f} (>0.95)")

    print(f"\nCapturas en {folder}")
    print("Todo pasa" if ok else "HAY FALLAS")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
