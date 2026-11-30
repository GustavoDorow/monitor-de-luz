# API Gateway (5000)
import atexit
import json
import os
import subprocess
import sys
import threading
import requests
from flask import Flask, Response, request
from flask_sock import Sock

app = Flask(__name__)
sock = Sock(app)

# Rota -> serviço
SERVICOS = {
    "config":   "http://127.0.0.1:5001",
    "leituras": "http://127.0.0.1:5002",
}

# WebSockets abertos
trava = threading.Lock()
esps = set()
apps = set()


def enviar(clientes, texto):
    with trava:
        alvos = list(clientes)
    for ws in alvos:
        try:
            ws.send(texto)
        except Exception:
            with trava:
                clientes.discard(ws)


def avisar_apps(tipo, dados):
    enviar(apps, json.dumps({"tipo": tipo, "dados": dados}))


def registrar_leitura(dados):
    resposta = requests.post(f"{SERVICOS['leituras']}/leituras", json=dados, timeout=5)
    if resposta.ok:
        avisar_apps("leitura", resposta.json())
    return resposta


# Libera acesso do navegador
@app.after_request
def liberar_cors(resposta):
    resposta.headers["Access-Control-Allow-Origin"] = "*"
    resposta.headers["Access-Control-Allow-Methods"] = "GET, POST, PUT, OPTIONS"
    resposta.headers["Access-Control-Allow-Headers"] = "Content-Type"
    return resposta


# Serviços online?
@app.get("/status")
def status():
    resultado = {}
    for recurso, url in SERVICOS.items():
        try:
            requests.get(f"{url}/{recurso}", timeout=2)
            resultado[recurso] = "online"
        except requests.exceptions.RequestException:
            resultado[recurso] = "offline"
    return resultado


# WebSocket do ESP32
@sock.route("/ws/esp")
def ws_esp(ws):
    with trava:
        esps.add(ws)
    try:
        try:
            ws.send(requests.get(f"{SERVICOS['config']}/config", timeout=3).text)
        except requests.exceptions.RequestException:
            pass
        while (mensagem := ws.receive()) is not None:
            try:
                registrar_leitura(json.loads(mensagem))
            except (ValueError, requests.exceptions.RequestException):
                pass
    finally:
        with trava:
            esps.discard(ws)


# WebSocket do app
@sock.route("/ws/app")
def ws_app(ws):
    with trava:
        apps.add(ws)
    try:
        while ws.receive() is not None:
            pass
    finally:
        with trava:
            apps.discard(ws)


@app.route("/<recurso>", methods=["GET", "POST", "PUT", "OPTIONS"])
def repassar(recurso):
    # Checagem CORS do navegador
    if request.method == "OPTIONS":
        return "", 204

    if recurso not in SERVICOS:
        return {"erro": f"rota /{recurso} não existe"}, 404
    destino = f"{SERVICOS[recurso]}/{recurso}"

    try:
        if request.method == "POST" and recurso == "leituras":
            resposta = registrar_leitura(request.get_json(silent=True))
        else:
            resposta = requests.request(
                method=request.method,
                url=destino,
                params=request.args,
                json=request.get_json(silent=True),
                timeout=5,
            )
    except requests.exceptions.RequestException:
        return {"erro": f"serviço de /{recurso} indisponível"}, 502

    # Nova config: avisa ESP32 e apps
    if request.method == "PUT" and resposta.ok:
        enviar(esps, resposta.text)
        avisar_apps("config", resposta.json())

    print(f"{request.remote_addr} {request.method} /{recurso} -> {destino} [{resposta.status_code}]", flush=True)
    return Response(resposta.content, resposta.status_code, content_type="application/json")


if __name__ == "__main__":
    # Sobe Controle e Logging com o mesmo Python; Ctrl+C encerra os três
    pasta = os.path.dirname(os.path.abspath(__file__))
    filhos = [
        subprocess.Popen([sys.executable, nome], cwd=pasta)
        for nome in ("controle.py", "logging_servico.py")
    ]
    atexit.register(lambda: [p.terminate() for p in filhos])

    # Aberto na rede
    app.run(host="0.0.0.0", port=5000)
