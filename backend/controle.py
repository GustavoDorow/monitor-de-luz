# Serviço de Controle (5001)
import sqlite3
from flask import Flask, jsonify, request

app = Flask(__name__)
BANCO = "config.db"
SONS_VALIDOS = ["ambulancia", "policia", "alarme", "robo"]


def conectar():
    con = sqlite3.connect(BANCO)
    con.row_factory = sqlite3.Row
    return con


def criar_tabela():
    with conectar() as con:
        con.execute(
            "CREATE TABLE IF NOT EXISTS config ("
            " id INTEGER PRIMARY KEY CHECK (id = 1),"
            " luz_minima INTEGER NOT NULL,"
            " som TEXT NOT NULL)"
        )
        # Valores padrão
        con.execute("INSERT OR IGNORE INTO config VALUES (1, 20, 'ambulancia')")


@app.get("/config")
def ler_config():
    with conectar() as con:
        linha = con.execute("SELECT luz_minima, som FROM config WHERE id = 1").fetchone()
    return jsonify({"luzMinima": linha["luz_minima"], "som": linha["som"]})


@app.put("/config")
def salvar_config():
    dados = request.get_json()
    luz_minima = dados.get("luzMinima")
    som = dados.get("som")

    # Validação
    if not isinstance(luz_minima, int) or not 0 <= luz_minima <= 100:
        return jsonify({"erro": "luzMinima deve ser um inteiro entre 0 e 100"}), 400
    if som not in SONS_VALIDOS:
        return jsonify({"erro": f"som deve ser um de {SONS_VALIDOS}"}), 400

    with conectar() as con:
        con.execute("UPDATE config SET luz_minima = ?, som = ? WHERE id = 1", (luz_minima, som))
    return jsonify({"luzMinima": luz_minima, "som": som})


if __name__ == "__main__":
    criar_tabela()
    app.run(host="127.0.0.1", port=5001)
