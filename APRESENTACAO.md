# Apresentação: divisão David / Gustavo

Ordem sugerida: demo → David (ESP32: hardware, Wi‑Fi, HTTP) → Gustavo (backend) → Gustavo (sons e loop do ESP32) → David (frontend).

---

## 0. Demo (os dois, ~2 min)

1. `backend/iniciar.sh`, depois abrir `http://<IP>:5000/status` (os dois serviços aparecem `online`).
2. Ligar o ESP32: ele conecta no Wi‑Fi e dá um bip curto.
3. Abrir o app: a luz atual e o histórico aparecem.
4. No app, colocar o limite em 95%, escolher um som e salvar: o buzzer toca em até 5 s.
5. Tampar o sensor com o limite em 20%: o alarme toca e a leitura aparece vermelha no app.

---

## 1. David: ESP32, hardware e rede

### Ligações na protoboard

| Componente | Pino do módulo | ESP32 |
|---|---|---|
| Sensor de luz (LDR) | AO | GPIO 34 |
| | VCC / GND | 3V3 / GND (trilhos + e −) |
| | DO | não usado |
| Buzzer Grove | SIG | GPIO 25 |
| | VCC / GND | 3V3 / GND |
| | NC | não usado |

Por que o GPIO 34: ele é do **ADC1**. Os pinos do ADC2 param de ler quando o Wi‑Fi está ligado.
Por que 3V3 e não 5V: o pino analógico do ESP32 aceita no máximo 3,3 V.

### `firmware/main/config.h`: credenciais (`config.example.h:1-5`)

```c
#define WIFI_SSID   "nome-da-rede"
#define WIFI_SENHA  "senha-da-rede"
#define BACKEND_URL "http://192.168.0.31:5000"
```
Fica fora do git, porque tem a senha. Em outra rede, troca aqui e grava de novo.

### Pinos e variáveis globais (`main.c:18-27`)

```c
#define PIN_BUZZER  25
#define LUZ_CANAL   ADC_CHANNEL_6    // GPIO 34
static int  luz_minima = 20;          // preenchidas pelo GET /config
static char som[16]    = "ambulancia";
```

### Sensor de luz (`main.c:29-43`)

- `sensor_init()`: configura o ADC1, canal 6, com 12 bits (leitura de 0 a 4095).
- `ler_luz()`: converte para porcentagem com `100 - bruto * 100 / 4095`. Tem o `100 -` porque o AO do módulo **sobe quando fica escuro**.

### Wi‑Fi (`main.c:104-144`)

- `wifi_conectar()` (`123-144`): inicia a flash (NVS) e a pilha de rede, coloca o ESP32 em **modo estação** (cliente de um roteador), configura o SSID e a senha e chama `esp_wifi_start()`.
- `ao_evento_wifi()` (`109-121`): trata três eventos:
  - `STA_START`: começa a conectar;
  - `DISCONNECTED`: tenta de novo;
  - `GOT_IP`: mostra o IP e libera a espera.
- O `xEventGroupWaitBits` (`143`) **bloqueia o programa até o ESP32 ter IP**.

### GET /config: busca a configuração (`main.c:148-168`)

```c
esp_http_client_config_t cfg = { .url = BACKEND_URL "/config", .timeout_ms = 3000 };
...
char *p = strstr(corpo, "\"luzMinima\":");
if (p) luz_minima = atoi(p + strlen("\"luzMinima\":"));
p = strstr(corpo, "\"som\":\"");
if (p) sscanf(p + strlen("\"som\":\""), "%15[^\"]", som);
```
O JSON que chega é pequeno e sempre igual, por isso o código procura os campos direto no texto, sem biblioteca de JSON. O `%15[^\"]` lê até 15 caracteres, até a próxima aspa, sem estourar o vetor `som[16]`.

### POST /leituras: envia a leitura (`main.c:170-187`)

