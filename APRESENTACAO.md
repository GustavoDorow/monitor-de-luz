# Apresentação

Ordem: demo, David (ESP32), Gustavo (backend), Gustavo (buzzer e loop), David (frontend).

## Demo

1. Execute `backend/iniciar.sh`.
2. Ligue o ESP32. O buzzer faz um bip quando o Wi‑Fi conecta.
3. Abra o app. A luz atual aparece.
4. No app, ajuste o limite para 95% e salve. O buzzer toca imediatamente.
5. Ajuste o limite para 20% e salve. O buzzer para.

---

## David: ESP32

### Ligações

| Módulo | Pino | ESP32 |
|---|---|---|
| Sensor de luz | AO | GPIO 34 |
| Buzzer | SIG | GPIO 25 |
| Os dois | VCC / GND | 3V3 / GND |

O GPIO 34 está no ADC1. O ADC2 não funciona com o Wi‑Fi ligado.

### Configuração (`firmware/main/config.example.h`)

```c
#define WIFI_SSID   "nome-da-rede"
#define WIFI_SENHA  "senha-da-rede"
#define BACKEND_WS  "ws://192.168.0.31:5000/ws/esp"
```

### Sensor (`main.c:33-46`)

```c
static int ler_luz(void) {
    int bruto = 0;
    adc_oneshot_read(adc, LUZ_CANAL, &bruto);
    return 100 - bruto * 100 / 4095;
}
```
O ADC lê de 0 a 4095. O valor aumenta quando a luz diminui.

### Wi‑Fi (`main.c:127-166`)

```c
esp_wifi_set_mode(WIFI_MODE_STA);
esp_wifi_set_config(WIFI_IF_STA, &config);
esp_wifi_start();
xEventGroupWaitBits(eventos_wifi, WIFI_CONECTADO, false, true, portMAX_DELAY);
```
O ESP32 opera como cliente da rede. O programa espera até receber um IP.

### WebSocket (`main.c:168-209`)

```c
static void ws_conectar(void) {
    esp_websocket_client_config_t cfg = { .uri = BACKEND_WS, .reconnect_timeout_ms = 2000 };
    ws = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, ao_evento_ws, NULL);
    esp_websocket_client_start(ws);
}
```

```c
static void receber_config(const char *texto) {
    char *p = strstr(texto, "\"luzMinima\":");
    if (p) luz_minima = atoi(p + strlen("\"luzMinima\":"));
    ...
    for (int i = 0; i < 4; i++) if (strcmp(nome, SONS[i]) == 0) som = i;
}
```

```c
static bool enviar_leitura(int luz, bool tocando) {
    ...
    snprintf(json, sizeof(json), "{\"luz\":%d,\"alarme\":%s}", luz, tocando ? "true" : "false");
    return esp_websocket_client_send_text(ws, json, n, pdMS_TO_TICKS(500)) >= 0;
}
```
A conexão fica aberta. O backend envia a configuração quando ela muda. O ESP32 envia as leituras pela mesma conexão.

---

## Gustavo: backend

### Gateway: tabela de rotas (`gateway.py:11-15`)

```python
SERVICOS = {
    "config":   "http://127.0.0.1:5001",
    "leituras": "http://127.0.0.1:5002",
}
```

### Gateway: repasse HTTP (`gateway.py:100-131`)

```python
resposta = requests.request(method=request.method, url=destino,
                            params=request.args, json=request.get_json(silent=True), timeout=5)
...
if request.method == "PUT" and resposta.ok:
    enviar(esps, resposta.text)
    avisar_apps("config", resposta.json())
```
Rota desconhecida: 404. Serviço desligado: 502. Uma nova configuração vai ao ESP32 e ao app.

### Gateway: WebSocket (`gateway.py:67-98`)

```python
@sock.route("/ws/esp")
def ws_esp(ws):
    ...
    ws.send(requests.get(f"{SERVICOS['config']}/config", timeout=3).text)
    while (mensagem := ws.receive()) is not None:
        registrar_leitura(json.loads(mensagem))
```
O gateway envia a configuração quando o ESP32 conecta. Cada leitura vai ao Logging e ao app.

### Controle (`controle.py:28-49`)

```python
@app.get("/config")
...
@app.put("/config")
def salvar_config():
    if not isinstance(luz_minima, int) or not 0 <= luz_minima <= 100:
        return jsonify({"erro": "..."}), 400
    if som not in SONS_VALIDOS:
        return jsonify({"erro": "..."}), 400
    con.execute("UPDATE config SET luz_minima = ?, som = ? WHERE id = 1", (luz_minima, som))
```

