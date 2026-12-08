# zonos_server.py - ponte tra Decodius e ZONOS3 Mini (voce locale "Lorenzo", solo CPU).
# Decodius parla il protocollo di XttsTts (/health /ready /shutdown, POST /tts {"text","lang"});
# qui dietro gira zonos3-server.exe, avviato e chiuso insieme a questo processo.
#   POST /tts {"prefetch": true}  -> 202: comincia a generare la frase successiva mentre
#                                    Decodius sta ancora leggendo quella di prima.
import argparse, ctypes, json, os, subprocess, sys, threading, time, urllib.request
from concurrent.futures import ThreadPoolExecutor
from ctypes import wintypes
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

QUI = os.path.dirname(os.path.abspath(__file__))
READY = False
VOCE = None
BASE = ""
pool = ThreadPoolExecutor(max_workers=1)          # una sintesi alla volta, in ordine
attese, lock = {}, threading.Lock()               # (testo, lingua) -> Future


def chiudi_figli_con_me(proc):
    """Job object di Windows: se questo processo muore, muore anche zonos3-server."""
    class Base(ctypes.Structure):
        _fields_ = [("a", ctypes.c_int64), ("b", ctypes.c_int64), ("LimitFlags", wintypes.DWORD),
                    ("c", ctypes.c_size_t), ("d", ctypes.c_size_t), ("e", wintypes.DWORD),
                    ("f", ctypes.c_size_t), ("g", wintypes.DWORD), ("h", wintypes.DWORD)]
    class Estesa(ctypes.Structure):
        _fields_ = [("Basic", Base), ("Io", ctypes.c_uint64 * 6), ("m", ctypes.c_size_t * 4)]
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.CreateJobObjectW.restype = wintypes.HANDLE
    k.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
    k.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
    job = k.CreateJobObjectW(None, None)
    info = Estesa()
    info.Basic.LimitFlags = 0x2000                # KILL_ON_JOB_CLOSE
    k.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info))
    k.AssignProcessToJobObject(job, int(proc._handle))
    return job                                    # va tenuto aperto finché vive il ponte


def avvia_motore(porta, voce):
    global READY, VOCE, BASE
    BASE = f"http://127.0.0.1:{porta}"
    log = open(os.path.join(QUI, "zonos3.log"), "w")
    proc = subprocess.Popen(
        [os.path.join(QUI, "zonos3-server.exe"), os.path.join(QUI, "gguf", "backbone-ptq.gguf"),
         "--tts-default-voices-dir", os.path.join(QUI, "voci"), "--port", str(porta)],
        cwd=QUI, stdout=log, stderr=log, creationflags=subprocess.CREATE_NO_WINDOW)
    job = chiudi_figli_con_me(proc)
    while proc.poll() is None:
        try:
            r = json.load(urllib.request.urlopen(BASE + "/v2/speakers", timeout=5))
            elenco = r if isinstance(r, list) else r.get("speakers") or r.get("data") or []
            VOCE = next(s["id"] for s in elenco if voce.lower() in s.get("label", "").lower())
            sintetizza("Pronto.", "it")           # riscaldamento
            READY = True
            break
        except Exception:
            time.sleep(0.5)
    proc.wait()
    del job
    os._exit(1)                                   # motore caduto: Decodius ripiega su Piper


def sintetizza(testo, lingua):
    corpo = {"model": "zonos3", "input": testo, "voice": VOCE, "response_format": "wav",
             "language": lingua, "seed": 1}
    req = urllib.request.Request(BASE + "/v1/audio/speech", json.dumps(corpo).encode(),
                                 {"Content-Type": "application/json"})
    return urllib.request.urlopen(req, timeout=60).read()


def richiedi(testo, lingua):
    with lock:
        f = attese.get((testo, lingua))
        if f is None:
            while len(attese) >= 4:               # frasi anticipate e mai lette (stop)
                attese.pop(next(iter(attese))).cancel()
            f = attese[(testo, lingua)] = pool.submit(sintetizza, testo, lingua)
        return f


class Gestore(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def _invia(self, codice, corpo=b"", tipo="text/plain; charset=utf-8"):
        self.send_response(codice)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(corpo)))
        self.end_headers()
        self.wfile.write(corpo)

    def do_GET(self):
        if self.path == "/health":
            self._invia(200, b"ok")
        elif self.path == "/ready":
            self._invia(200, b"ready") if READY else self._invia(503, b"loading")
        elif self.path == "/shutdown":
            self._invia(200, b"bye")
            threading.Thread(target=lambda: (time.sleep(0.2), os._exit(0)), daemon=True).start()
        else:
            self._invia(404)

    def do_POST(self):
        # solo programmi locali: una pagina web nel browser manda sempre Origin
        if self.path != "/tts" or self.headers.get("Origin"):
            return self._invia(404)
        if not READY:
            return self._invia(503, b"not ready")
        try:
            d = json.loads(self.rfile.read(int(self.headers.get("Content-Length") or 0)) or b"{}")
            testo = (d.get("text") or "").strip()
            lingua = d.get("lang") or "it"
            if not testo:
                return self._invia(400, b"empty text")
            f = richiedi(testo, lingua)
            if d.get("prefetch"):
                return self._invia(202)
            try:
                wav = f.result(timeout=60)
            finally:
                with lock:
                    attese.pop((testo, lingua), None)
            self._invia(200, wav, "audio/wav")
        except Exception as e:
            self._invia(500, str(e).encode("utf-8", "replace"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=5072)
    ap.add_argument("--speaker", default="Lorenzo")
    a = ap.parse_args()
    srv = ThreadingHTTPServer(("127.0.0.1", a.port), Gestore)
    threading.Thread(target=avvia_motore, args=(a.port + 1, a.speaker), daemon=True).start()
    srv.serve_forever()


if __name__ == "__main__":
    main()
