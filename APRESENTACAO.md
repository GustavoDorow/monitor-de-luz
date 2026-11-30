# Apresentação

Organizada por quem fez cada parte. A demo está no final.

---

# Gustavo

## Backend

### Como subir (`gateway.py`, final do arquivo)

```python
if __name__ == "__main__":
    pasta = os.path.dirname(os.path.abspath(__file__))
    filhos = [
        subprocess.Popen([sys.executable, nome], cwd=pasta)
        for nome in ("controle.py", "logging_servico.py")
    ]
    atexit.register(lambda: [p.terminate() for p in filhos])
    app.run(host="0.0.0.0", port=5000)
```
`python gateway.py` sobe os três serviços, cada um no seu processo. Ctrl+C encerra todos.

| Serviço | Porta | Acesso |
|---|---|---|
| Gateway | 5000 | rede (`0.0.0.0`) |
| Controle | 5001 | só local (`127.0.0.1`) |
| Logging | 5002 | só local (`127.0.0.1`) |

Só o gateway fica aberto na rede. O ESP32 e o app falam apenas com ele.

### Gateway: tabela de rotas (`gateway.py:16-19`)

```python
SERVICOS = {
    "config":   "http://127.0.0.1:5001",
    "leituras": "http://127.0.0.1:5002",
}
```

### Gateway: repasse HTTP (`gateway.py:104-134`)

```python
resposta = requests.request(method=request.method, url=destino,
                            params=request.args, json=request.get_json(silent=True), timeout=5)
...
if request.method == "PUT" and resposta.ok:
    enviar(esps, resposta.text)
    avisar_apps("config", resposta.json())
```
Rota desconhecida: 404. Serviço desligado: 502. Uma nova configuração vai ao ESP32 e ao app.

### Gateway: CORS e status (`gateway.py:49-68`)

```python
@app.after_request
def liberar_cors(resposta):
    resposta.headers["Access-Control-Allow-Origin"] = "*"
    ...

@app.get("/status")
def status():
    for recurso, url in SERVICOS.items():
        try:
            requests.get(f"{url}/{recurso}", timeout=2)
            resultado[recurso] = "online"
        except requests.exceptions.RequestException:
            resultado[recurso] = "offline"
```
O CORS libera o acesso pelo navegador (Expo Web). `/status` indica quais serviços estão no ar.

### Gateway: WebSockets (`gateway.py:71-101`)

```python
@sock.route("/ws/esp")
def ws_esp(ws):
    ...
    ws.send(requests.get(f"{SERVICOS['config']}/config", timeout=3).text)
    while (mensagem := ws.receive()) is not None:
        registrar_leitura(json.loads(mensagem))

@sock.route("/ws/app")
def ws_app(ws):
    with trava:
        apps.add(ws)
    ...
```
- `/ws/esp`: o gateway envia a configuração quando o ESP32 conecta. Cada leitura vai ao Logging e ao app.
- `/ws/app`: o app só escuta. O gateway guarda as conexões num `set` protegido por uma `trava` (Lock), porque cada WebSocket roda numa thread.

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
A tabela tem uma linha só (`CHECK (id = 1)`). O padrão é 20% e ambulância.

### Logging: regras para salvar (`logging_servico.py:9-40`)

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

As outras leituras vão só ao app, sem gravação. A resposta indica `"salva": true` (201) ou `false` (200).

### Logging: histórico (`logging_servico.py:66-78`)

```python
@app.get("/leituras")
def listar_leituras():
    limite = request.args.get("limite", default=50, type=int)
    ... ORDER BY id DESC LIMIT ?
```
O histórico vem com as leituras mais recentes primeiro. O app pede `?limite=20`.

---

## Firmware: buzzer e loop

### PWM (`main.c:64-89`)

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

### Sons (`main.c:91-111`)

```c
static void som_ambulancia(int s) {
    if (tocar(1300, 400, s)) tocar(1750, 400, s);
}

static void som_policia(int s) {
    for (int f = 1000; f <= 2500; f += 50) if (!tocar(f, 15, s)) return;
    for (int f = 2500; f >= 1000; f -= 50) if (!tocar(f, 15, s)) return;
}
```

### Task do buzzer (`main.c:113-127`)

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

### Inicialização (`main.c:231-237`)

```c
buzzer_init();
sensor_init();
wifi_conectar();
ligar(2000); vTaskDelay(pdMS_TO_TICKS(60)); silencio();   // Bip: conectou
ws_conectar();
xTaskCreate(tarefa_buzzer, "buzzer", 3072, NULL, 5, NULL);
```
O bip confirma o Wi‑Fi sem precisar do monitor serial. A task do buzzer só começa depois da conexão.

### Loop principal (`main.c:243-260`)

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

O alarme é decidido no próprio ESP32 e continua funcionando sem o backend.

---

## Rede: como cada um acha o outro

### ESP32 acha o PC via mDNS (`main.c:200-209`)

```c
static void resolver_uri(char *uri, size_t tam) {
    esp_ip4_addr_t ip;
    mdns_init();
    while (mdns_query_a(BACKEND_HOST, 2000, &ip) != ESP_OK) {
        printf("Procurando %s.local...\n", BACKEND_HOST);
    }
    snprintf(uri, tam, "ws://" IPSTR ":5000/ws/esp", IP2STR(&ip));
}
```
O firmware guarda o nome do PC, não o IP. Se o IP do PC muda, basta reiniciar o ESP32.

### App acha o PC pelo Expo (`api.js:3-6`)

