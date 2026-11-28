// IP do backend
const API = 'http://192.168.0.31:5000';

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