```c
snprintf(json, sizeof(json), "{\"luz\":%d,\"alarme\":%s}", luz, alarme ? "true" : "false");
esp_http_client_set_header(cliente, "Content-Type", "application/json");
esp_http_client_set_post_field(cliente, json, strlen(json));
esp_http_client_perform(cliente);
```
Monta o JSON com `snprintf` e envia. O backend responde **201** quando a leitura é criada.

---

## 2. Gustavo: backend (`backend/`)

Três processos Flask. Só o gateway fica aberto na rede.

```
ESP32 / App → gateway.py :5000 → /config   → controle.py        :5001 → config.db
                                → /leituras → logging_servico.py :5002 → registros.db
```

### API Gateway (`gateway.py`)

- `SERVICOS` (`8-11`): tabela que diz qual serviço atende cada rota.
- `repassar()` (`36-59`): é o coração do gateway.
  1. Se a rota não está na tabela, responde **404**.
  2. Repassa o pedido com `requests.request` usando o mesmo método, os mesmos parâmetros e o mesmo JSON.
  3. Se o serviço estiver fora do ar, responde **502**.
  4. Devolve a resposta do serviço para quem chamou e escreve no log.
- `liberar_cors()` (`15-20`) e o `OPTIONS` (`39-40`): permitem que o app rodando no **navegador** chame o gateway. O navegador bloqueia pedidos para outra origem se o servidor não autorizar.
- `status()` (`24-33`): mostra se cada serviço está online. Útil na demo.
- `host="0.0.0.0"` (`64`): aceita conexões da rede. Os outros dois serviços usam `127.0.0.1`, ou seja, só aceitam pedidos do próprio computador.

### Serviço de Controle (`controle.py`)

- `criar_tabela()` (`16-25`): cria uma tabela com **uma linha só** (`CHECK (id = 1)`) e os valores padrão 20% e `ambulancia`.
- `GET /config` (`28-32`): devolve `{"luzMinima": 20, "som": "ambulancia"}`.
- `PUT /config` (`35-49`): valida o pedido (limite inteiro entre 0 e 100, som da lista `SONS_VALIDOS`). Se algo estiver errado, responde **400**.

### Serviço de Logging (`logging_servico.py`)

"Logging" é registro de dados, não login.
- `POST /leituras` (`27-42`): o ESP32 grava `luz`, `alarme` e a data e hora do servidor. Responde **201**.
- `GET /leituras?limite=50` (`45-57`): o app lê as leituras com `ORDER BY id DESC`, então a mais recente vem primeiro.
- As consultas usam `?` como parâmetro, o que evita SQL injection.

### `iniciar.sh`

Sobe os três serviços em segundo plano (`&`). O `trap ... EXIT` encerra os três quando você aperta Ctrl+C.

---

## 3. Gustavo: buzzer e loop do ESP32

### PWM do buzzer (`main.c:45-71`)

- `buzzer_init()` (`47-58`): configura o LEDC, que é o periférico de PWM do ESP32, no GPIO 25, com resolução de 10 bits.
- `tocar(freq, ms)` (`61-66`): ajusta a frequência do PWM e coloca o duty em **512/1024 (50%)**. Isso gera uma onda quadrada, que vira som no buzzer. Depois espera `ms` milissegundos.
- `silencio()` (`68-71`): duty 0, ou seja, sem som.

### Os sons (`main.c:73-102`)

Cada som dura cerca de 1 s:
```c
som_ambulancia: tocar(1300, 400); tocar(1750, 400);              // dois tons
som_policia:    for (f = 1000; f <= 2500; f += 50) tocar(f, 15);  // sobe...
                for (f = 2500; f >= 1000; f -= 50) tocar(f, 15);  // ...e desce
som_alarme:     4x { tocar(2500, 100); silencio(); 100 ms }       // bipes
som_robo:       10x tocar(1000 + esp_random() % 2500, 80);        // aleatório
```
- `tocar_som_escolhido()` (`96-102`): usa `strcmp` com a variável `som`, que veio do backend, para escolher a função. Se o nome não bater com nenhum, toca a ambulância.
- As frequências ficam entre 1 e 4 kHz porque é nessa faixa que o buzzer piezo soa mais alto.

