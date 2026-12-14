"""Pruebas del desenfoque por pirámide y de las velocidades sin saltos, contra un OBS abierto.

Usa la misma escena de prueba que test_glass.py (no toca las escenas del usuario).

  P1 fidelidad: con el vidrio en neutro y desenfoque R, lo que se ve dentro de la figura se compara
     con un desenfoque gaussiano ideal (sigma = R / sqrt(5), el de la espiral) del fondo. La pirámide
     tiene que quedar al menos tan cerca como la espiral.
  P2 sin escalones: se barre el radio de 6 a 26 px de 1 en 1 (cruza los cambios de nivel en ~10 y
     ~21 px); ningún paso cambia la imagen mucho más que la mediana de los pasos.
  P3 transformaciones: con la figura movida, escalada y girada la pirámide sigue alineada con el fondo
     (misma comparación que P1).
  P4 velocidades: con un degradado que gira, bajar la velocidad a 0 hace brincar la imagen en modo
     clásico y no en modo sin saltos.

Uso: python tools/test_pyramid.py [carpeta-de-capturas]
     OBS_CONFIG_DIR=<carpeta obs-studio> para un OBS portátil.
"""
import math, os, sys, tempfile, time

import numpy as np

from test_glass import FLAT, OBS, Rig, erode


def gaussian(img, sigma):
    """Desenfoque gaussiano separable con orillas repetidas (como el muestreador Clamp)."""
    k = int(math.ceil(3.0 * sigma))
    x = np.arange(-k, k + 1, dtype=np.float32)
    w = np.exp(-x * x / (2.0 * sigma * sigma))
    w /= w.sum()
    out = img
    for axis in (0, 1):
        pad = [(0, 0)] * 3
        pad[axis] = (k, k)
        p = np.pad(out, pad, mode="edge")
        acc = np.zeros_like(out)
        n = out.shape[axis]
        for i, wi in enumerate(w):
            acc += wi * (p[i:i + n] if axis == 0 else p[:, i:i + n])
        out = acc
    return out


def inside_error(rig, mask, ref, radius):
    """Error medio (0-255) dentro de la figura contra el fondo con desenfoque gaussiano ideal."""
    rig.grab()
    time.sleep(0.2)
    img = rig.grab()
    ideal = gaussian(ref, radius / math.sqrt(5.0))
    inner = erode(mask, 3)
    return float(np.abs(img - ideal).mean(axis=2)[inner].mean()), img


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="live-glass-pyr-")
    os.makedirs(folder, exist_ok=True)
    o = OBS()
    if o.call("GetStreamStatus")["outputActive"] or o.call("GetRecordStatus")["outputActive"]:
        sys.exit("OBS está transmitiendo o grabando: no se corren las pruebas.")
    ok = True

    def report(code, passed, text):
        nonlocal ok
        ok &= passed
        print(f"[{'PASA' if passed else 'FALLA'}] {code}  {text}")

    with Rig(o, folder) as r:
        mask = r.mask()
        r.show(False)
        ref = r.grab()
        r.show(True)

        # P1 fidelidad
        worst_gap = -1e9
        for radius in (4.0, 10.0, 20.0, 40.0):
            r.glass(**{**FLAT, "blur_radius": radius, "blur_mode": 0})
            e_spiral, _ = inside_error(r, mask, ref, radius)
            r.glass(**{**FLAT, "blur_radius": radius, "blur_mode": 1})
            e_pyr, img = inside_error(r, mask, ref, radius)
            r.save(img, f"p1_pyr_{int(radius)}")
            worst_gap = max(worst_gap, e_pyr - e_spiral)
            print(f"       R={radius:4.1f}: error contra gaussiana ideal: espiral {e_spiral:.2f}, pirámide {e_pyr:.2f}")
        report("P1", worst_gap <= 0.5, f"la pirámide no se aleja más que la espiral de la gaussiana (peor diferencia {worst_gap:+.2f})")

        # P2 sin escalones
        r.glass(**{**FLAT, "blur_radius": 6.0, "blur_mode": 1})
        prev = None
        steps = []
        inner = erode(mask, 3)
        for radius in np.arange(6.0, 26.5, 1.0):
            r.glass(wait=0.5, blur_radius=float(radius))
            r.grab()
            time.sleep(0.15)
            img = r.grab()
            if prev is not None:
                steps.append(float(np.abs(img - prev).mean(axis=2)[inner].mean()))
            prev = img
        med = float(np.median(steps))
        ratio = max(steps) / max(med, 1e-6)
        print("       pasos: " + " ".join(f"{s:.2f}" for s in steps))
        report("P2", ratio <= 2.5, f"cambio por paso de 1 px: máximo {max(steps):.2f}, mediana {med:.2f} (máximo <= 2.5 × mediana)")

        # P3 transformaciones
        r.glass(**{**FLAT, "blur_radius": 16.0, "blur_mode": 1})
        worst = 0.0
        for k, tr in enumerate(({"x": 913, "y": 517}, {"x": 700, "y": 200, "sx": 1.6, "sy": 1.3},
                                {"x": 900, "y": 300, "rot": 30.0})):
            r.place(**tr)
            m = r.mask()
            r.glass(blur_mode=0)
            e_spiral, _ = inside_error(r, m, ref, 16.0)
            r.glass(blur_mode=1)
            e_pyr, img = inside_error(r, m, ref, 16.0)
            r.save(img, f"p3_{k}")
            worst = max(worst, e_pyr - e_spiral)
            print(f"       {tr}: espiral {e_spiral:.2f}, pirámide {e_pyr:.2f}")
        report("P3", worst <= 0.5, f"alineada con transformaciones (peor diferencia contra la espiral {worst:+.2f})")
        r.place(x=400, y=300)

        # P4 velocidades: degradado lineal muy visible que gira 10°/s; luego velocidad 0
        jumps = {}
        for smooth in (False, True):
            r.glass(wait=1.0, **{**FLAT, "blur_mode": 0, "tint_amount": 0.8, "tint_gradient": 1,
                               "tint_color": 0xFF0000FF, "tint_color2": 0xFFFF0000, "tint_speed": 10.0,
                               "anim_smooth": smooth})
            r.grab()
            before = r.grab()
            r.glass(tint_speed=0.0, wait=0.3)
            r.grab()
            after = r.grab()
            jumps[smooth] = float(np.abs(after - before).mean(axis=2)[erode(mask, 3)].mean())
        print(f"       cambio al poner la velocidad en 0: clásica {jumps[False]:.2f}, sin saltos {jumps[True]:.2f}")
        report("P4", jumps[True] < 2.0 and jumps[False] > 4.0 * max(jumps[True], 0.5),
               "la animación sigue desde donde va al cambiar la velocidad")

    print(f"\nCapturas en {folder}")
    print("Todo pasa" if ok else "HAY FALLAS")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
