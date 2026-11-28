# API Gateway (5000)
import requests
from flask import Flask, Response, request

app = Flask(__name__)

# Rota -> serviço
SERVICOS = {
    "config":   "http://127.0.0.1:5001",
    "leituras": "http://127.0.0.1:5002",
}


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


@app.route("/<recurso>", methods=["GET", "POST", "PUT", "OPTIONS"])
def repassar(recurso):
    # Checagem CORS do navegador
    if request.method == "OPTIONS":
        return "", 204

    if recurso not in SERVICOS:
        return {"erro": f"rota /{recurso} não existe"}, 404
    destino = f"{SERVICOS[recurso]}/{recurso}"

    # Repassa ao serviço
    try:
        resposta = requests.request(
            method=request.method,
            url=destino,
            params=request.args,
            json=request.get_json(silent=True),
            timeout=5,
        )
    except requests.exceptions.RequestException:
        return {"erro": f"serviço de /{recurso} indisponível"}, 502

    print(f"{request.remote_addr} {request.method} /{recurso} -> {destino} [{resposta.status_code}]", flush=True)
    return Response(resposta.content, resposta.status_code, content_type="application/json")


if __name__ == "__main__":
    # Aberto na rede
    app.run(host="0.0.0.0", port=5000)
