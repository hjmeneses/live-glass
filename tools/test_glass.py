"""Pruebas de Live Glass contra un OBS abierto (obs-websocket 5).

Arma una escena de prueba propia (no toca las escenas del usuario ni la que está al aire):
un fondo de colores y encima una figura con transparencia que lleva el filtro. Compara capturas
de la escena con el vidrio contra la escena sin la figura.

  AC1 identidad: con refracción, desenfoque, tinte y brillo en 0, dentro de la figura se ve el
      fondo exacto (diferencia media <= 1/255) y fuera de la figura nada cambia.
  AC2 vidrio por defecto: dentro de la figura el fondo cambia (diferencia media >= 4) y fuera no.
  AC3 transformaciones: la identidad se mantiene con la figura movida, escalada y rotada.
  AC4 recorte: la identidad se mantiene con la figura recortada.
  AC5 dos vidrios: dos figuras con el filtro en la misma escena; ninguna desaparece.
  AC6 ciclo: el fondo lleva un filtro (liquid-glass-forma) que usa la figura con vidrio como
      forma; el vidrio sigue viéndose.
  AC7 fuente que se dibuja sola (fuente de color): con el vidrio en neutro se ve el fondo, no el
      color de la fuente.

Uso: python tools/test_glass.py [carpeta-de-capturas]
"""
import base64, hashlib, io, json, math, os, sys, tempfile, time, uuid

import numpy as np
import websocket
from PIL import Image, ImageDraw

SCENE = "TEST Live Glass"
BG = "TEST LG fondo"
SHAPE = "TEST LG figura"
SHAPE2 = "TEST LG figura 2"
FILTER = "Vidrio"
CYCLE = "TEST LG ciclo"
COLOR = "TEST LG color"
# Shader de obs-liquid-glass que usa otra fuente como forma (para AC6); variable LIQUID_GLASS_FORMA
FORMA = os.environ.get("LIQUID_GLASS_FORMA",
                       os.path.join(os.path.expanduser("~"), "obs-liquid-glass", "liquid-glass-forma.shader"))
W, H = 1920, 1080

FLAT = {"blur_radius": 0.0, "refraction": 0.0, "tint_amount": 0.0, "highlight": 0.0, "saturation": 1.0,
        "dispersion": 0.0, "magnification": 1.0, "liquid_wave": 0.0, "frost_amount": 0.0}
DEFAULTS = {"blur_radius": 10.0, "refraction": 45.0, "tint_amount": 0.12, "highlight": 0.8, "saturation": 1.3,
            "dispersion": 0.25, "magnification": 1.0, "liquid_wave": 0.0, "frost_amount": 0.0}


class OBS:
    def __init__(self):
        # OBS_CONFIG_DIR apunta a otra carpeta obs-studio (por ejemplo la de un OBS portátil)
        conf_dir = os.environ.get("OBS_CONFIG_DIR") or os.path.join(os.environ["APPDATA"], "obs-studio")
        cfg = json.load(open(os.path.join(conf_dir, "plugin_config", "obs-websocket", "config.json"),
                             encoding="utf-8"))
        self.ws = websocket.create_connection(f"ws://127.0.0.1:{cfg['server_port']}", timeout=60)
        hello = json.loads(self.ws.recv())["d"]
        ident = {"rpcVersion": 1}
        auth = hello.get("authentication")
        if auth:
            secret = base64.b64encode(hashlib.sha256((cfg["server_password"] + auth["salt"]).encode()).digest()).decode()
            ident["authentication"] = base64.b64encode(hashlib.sha256((secret + auth["challenge"]).encode()).digest()).decode()
        self.ws.send(json.dumps({"op": 1, "d": ident}))
        json.loads(self.ws.recv())

    def call(self, req, **data):
        rid = str(uuid.uuid4())
        self.ws.send(json.dumps({"op": 6, "d": {"requestType": req, "requestId": rid, "requestData": data}}))
        while True:
            m = json.loads(self.ws.recv())
            if m["op"] == 7 and m["d"]["requestId"] == rid:
                st = m["d"]["requestStatus"]
                if not st["result"]:
                    raise RuntimeError(f"{req}: {st.get('code')} {st.get('comment')}")
                return m["d"].get("responseData", {})


