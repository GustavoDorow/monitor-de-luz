import Constants from 'expo-constants';

// Backend roda no mesmo PC do Expo: usa o IP dele
const IP = Constants.expoConfig?.hostUri?.split(':')[0] ?? 'localhost';
const API = `http://${IP}:5000`;
const WS = API.replace('http', 'ws') + '/ws/app';

// Logging
export async function buscarLeituras() {
  const resposta = await fetch(`${API}/leituras?limite=20`);
  return resposta.json();
}

// Controle
export async function buscarConfig() {
  const resposta = await fetch(`${API}/config`);
  return resposta.json();
}

// Controle
export async function salvarConfig(config) {
  const resposta = await fetch(`${API}/config`, {
    method: 'PUT',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(config),
  });
  if (!resposta.ok) throw new Error((await resposta.json()).erro);
}

// Tempo real; reconecta em 2 s
export function conectarWebSocket({ aoConectar, aoDesconectar, aoReceberConfig, aoReceberLeitura }) {
  let ws;
  let timer;
  let encerrado = false;

  function conectar() {
    ws = new WebSocket(WS);
    ws.onopen = aoConectar;
    ws.onmessage = (evento) => {
      const { tipo, dados } = JSON.parse(evento.data);
      if (tipo === 'config') aoReceberConfig(dados);
      if (tipo === 'leitura') aoReceberLeitura(dados);
    };
    ws.onclose = () => {
      if (encerrado) return;
      aoDesconectar();
      timer = setTimeout(conectar, 2000);
    };
  }

  conectar();

  return () => {
    encerrado = true;
    clearTimeout(timer);
    ws.close();
  };
}