### Logging: regras para salvar (`logging_servico.py:9-41`)

```python
INTERVALO_MAXIMO = 60
INTERVALO_MINIMO = 5
VARIACAO_MINIMA = 15

def deve_salvar(ultima, luz, alarme, agora):
    if ultima is None:
        return True
    if bool(ultima["alarme"]) != alarme:
        return True
    segundos = (agora - datetime.fromisoformat(ultima["data_hora"])).total_seconds()
    if segundos >= INTERVALO_MAXIMO:
        return True
    return abs(luz - ultima["luz"]) >= VARIACAO_MINIMA and segundos >= INTERVALO_MINIMO
```
O banco salva uma leitura quando:
- o alarme liga ou desliga;
- a luz muda 15 pontos ou mais (com intervalo mínimo de 5 s);
- passam 60 s sem registro.

As outras leituras vão só ao app, sem gravação. A resposta indica `"salva": true` ou `false`.

---

## Gustavo: buzzer e loop

### PWM (`main.c:62-87`)

```c
static void ligar(int freq_hz) {
    ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, freq_hz);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 512);
    ...
}

static bool esperar(int ms, int s) {
    while (ms > 0) {
        if (!alarme || som != s) return false;
        ...
    }
    return true;
}
```
O duty de 512/1024 (50%) gera uma onda quadrada. A função `esperar` para o som se o alarme desliga ou se o som muda.

### Sons (`main.c:89-109`)

```c
static void som_ambulancia(int s) {
    if (tocar(1300, 400, s)) tocar(1750, 400, s);
}

static void som_policia(int s) {
    for (int f = 1000; f <= 2500; f += 50) if (!tocar(f, 15, s)) return;
    for (int f = 2500; f >= 1000; f -= 50) if (!tocar(f, 15, s)) return;
}
```

### Task do buzzer (`main.c:111-125`)

```c
static void tarefa_buzzer(void *arg) {
    while (1) {
        int s = som;
        if (alarme) {
            if      (s == 1) som_policia(s);
            else if (s == 2) som_alarme(s);
            else if (s == 3) som_robo(s);
            else             som_ambulancia(s);
            silencio();
        } else {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}
```
O buzzer opera numa task do FreeRTOS separada. O loop principal continua a ler o sensor enquanto o som toca.

### Loop principal (`main.c:211-244`)

```c
while (1) {
    int luz = ler_luz();
    alarme = luz < luz_minima;

    int64_t desde_envio = agora_ms() - ultimo_envio;
    bool mudou_alarme = alarme != ultimo_alarme;
    bool mudou_luz = abs(luz - ultima_luz) >= 5 && desde_envio >= 500;

    if (mudou_alarme || mudou_luz || desde_envio >= 2000) {
        if (enviar_leitura(luz, alarme)) { ... }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
}
```
O loop lê o sensor a cada 50 ms. O ESP32 envia uma leitura quando:
- o alarme muda;
- a luz muda 5 pontos ou mais;
- passam 2 s sem envio.

---

## David: frontend

### API (`frontend/api.js`)

```js
const API = 'http://192.168.0.31:5000';
const WS = API.replace('http', 'ws') + '/ws/app';

export async function buscarLeituras() { ... }   // GET /leituras
export async function buscarConfig() { ... }     // GET /config
export async function salvarConfig(config) { ... } // PUT /config
```

```js
ws.onmessage = (evento) => {
  const { tipo, dados } = JSON.parse(evento.data);
  if (tipo === 'config') aoReceberConfig(dados);
  if (tipo === 'leitura') aoReceberLeitura(dados);
};
ws.onclose = () => {
  ...
  timer = setTimeout(conectar, 2000);
};
```
O app reconecta 2 s depois que a conexão cai.

### Estado e tempo real (`App.js:9-46`)

```js
const [leituras, setLeituras] = useState([]);
const [atual, setAtual] = useState(null);
...
aoReceberLeitura: (nova) => {
  setAtual(nova);
  if (nova.salva) setLeituras((antigas) => [nova, ...antigas].slice(0, 20));
},
```
"Luz agora" mostra todas as leituras. O histórico mostra só as leituras salvas.

### Tela (`App.js:54-124`)

- Cartão "Luz agora" (`59-72`): luz e som. Fica vermelho com o alarme ligado.
- Cartão "Configuração" (`74-91`): limite de 5 em 5%, som, botão Salvar.
- Cartão "Histórico" (`93-112`): uma barra por leitura salva.
- `Botao` (`118-124`): um componente para todos os botões.
