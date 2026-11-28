# Monitor de Luz

Projeto final de INE5670 (UFSC): ESP32 com sensor de luz e buzzer, backend em Flask e app em Expo.

## Rodar

```bash
cd backend && ./iniciar.sh        # backend na porta 5000
cd frontend && npx expo start     # app
cd firmware && idf.py flash       # ESP32 (criar main/config.h a partir de config.example.h)
```