def make_images(folder):
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    bg = np.stack([xx / W * 255, yy / H * 255, (1 - xx / W) * 200 + 40], -1)
    checker = ((xx // 60 + yy // 60) % 2 == 0)
    bg[checker] *= 0.55
    for i in range(12):   # líneas finas: lo que mejor delata un desfase de un píxel
        bg[:, 80 + i * 150: 82 + i * 150] = 255
    bgp = os.path.join(folder, "fondo.png")
    Image.fromarray(bg.clip(0, 255).astype(np.uint8)).save(bgp)

    sh = Image.new("RGBA", (600, 400), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle([10, 10, 590, 390], radius=120, fill=(255, 255, 255, 255))
    shp = os.path.join(folder, "figura.png")
    sh.save(shp)
    return bgp, shp


class Rig:
    def __init__(self, o, folder):
        self.o, self.folder = o, folder

    def __enter__(self):
        o = self.o
        self._remove()
        bgp, shp = make_images(self.folder)
        o.call("CreateScene", sceneName=SCENE)
        o.call("CreateInput", sceneName=SCENE, inputName=BG, inputKind="image_source",
               inputSettings={"file": bgp.replace("\\", "/")}, sceneItemEnabled=True)
        r = o.call("CreateInput", sceneName=SCENE, inputName=SHAPE, inputKind="image_source",
                   inputSettings={"file": shp.replace("\\", "/")}, sceneItemEnabled=True)
        self.item = r["sceneItemId"]
        o.call("CreateSourceFilter", sourceName=SHAPE, filterName=FILTER, filterKind="live_glass_filter",
               filterSettings=FLAT)
        self.place(x=400, y=300)
        time.sleep(1.5)
        return self

    def __exit__(self, *exc):
        self._remove()

    def _remove(self):
        for name in (SHAPE, SHAPE2, COLOR):
            try:
                self.o.call("RemoveSourceFilter", sourceName=name, filterName=FILTER)
            except RuntimeError:
                pass
        for req, kw in (("RemoveInput", {"inputName": COLOR}), ("RemoveInput", {"inputName": SHAPE2}), ("RemoveInput", {"inputName": SHAPE}),
                        ("RemoveInput", {"inputName": BG}), ("RemoveScene", {"sceneName": SCENE})):
            try:
                self.o.call(req, **kw)
            except RuntimeError:
                pass

    def place(self, item=None, x=400, y=300, sx=1.0, sy=1.0, rot=0.0, crop=(0, 0, 0, 0), wait=0.6):
        l, t, r, b = crop
        self.o.call("SetSceneItemTransform", sceneName=SCENE, sceneItemId=item or self.item, sceneItemTransform={
            "positionX": x, "positionY": y, "scaleX": sx, "scaleY": sy, "rotation": rot,
            "cropLeft": l, "cropTop": t, "cropRight": r, "cropBottom": b})
        time.sleep(wait)

    def glass(self, wait=0.8, **kw):
        self.o.call("SetSourceFilterSettings", sourceName=SHAPE, filterName=FILTER, filterSettings=kw)
        time.sleep(wait)

    def show(self, on, item=None, wait=0.6):
        self.o.call("SetSceneItemEnabled", sceneName=SCENE, sceneItemId=item or self.item, sceneItemEnabled=on)
        time.sleep(wait)

    def grab(self):
        # La escena de prueba no está al aire: el vidrio captura su fondo en el cuadro siguiente a
        # que alguien lo dibuja, así que primero se dibuja una vez para despertarlo
        self.o.call("GetSourceScreenshot", sourceName=SCENE, imageFormat="png", imageWidth=64)
        time.sleep(0.15)
        d = self.o.call("GetSourceScreenshot", sourceName=SCENE, imageFormat="png", imageWidth=W)["imageData"]
        return np.asarray(Image.open(io.BytesIO(base64.b64decode(d.split(",", 1)[1]))).convert("RGB")).astype(np.float32)

    def save(self, img, name):
        Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(os.path.join(self.folder, name + ".png"))

    # Máscara de la figura en la escena: se captura la figura con el filtro apagado (blanca) sobre
    # el fondo; donde la captura quedó blanca pura está la figura.
    def mask(self):
        self.o.call("SetSourceFilterEnabled", sourceName=SHAPE, filterName=FILTER, filterEnabled=False)
        time.sleep(0.6)
        img = self.grab()
        self.o.call("SetSourceFilterEnabled", sourceName=SHAPE, filterName=FILTER, filterEnabled=True)
        time.sleep(0.6)
        return (img.min(axis=2) >= 254.5)


def erode(m, n):
    for _ in range(n):
        m = m & np.roll(m, 1, 0) & np.roll(m, -1, 0) & np.roll(m, 1, 1) & np.roll(m, -1, 1)
    return m


def compare(rig, name):
    """Diferencia media dentro de la figura (sin 2 px de orilla, donde el antialias mezcla) y fuera."""
    m = rig.mask()
    rig.show(False)
    ref = rig.grab()
    rig.show(True)
    # La escena de prueba no está en pantalla: el vidrio captura el fondo en el cuadro siguiente
    # a que alguien lo dibuja, así que la primera captura solo lo despierta
    rig.grab()
    time.sleep(0.2)
    img = rig.grab()
    rig.save(img, name)
    d = np.abs(img - ref).mean(axis=2)
    inner = erode(m, 2)
    outer = ~erode(~m, 2)
    return float(d[inner].mean()) if inner.any() else float("nan"), float(d[~outer].mean()), int(inner.sum())


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="live-glass-")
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
        i, out, n = compare(r, "ac1")
        report("AC1", i <= 1.0 and out <= 0.2, f"identidad: dentro={i:.2f} fuera={out:.2f} (<=1, <=0.2) en {n} px")

        r.glass(**DEFAULTS)
        i, out, n = compare(r, "ac2")
        report("AC2", i >= 4.0 and out <= 0.2, f"vidrio por defecto: dentro={i:.2f} (>=4) fuera={out:.2f} (<=0.2)")
        r.glass(**FLAT)

        worst = 0.0
        for k, tr in enumerate(({"x": 913, "y": 517}, {"x": 700, "y": 200, "sx": 1.6, "sy": 1.3},
                                {"x": 900, "y": 300, "rot": 30.0}, {"x": 1500, "y": 250, "sx": 0.7, "sy": 0.7, "rot": 75.0})):
            r.place(**tr)
            i, out, n = compare(r, f"ac3_{k}")
            worst = max(worst, i)
            print(f"       {tr}: dentro={i:.2f} fuera={out:.2f}")
        report("AC3", worst <= 1.0, f"identidad con transformaciones: peor dentro={worst:.2f} (<=1)")

        r.place(x=500, y=300, crop=(80, 40, 30, 60))
        i, out, n = compare(r, "ac4")
        report("AC4", i <= 1.0, f"identidad con recorte: dentro={i:.2f} (<=1)")
        r.place(x=400, y=300)

        res = o.call("CreateInput", sceneName=SCENE, inputName=SHAPE2, inputKind="image_source",
                     inputSettings={"file": os.path.join(folder, "figura.png").replace("\\", "/")}, sceneItemEnabled=True)
        it2 = res["sceneItemId"]
        o.call("CreateSourceFilter", sourceName=SHAPE2, filterName=FILTER, filterKind="live_glass_filter",
               filterSettings=DEFAULTS)
        r.place(item=it2, x=1100, y=500)
        r.glass(**DEFAULTS)
        img = r.grab()
        r.save(img, "ac5")
        r.show(False)
        r.show(False, item=it2)
        ref = r.grab()
        r.show(True)
        r.show(True, item=it2)
        d = np.abs(img - ref).mean(axis=2)
        a = float(d[350:650, 450:950].mean())
        b = float(d[550:850, 1150:1650].mean())
        report("AC5", a >= 3.0 and b >= 3.0, f"dos vidrios: figura 1={a:.2f} figura 2={b:.2f} (>=3 cada una)")
        o.call("RemoveInput", inputName=SHAPE2)
        time.sleep(0.6)

        # AC6 ciclo: el fondo lleva un filtro que usa como entrada la figura con vidrio (como un
        # grupo que es la máscara o la forma del filtro de otra fuente). El vidrio no debe
        # desaparecer ni dejar de cambiar el fondo.
        if FORMA and os.path.exists(FORMA):
            o.call("CreateSourceFilter", sourceName=BG, filterName=CYCLE, filterKind="shader_filter",
                   filterSettings={"from_file": True, "shader_file_name": FORMA.replace("\\", "/"),
                                   "shape_source_source": SHAPE})
            time.sleep(1.5)
            img = r.grab()
            r.save(img, "ac6")
            r.show(False)
            ref = r.grab()
            r.show(True)
            o.call("RemoveSourceFilter", sourceName=BG, filterName=CYCLE)
            d = np.abs(img - ref).mean(axis=2)
            a = float(d[350:650, 450:950].mean())
            report("AC6", a >= 3.0, f"ciclo con otro filtro que usa la figura: figura={a:.2f} (>=3)")
        else:
            print("[----] AC6  sin obs-shaderfilter/liquid-glass-forma.shader: se omite")

        # AC7 fuente que se dibuja sola (color, squircle, navegador…): con el vidrio en neutro se
        # ve el fondo, no el color de la propia fuente
        res = o.call("CreateInput", sceneName=SCENE, inputName=COLOR, inputKind="color_source_v3",
                     inputSettings={"color": 0xFF2D2D2D, "width": 500, "height": 300}, sceneItemEnabled=True)
        itc = res["sceneItemId"]
        o.call("CreateSourceFilter", sourceName=COLOR, filterName=FILTER, filterKind="live_glass_filter",
               filterSettings=FLAT)
        r.show(False)
        r.place(item=itc, x=1200, y=600, wait=1.0)
        img = r.grab()
        r.save(img, "ac7")
        r.show(False, item=itc)
        ref = r.grab()
        o.call("RemoveInput", inputName=COLOR)
        d = np.abs(img - ref).mean(axis=2)
        a = float(d[610:890, 1210:1690].mean())
        report("AC7", a <= 1.0, f"fuente de color con vidrio neutro: dentro={a:.2f} (<=1)")

    print(f"\nCapturas en {folder}")
    print("Todo pasa" if ok else "HAY FALLAS")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