```js
const IP = Constants.expoConfig?.hostUri?.split(':')[0] ?? 'localhost';
const API = `http://${IP}:5000`;
```
O backend roda no mesmo PC do Expo. O app usa o IP que o Expo já informa.

### Reconexões

| Quem | O que cai | Como volta |
|---|---|---|
| ESP32 | Wi‑Fi | `WIFI_EVENT_STA_DISCONNECTED` chama `esp_wifi_connect()` de novo (`main.c:136-139`) |
| ESP32 | WebSocket | `reconnect_timeout_ms = 2000` |
| App | WebSocket | `setTimeout(conectar, 2000)` |

### No PC

```bash
sudo systemctl enable --now avahi-daemon   # responde ao mDNS
sudo ufw allow 5353/udp                    # mDNS
sudo ufw allow 5000/tcp                    # backend
sudo ufw allow 8081/tcp                    # Expo
```
O ESP32, o PC e o celular precisam estar na mesma rede Wi‑Fi.

---

# David

## ESP32

### Ligações

| Módulo | Pino | ESP32 |
|---|---|---|
| Sensor de luz | AO | GPIO 34 |
| Buzzer | SIG | GPIO 25 |
| Os dois | VCC / GND | 3V3 / GND |

O GPIO 34 está no ADC1. O ADC2 não funciona com o Wi‑Fi ligado.

### Configuração (`firmware/main/config.example.h`)

```c
#define WIFI_SSID    "nome-da-rede"
#define WIFI_SENHA   "senha-da-rede"
#define BACKEND_HOST "omarchy-laptop"   // hostname do PC, sem ".local"
```
O `config.h` fica fora do git, porque guarda a senha do Wi‑Fi.

### Sensor (`main.c:35-48`)

```c
static int ler_luz(void) {
    int bruto = 0;
    adc_oneshot_read(adc, LUZ_CANAL, &bruto);
    return 100 - bruto * 100 / 4095;
}
```
O ADC lê de 0 a 4095. O valor bruto aumenta quando a luz diminui, então a conversão inverte: 100% = claro.

### Wi‑Fi (`main.c:129-168`)

```c
esp_wifi_set_mode(WIFI_MODE_STA);
esp_wifi_set_config(WIFI_IF_STA, &config);
esp_wifi_start();
xEventGroupWaitBits(eventos_wifi, WIFI_CONECTADO, false, true, portMAX_DELAY);
```
O ESP32 opera como cliente da rede. O programa espera até receber um IP.

### WebSocket (`main.c:170-226`)

```c
static void ws_conectar(void) {
    static char uri[128];
    resolver_uri(uri, sizeof(uri));   // mDNS
    esp_websocket_client_config_t cfg = { .uri = uri, .reconnect_timeout_ms = 2000 };
    ws = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, ao_evento_ws, NULL);
    esp_websocket_client_start(ws);
}
```

```c
static void receber_config(const char *texto, size_t tamanho) {
    cJSON *raiz = cJSON_ParseWithLength(texto, tamanho);
    if (raiz == NULL) return;   // JSON inválido: mantém a config atual

    cJSON *luz = cJSON_GetObjectItem(raiz, "luzMinima");
    if (cJSON_IsNumber(luz)) luz_minima = luz->valueint;

    cJSON *nome = cJSON_GetObjectItem(raiz, "som");
    if (cJSON_IsString(nome)) {
        for (int i = 0; i < 4; i++) {
            if (strcmp(nome->valuestring, SONS[i]) == 0) som = i;
        }
    }

    cJSON_Delete(raiz);
    ...
}
```
O JSON é lido com a biblioteca cJSON (`espressif/cjson`, em `idf_component.yml`). Ela confere o tipo de cada campo, e um JSON inválido é ignorado.

```c
static bool enviar_leitura(int luz, bool tocando) {
    ...
    snprintf(json, sizeof(json), "{\"luz\":%d,\"alarme\":%s}", luz, tocando ? "true" : "false");
    return esp_websocket_client_send_text(ws, json, n, pdMS_TO_TICKS(500)) >= 0;
}
```
A conexão fica aberta. O backend envia a configuração quando ela muda. O ESP32 envia as leituras pela mesma conexão.

---

## Frontend

### API (`frontend/api.js`)

```js
const IP = Constants.expoConfig?.hostUri?.split(':')[0] ?? 'localhost';
const API = `http://${IP}:5000`;
const WS = API.replace('http', 'ws') + '/ws/app';

export async function buscarLeituras() { ... }     // GET /leituras?limite=20
export async function buscarConfig() { ... }       // GET /config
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
"Luz agora" mostra todas as leituras. O histórico mostra só as leituras salvas. A cada reconexão, o app recarrega a configuração e o histórico.

### Tela (`App.js:54-124`)

- Cartão "Luz agora" (`59-72`): luz e som. Fica vermelho com o alarme ligado.
- Cartão "Configuração" (`74-91`): limite de 5 em 5%, som, botão Salvar.
- Cartão "Histórico" (`93-112`): uma barra por leitura salva.
- `Botao` (`118-124`): um componente para todos os botões.

---

# Demo

1. No PC: `cd backend && .venv/bin/python gateway.py`.
2. No PC: `cd frontend && npx expo start`.
3. Ligue o ESP32. O buzzer faz um bip quando o Wi‑Fi conecta.
4. Abra o app no Expo Go. A luz atual aparece.
5. No app, ajuste o limite para 95% e salve. O buzzer toca imediatamente.
6. Troque o som e salve. O som muda sem esperar o anterior terminar.
7. Ajuste o limite para 20% e salve. O buzzer para.
