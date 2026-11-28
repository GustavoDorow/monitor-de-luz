import { useEffect, useState } from 'react';
import { Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';
import { buscarConfig, buscarLeituras, conectarWebSocket, salvarConfig } from './api';

const SONS = ['ambulancia', 'policia', 'alarme', 'robo'];
const SEM_CONEXAO = 'Sem conexão com o backend';

export default function App() {
  const [leituras, setLeituras] = useState([]);
  const [atual, setAtual] = useState(null);
  const [luzMinima, setLuzMinima] = useState(20);
  const [som, setSom] = useState('ambulancia');
  const [mensagem, setMensagem] = useState('');

  // Dados iniciais + tempo real
  useEffect(() => {
    function mostrarConfig(config) {
      setLuzMinima(config.luzMinima);
      setSom(config.som);
    }

    function carregar() {
      buscarConfig()
        .then(mostrarConfig)
        .catch(() => setMensagem(SEM_CONEXAO));
      buscarLeituras()
        .then((dados) => {
          setLeituras(dados);
          setAtual(dados[0] ?? null);
        })
        .catch(() => setMensagem(SEM_CONEXAO));
    }

    return conectarWebSocket({
      aoConectar: () => {
        setMensagem('');
        carregar();
      },
      aoDesconectar: () => setMensagem(SEM_CONEXAO),
      aoReceberConfig: mostrarConfig,
      aoReceberLeitura: (nova) => {
        setAtual(nova);
        if (nova.salva) setLeituras((antigas) => [nova, ...antigas].slice(0, 20));
      },
    });
  }, []);

  function salvar() {
    salvarConfig({ luzMinima, som })
      .then(() => setMensagem('Configuração salva'))
      .catch((erro) => setMensagem(`Erro: ${erro.message}`));
  }

  return (
    <ScrollView style={styles.tela}>
      <Text style={styles.titulo}>Monitor de Luz</Text>
      {mensagem !== '' && <Text style={styles.mensagem}>{mensagem}</Text>}

      {/* Leitura atual */}
      <View style={[styles.cartao, atual?.alarme && styles.cartaoAlarme]}>
        <View style={styles.colunas}>
          <View>
            <Text style={styles.rotulo}>Luz agora</Text>
            <Text style={styles.numero}>{atual ? `${atual.luz}%` : '--'}</Text>
          </View>
          <View>
            <Text style={styles.rotulo}>Som</Text>
            <Text style={styles.numero}>{som}</Text>
          </View>
        </View>
        <Text>{atual?.alarme ? 'Alarme tocando' : 'Normal'}</Text>
      </View>

      {/* Configuração */}
      <View style={styles.cartao}>
        <Text style={styles.rotulo}>Tocar alarme abaixo de</Text>
        <View style={styles.linha}>
          <Botao texto="−" aoTocar={() => setLuzMinima(Math.max(0, luzMinima - 5))} />
          <Text style={styles.numero}>{luzMinima}%</Text>
          <Botao texto="+" aoTocar={() => setLuzMinima(Math.min(100, luzMinima + 5))} />
        </View>

        <Text style={styles.rotulo}>Som do alarme</Text>
        <View style={styles.linha}>
          {SONS.map((nome) => (
            <Botao key={nome} texto={nome} ativo={som === nome} aoTocar={() => setSom(nome)} />
          ))}
        </View>

        <Botao texto="Salvar" aoTocar={salvar} ativo />
      </View>

      {/* Histórico */}
      <View style={styles.cartao}>
        <Text style={styles.rotulo}>Histórico</Text>
        {leituras.length === 0 && <Text>Nenhuma leitura ainda</Text>}
        {leituras.map((leitura, i) => (
          <View key={i} style={styles.linha}>
            <Text style={styles.hora}>{leitura.dataHora.slice(11)}</Text>
            <View style={styles.fundoBarra}>
              <View
                style={[
                  styles.barra,
                  { width: `${leitura.luz}%` },
                  leitura.alarme && styles.barraAlarme,
                ]}
              />
            </View>
            <Text style={styles.porcentagem}>{leitura.luz}%</Text>
          </View>
        ))}
      </View>
    </ScrollView>
  );
}

// Botão padrão
function Botao({ texto, aoTocar, ativo }) {
  return (
    <Pressable style={[styles.botao, ativo && styles.botaoAtivo]} onPress={aoTocar}>
      <Text style={ativo && styles.textoAtivo}>{texto}</Text>
    </Pressable>
  );
}

const styles = StyleSheet.create({
  tela: { backgroundColor: '#f2f2f2', padding: 16, paddingTop: 60 },
  titulo: { fontSize: 26, fontWeight: 'bold', marginBottom: 12 },
  mensagem: { color: '#c00', marginBottom: 8 },
  cartao: { backgroundColor: '#fff', borderRadius: 12, padding: 16, marginBottom: 16 },
  cartaoAlarme: { backgroundColor: '#fdd' },
  rotulo: { color: '#666', marginBottom: 8 },
  numero: { fontSize: 32, fontWeight: 'bold', marginHorizontal: 12 },
  colunas: { flexDirection: 'row', justifyContent: 'space-between' },
  linha: { flexDirection: 'row', alignItems: 'center', flexWrap: 'wrap', marginBottom: 8 },
  botao: { borderWidth: 1, borderColor: '#333', borderRadius: 8, padding: 10, margin: 4, alignItems: 'center' },
  botaoAtivo: { backgroundColor: '#333' },
  textoAtivo: { color: '#fff' },
  hora: { width: 70, color: '#666' },
  fundoBarra: { flex: 1, height: 12, backgroundColor: '#eee', borderRadius: 6 },
  barra: { height: 12, backgroundColor: '#f5b400', borderRadius: 6 },
  barraAlarme: { backgroundColor: '#c00' },
  porcentagem: { width: 44, textAlign: 'right' },
});
