# Monitor de Luz

Projeto final de INE5670 (UFSC): ESP32 com sensor de luz e buzzer, backend em Flask e app em Expo.

## Backend

```bash
cd backend
python -m venv .venv && .venv/bin/pip install -r requirements.txt   # só na primeira vez
.venv/bin/python gateway.py       # gateway na porta 5000; sobe Controle (5001) e Logging (5002)
```

Ctrl+C encerra os três serviços.

## App

```bash
cd frontend
npm install                       # só na primeira vez
npx expo start                    # abrir no Expo Go (mesma rede do PC)
```

O app acha o backend sozinho: usa o IP do PC onde o Expo está rodando.

## Firmware (ESP32)

Requer o ESP-IDF (v6.1). Em cada terminal novo, ative o ambiente:

```bash
source ~/.espressif/tools/activate_idf_v6.1.sh     # bash/zsh
source ~/.espressif/tools/activate_idf_v6.1.fish   # fish
```

Configure e grave:

```bash
cd firmware
cp main/config.example.h main/config.h   # preencher Wi-Fi e BACKEND_HOST (saída de `hostname`)
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor     # Ctrl+] sai do monitor
```

O ESP32 acha o PC pelo nome via mDNS (`BACKEND_HOST.local`), então o IP do PC pode mudar. No PC:

```bash
sudo systemctl enable --now avahi-daemon   # responde ao mDNS
sudo ufw allow 5353/udp                    # mDNS
sudo ufw allow 5000/tcp                    # backend
sudo ufw allow 8081/tcp                    # Expo
```

O ESP32, o PC e o celular precisam estar na mesma rede Wi-Fi.
