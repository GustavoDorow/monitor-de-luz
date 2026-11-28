# Serviço de Logging (5002)
import sqlite3
from datetime import datetime
from flask import Flask, jsonify, request

app = Flask(__name__)
BANCO = "registros.db"

# Regras para salvar
INTERVALO_MAXIMO = 60
INTERVALO_MINIMO = 5
VARIACAO_MINIMA = 15


def conectar():
    con = sqlite3.connect(BANCO)
    con.row_factory = sqlite3.Row
    return con


def criar_tabela():
    with conectar() as con:
        con.execute(
            "CREATE TABLE IF NOT EXISTS leituras ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " luz INTEGER NOT NULL,"
            " alarme INTEGER NOT NULL,"
            " data_hora TEXT NOT NULL)"
        )


def deve_salvar(ultima, luz, alarme, agora):
    if ultima is None:
        return True
    if bool(ultima["alarme"]) != alarme:
        return True
    segundos = (agora - datetime.fromisoformat(ultima["data_hora"])).total_seconds()
    if segundos >= INTERVALO_MAXIMO:
        return True
    return abs(luz - ultima["luz"]) >= VARIACAO_MINIMA and segundos >= INTERVALO_MINIMO


@app.post("/leituras")
def registrar_leitura():
    dados = request.get_json()
    luz = dados.get("luz")
    alarme = bool(dados.get("alarme", False))

    if not isinstance(luz, int):
        return jsonify({"erro": "luz deve ser um inteiro"}), 400

    agora = datetime.now().replace(microsecond=0)
    with conectar() as con:
        ultima = con.execute(
            "SELECT luz, alarme, data_hora FROM leituras ORDER BY id DESC LIMIT 1"
        ).fetchone()
        salva = deve_salvar(ultima, luz, alarme, agora)
        if salva:
            con.execute(
                "INSERT INTO leituras (luz, alarme, data_hora) VALUES (?, ?, ?)",
                (luz, int(alarme), agora.isoformat()),
            )

    leitura = {"luz": luz, "alarme": alarme, "dataHora": agora.isoformat(), "salva": salva}
    return jsonify(leitura), 201 if salva else 200


@app.get("/leituras")
def listar_leituras():
    # Mais recentes primeiro
    limite = request.args.get("limite", default=50, type=int)
    with conectar() as con:
        linhas = con.execute(
            "SELECT luz, alarme, data_hora FROM leituras ORDER BY id DESC LIMIT ?",
            (limite,),
        ).fetchall()
    return jsonify([
        {"luz": l["luz"], "alarme": bool(l["alarme"]), "dataHora": l["data_hora"]}
        for l in linhas
    ])


if __name__ == "__main__":
    criar_tabela()
    app.run(host="127.0.0.1", port=5002)