### Loop principal (`main.c:189-216`)

```c
while (1) {
    int  luz    = ler_luz();
    bool alarme = luz < luz_minima;

    if (agora_ms() - ultima_config >= 5000) { buscar_config();  ... }   // a cada 5 s
    if (agora_ms() - ultimo_envio  >= 2000) { enviar_leitura(...); ... } // a cada 2 s

    if (alarme) tocar_som_escolhido();         // ~1 s de som
    else        vTaskDelay(pdMS_TO_TICKS(200));
}
```
- **Ordem de inicialização** (`193-196`): buzzer, sensor, Wi‑Fi e o bip de "conectou".
- **Tempo:** `agora_ms()` usa o `esp_timer`, que conta os milissegundos desde que a placa ligou. Comparar com a última vez que cada tarefa rodou faz cada uma ter seu próprio intervalo, sem travar o loop com `delay` longo.
- **`ultima_config = -100000`** (`198`): o valor inicial negativo faz o GET e o POST rodarem já na primeira volta do loop.
- **`vTaskDelay(200)`**: entrega a CPU ao FreeRTOS, que precisa dela para o Wi‑Fi funcionar.

---

## 4. David: frontend (`frontend/`)

Expo / React Native, roda no Expo Go ou no navegador.

### `api.js`: chamadas ao backend

```js
const API = 'http://192.168.0.31:5000';          // IP do gateway
buscarLeituras() → GET  /leituras?limite=20
buscarConfig()   → GET  /config
salvarConfig(c)  → PUT  /config  (se der erro, lança a mensagem do backend)
```

### `App.js`: a tela

- **Estado** (`9-12`): `leituras`, `luzMinima`, `som` e `mensagem`, guardados com `useState`.
- **`useEffect`** (`15-34`): roda uma vez quando o app abre.
  - Carrega a configuração uma vez.
  - Busca as leituras agora e depois a cada 2 s, com `setInterval`.
  - O `return () => clearInterval(timer)` para o timer quando a tela fecha.
  - Se o backend não responder, mostra "Sem conexão com o backend". A mensagem some quando ele volta.
- **`salvar()`** (`36-40`): envia o PUT e mostra "Configuração salva" ou o erro.
- **Cartão "Luz agora"** (`49-62`): mostra `leituras[0]`, a leitura mais recente, e o som selecionado. O cartão fica vermelho quando `alarme` é verdadeiro.
- **Cartão "Configuração"** (`64-81`): os botões − e + mudam o limite de 5 em 5%, sempre entre 0 e 100. Os botões de som vêm de `SONS.map`. O valor só vai para o backend ao tocar em Salvar.
- **Cartão "Histórico"** (`83-102`): uma barra por leitura, com largura de `luz%`. A barra fica vermelha quando houve alarme.
- **`Botao`** (`108-114`): componente único, usado em todos os botões da tela.

---

## Cobertura (todo o código tem dono)

| Arquivo | Linhas | Quem |
|---|---|---|
| `firmware/main/main.c` | 1–43 (includes, pinos, globais, sensor) | David |
| | 45–102 (PWM, sons, `tocar_som_escolhido`) | Gustavo |
| | 104–144 (Wi‑Fi) | David |
| | 146–187 (GET /config, POST /leituras) | David |
| | 189–216 (`app_main`, `while (1)`) | Gustavo |
| `firmware/main/config.example.h`, `CMakeLists.txt` | todo | David |
| `backend/gateway.py`, `controle.py`, `logging_servico.py` | todo | Gustavo |
| `backend/iniciar.sh`, `requirements.txt` | todo | Gustavo |
| `frontend/api.js`, `App.js`, `index.js`, `app.json`, `package.json` | todo | David |
| Ligações na protoboard | — | David |

Os dois precisam saber explicar o **fluxo completo**: o sensor lê a luz, o ESP32 envia com POST para o gateway, o gateway repassa ao Logging, o app lê com GET e mostra na tela. No sentido contrário, o app salva com PUT, o gateway repassa ao Controle, o ESP32 busca com GET e toca o som.
