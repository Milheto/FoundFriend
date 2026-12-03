
#include <Arduino.h>
#include <GxEPD2_BW.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <GFButton.h>
#include <QRCodeGFX.h>
#include <TinyGPS++.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <MQTT.h>
#include <ArduinoJson.h>
#include <mbedtls/base64.h>
#include <SPI.h>
#include <Wire.h>
#include <math.h>
#include <stdint.h>

// ================ DEMO MQTT MANUAL (MQTTX) ================
// NUNCA gera ou publica coordenadas automaticamente.
// Cada ESP somente recebe as mensagens que voce enviar pelo MQTTX.
// Cada mensagem inclui o MAC da pessoa; se for o meu MAC, atualiza
// minha bolinha; caso contrario, atualiza a bolinha do amigo.
// 0: volta ao firmware original (GPS + LoRa reais).
#define MODO_DEMO_MQTT 1

// Mesmo grupo nos dois ESPs e no JSON do MQTTX.
#define DEMO_GRUPO "FESTIVAL_GAGO_20261202"

// Evita atualizar o e-paper mais de uma vez a cada 3 segundos.
const unsigned long DEMO_REDRAW_MIN_MS = 3000UL;

// ---------- Pinos ----------
// e-paper: CS 10, DC 14, RST 15, BUSY 16 
// joystick: 38, 39, 40, 47, 21 
#define RX_GPS  18   // ESP recebe do TX do GPS
#define TX_GPS  48 //17   // ESP envia para o RX do GPS
#define RX_LORA 41   // ESP recebe do TX do módulo LoRa  (era 16: conflito com BUSY do e-paper)
#define TX_LORA 42   // ESP envia para o RX do módulo LoRa (era 15: conflito com RST do e-paper)
#define SDA_MAG 1
#define SCL_MAG 2

// ---------- Identificação deste aparelho ----------
char nomeUsuario[16]      = "";    // nome no "Olá, Clara!" (trocado pelo que chega do balcão)
const int   MEU_ID        = 1;          // 1º campo do envio e minha posição na descida

// ---------- Formato da descida ----------
const int BYTES_POR_PESSOA  = 3;        // Y, X e alerta
const int VALOR_SEM_POSICAO = 255;      // Y = 255 e X = 255: pessoa sem posição
const float METROS_POR_UNIDADE = 1.0;   // 1 unidade = 1 m (use 2.0 se o servidor mandar de 2 em 2 m)
const int   numeroAparelho = 7;
const char* codigoVinculo = "482913";   // código mostrado no balcão
bool vinculado = false;                 // vira true quando o balcão vincula

// ---------- Tempos ----------
const unsigned long TEMPO_SEM_SINAL      = 120000;  // 2 min sem pacote = "sem sinal"
const unsigned long INTERVALO_REDESENHO  = 10000;   // telas de dados: a cada 10 s
const unsigned long TEMPO_SEGURAR_SOS    = 3000;    // segurar o centro 3 s = liga/desliga o meu SOS
const unsigned long TEMPO_SOS_TODOS      = 120000;  // SOS ativo há 2 min = alerta para todos
const unsigned long TEMPO_CHAMADO        = 120000;  // por quanto tempo o "reunir" é enviado

// ---------- Valores do campo de alerta do pacote ----------
const int ALERTA_NADA   = 0;
const int ALERTA_SOS    = 1;
const int ALERTA_REUNIR = 2;

// ---------- Distâncias do "Chegando" ----------
const float DIST_PERTO_ENTRA = 20;  
const float DIST_PERTO_SAI   = 30; 

// ---------- Objetos ----------
GFButton botaoCima(39);
GFButton botaoBaixo(40);
GFButton botaoEsquerda(47);
GFButton botaoDireita(38);
GFButton botaoCentro(21);

U8G2_FOR_ADAFRUIT_GFX fontes;
GxEPD2_290_T94_V2 modeloTela(10, 14, 15, 16);
GxEPD2_BW<GxEPD2_290_T94_V2, GxEPD2_290_T94_V2::HEIGHT> tela(modeloTela);
QRCodeGFX qrcode(tela);

TinyGPSPlus gps;

// Instancia global usada tanto pela bussola quanto pelo grupo/mapa.
Preferences preferencias;   // guarda o grupo e o mapa mesmo desligando o aparelho

// ---------- Bussola (GY-271/QMC5883P) ----------
// Pela serigrafia na placa: +X para o topo do display, +Y para a esquerda.
// Por isso o rumo de tela e atan2(Y, X): NAO inverter eixos sem medir.
const uint8_t ENDERECO_BUSSOLA = 0x2C;
const float DECLINACAO_MAG = -23.5f; // valor de referencia; conferir com norte verdadeiro do celular
bool temBussola = false;
bool magCalibrada = false;
bool magEmCalibracao = false;
bool magFiltroIniciado = false;
unsigned long ultimaLeituraBussola = 0;
unsigned long ultimaMedicaoValida = 0;
int16_t magRawX = 0, magRawY = 0, magRawZ = 0;
float magOffsetX = 0.0f, magOffsetY = 0.0f;
float magEscalaX = 1.0f, magEscalaY = 1.0f;
float magReferencia = 0.0f;       // ajuste adicional usando rumo do celular
float campoX = 0.0f, campoY = 0.0f;
float azimuteUsuario = 0.0f;
float ultimoAzimuteDesenhado = -999.0f;
int16_t magMinX = 32767, magMaxX = -32768;
int16_t magMinY = 32767, magMaxY = -32768;
unsigned int magAmostras = 0;
bool magLogAtivo = false;
unsigned long ultimaLinhaMag = 0;

float magNormalizar360(float graus) {
  graus = fmodf(graus, 360.0f);
  if (graus < 0.0f) graus += 360.0f;
  return graus;
}

// Bússola MAGNÉTICA: só depende do QMC5883P, nunca do GPS.
// A calibração melhora a precisão, mas NÃO bloqueia o cálculo do norte.
bool bussolaPronta() {
  return temBussola && magFiltroIniciado && ultimaMedicaoValida != 0 &&
         (millis() - ultimaMedicaoValida < 2000UL);
}

void carregarCalibracaoBussola() {
  magCalibrada = preferencias.getBool("magOK", false);
  magReferencia = preferencias.getFloat("magREF", 0.0f);
  if (!isfinite(magReferencia)) magReferencia = 0.0f;
  if (!magCalibrada) {
    // Valores brutos são suficientes para uma estimativa do norte.
    // O sensor funciona mesmo sem o comando MAG INICIAR.
    magOffsetX = magOffsetY = 0.0f;
    magEscalaX = magEscalaY = 1.0f;
    Serial.println("[MAG] Sem calibracao: norte estimado pelos eixos do sensor.");
    return;
  }
  magOffsetX = preferencias.getFloat("magOX", 0.0f);
  magOffsetY = preferencias.getFloat("magOY", 0.0f);
  magEscalaX = preferencias.getFloat("magSX", 1.0f);
  magEscalaY = preferencias.getFloat("magSY", 1.0f);
  if (!isfinite(magOffsetX) || !isfinite(magOffsetY) ||
      !isfinite(magEscalaX) || !isfinite(magEscalaY) ||
      magEscalaX <= 0.0f || magEscalaY <= 0.0f) {
    magCalibrada = false;
    magOffsetX = magOffsetY = 0.0f;
    magEscalaX = magEscalaY = 1.0f;
    Serial.println("[MAG] Calibracao invalida: usando leitura bruta ate recalibrar.");
  } else {
    Serial.println("[MAG] Calibracao carregada da NVS.");
  }
}

// ---------- Wi-Fi e MQTT (balcão: dados do grupo e mapa) ----------
const char* WIFI_NOME     = "LabIoT"; //iPhone de Leonardo Gago //LabIoT
const char* WIFI_SENHA    = "4n1m4l5@))!!"; // 123456789 // 4n1m4l5@))!!
const char* MQTT_SERVIDOR = "mqtt.janks.dev.br";
const char* MQTT_USUARIO  = "aula";
const char* MQTT_SENHA    = "zowmad-tavQez";
const unsigned long INTERVALO_REDE = 10000;   // tenta reconectar a cada 10 s, sem travar o resto

WiFiClient conexao;
WiFiClientSecure conexaoTLS;
MQTTClient mqtt(7000);      // buffer grande: o mapa chega em base64 (~5000 caracteres)

String idAparelho = "";     // gerado pelo MAC do ESP
String idGrupo = "";
String nomeGrupo = "";

// ======= Dados usados APENAS no modo de simulacao manual =======
String topicoDemoMQTT;
bool telaDemoPendente = false;
char macAmigosDemo[3][13] = {{0}}; // amigos chegam exclusivamente por MQTTX

// Diagnostico de rede: confirmar conexao, assinatura e recebimento REAL.
bool mqttAssinaturaOK = false;
bool mqttUsandoTLS = true;
unsigned int tentativasBroker = 0;
unsigned long ultimoLogRede = 0;
unsigned long ultimaMensagemPropriaRecebida = 0;
unsigned long ultimaMensagemOutroRecebida = 0;
unsigned long contadorMensagensRX = 0;
unsigned long contadorMensagensOutros = 0;

unsigned long ultimaTentativaRede = 0;

// ---------- Telas ----------
const int TELA_INICIO  = 0;
const int TELA_GRUPO   = 1;
const int TELA_MAPA    = 2;
const int TELA_BUSSOLA = 3;
const int TELA_REUNIR  = 4;
const int NUM_TELAS    = 5;   // telas do ciclo esquerda/direita
const int TELA_SOS     = 5;   // alertas: aparecem sozinhos, fora do ciclo
const int TELA_CHAMADO = 6;

bool ehAlerta(int t) { return t == TELA_SOS || t == TELA_CHAMADO; }

int telaAtual = TELA_INICIO;
int telaAntesDoAlerta = TELA_INICIO;   // para onde voltar ao dispensar o SOS

// ---------- Área do festival (coordenadas de exemplo) ----------
const double LAT_NORTE = -23.58700;   // borda de cima do mapa
const double LAT_SUL   = -23.58800;   // borda de baixo
const double LON_OESTE = -46.66000;   // borda da esquerda
const double LON_LESTE = -46.65700;   // borda da direita

const int MAPA_X = 4;
const int MAPA_Y = 21;
const int MAPA_L = 288;   // largura
const int MAPA_A = 104;   // altura

// Mapa recebido pelo MQTT: bitmap de 288x104, desenhado em (MAPA_X, MAPA_Y)
const int TAMANHO_MAPA = MAPA_L * MAPA_A / 8;   // 3744 bytes (1 bit por pixel)
uint8_t mapa[TAMANHO_MAPA];
bool temMapa = false;     // false = desenha o mapa simples de exemplo

// ---------- Minha posição (GPS) ----------
double meuLat = 0;
double meuLon = 0;
bool meuGpsValido = false;     // só fica true depois do primeiro fix do GPS
int bateria = 10;              // TODO: ler a bateria pelo ADC quando a PCB estiver pronta
int alertaSOS = 0;             // 1 = eu pedi ajuda (segurar o centro por 3 s)
bool chamando = false;         // eu chamei o grupo para o ponto de encontro
unsigned long inicioChamado = 0;

// O chamado vale por 2 min e depois para sozinho.
bool estouChamando() {
  return chamando && millis() - inicioChamado < TEMPO_CHAMADO;
}

// Valor do campo de alerta que vai no meu pacote (o SOS tem prioridade).
int meuAlerta() {
  if (alertaSOS)       return ALERTA_SOS;
  if (estouChamando()) return ALERTA_REUNIR;
  return ALERTA_NADA;
}

// ---------- Amigos ----------
struct Amigo {
  char nome[16];               // nome na tela (vem do grupo do balcão)
  int id;                      // número da pessoa (ordem na descida)
  double lat;
  double lon;
  bool temPosicao;             // já chegou alguma posição válida
  unsigned long ultimoPacote;  // millis() do último pacote (0 = nunca chegou)
  int bateria;
  int sos;                     // 1 = pediu ajuda
  unsigned long sosDesde;      // millis() de quando o SOS começou
  bool sosDispensado;          // já apertei "ok" neste SOS
  int reunir;                  // 1 = chamou o grupo para o ponto de encontro
  bool reunirDispensado;       // já apertei "ok" neste chamado
};

// ids de exemplo: o aparelho do colega usa o id 1; este aparelho é o 2
const int MAX_AMIGOS = 3;      // a tela Grupo tem espaço para 3 linhas
Amigo amigos[MAX_AMIGOS] = {
  {"João", 1, 0, 0, false, 0, 0, 0, 0, false, 0, false},
  {"Ana",  3, 0, 0, false, 0, 0, 0, 0, false, 0, false},
  {"Leo",  4, 0, 0, false, 0, 0, 0, 0, false, 0, false},
};
int numAmigos = 3;             // muda quando o grupo chega pelo MQTT

int amigoAtual = 0;
int amigoSOS = 0;              // quem pediu ajuda (tela de SOS)
int amigoChamou = 0;           // quem chamou o grupo (tela de chamado)
bool pertoAtivo = false;       // a seta virou alvo ("Chegando")
unsigned long ultimoRedesenho = 0;
unsigned long proximoEnvio = 0;

// ---------- Estado de cada amigo ----------
bool jaRecebeu(int i) {
  return amigos[i].ultimoPacote != 0;
}

bool conectado(int i) {
  // No teste manual, uma unica mensagem MQTTX deve permanecer na tela ate voce
  // atualizar ou limpar a posicao. Nao expirar apos 20 s sem novas mensagens.
  if (MODO_DEMO_MQTT) return amigos[i].temPosicao;
  return jaRecebeu(i) && millis() - amigos[i].ultimoPacote < TEMPO_SEM_SINAL;
}

long idadeAmigo(int i) {   // segundos desde o último pacote
  return (millis() - amigos[i].ultimoPacote) / 1000;
}

// Dá para calcular distância e direção até o amigo?
bool podeCalcular(int i) {
  return meuGpsValido && amigos[i].temPosicao;
}

// ---------- Cálculos de posição ----------
// Distância (metros) e ângulo (graus, 0 = norte) do ponto 1 até o ponto 2.
void rumoEntre(double lat1, double lon1, double lat2, double lon2,
               float &distancia, float &angulo) {
  double dx = (lon2 - lon1) * 111320.0 * cos(lat1 * DEG_TO_RAD);  // leste
  double dy = (lat2 - lat1) * 110540.0;                           // norte
  distancia = sqrt(dx * dx + dy * dy);
  angulo = atan2(dx, dy) * RAD_TO_DEG;
  if (angulo < 0) angulo += 360;
}

void calcularRumo(int i, float &distancia, float &angulo) {
  rumoEntre(meuLat, meuLon, amigos[i].lat, amigos[i].lon, distancia, angulo);
}

const char* nomeDirecao(float angulo) {
  const char* nomes[8] = { "Norte", "Nordeste", "Leste", "Sudeste",
                           "Sul", "Sudoeste", "Oeste", "Noroeste" };
  int setor = (int)((angulo + 22.5) / 45.0) % 8;
  return nomes[setor];
}

void formatarDistancia(char* texto, float d) {
  if (d < 1000)       sprintf(texto, "%d m", (int)(d + 0.5));
  else if (d < 10000) sprintf(texto, "%.1f km", d / 1000.0);
  else                sprintf(texto, "%d km", (int)(d / 1000.0));
}

void formatarIdade(char* texto, long s) {
  if (s < 60)        sprintf(texto, "há %ld s", s);
  else if (s < 3600) sprintf(texto, "há %ld min", s / 60);
  else               sprintf(texto, "há %ld h", s / 3600);
}

// Converte lat/lon em pixel do mapa. Devolve false se estiver fora do festival.
bool paraPixel(double lat, double lon, int &x, int &y) {
  float fx = (lon - LON_OESTE) / (LON_LESTE - LON_OESTE);   // 0 = esquerda, 1 = direita
  float fy = (LAT_NORTE - lat) / (LAT_NORTE - LAT_SUL);     // 0 = topo, 1 = base
  x = MAPA_X + fx * MAPA_L;
  y = MAPA_Y + fy * MAPA_A;

  bool dentro = (fx >= 0 && fx <= 1 && fy >= 0 && fy <= 1);
  x = constrain(x, MAPA_X + 8, MAPA_X + MAPA_L - 8);
  y = constrain(y, MAPA_Y + 8, MAPA_Y + MAPA_A - 8);
  return dentro;
}

// Faz o caminho contrário: um pixel do mapa vira coordenada.
void pixelParaCoord(int x, int y, double &lat, double &lon) {
  lon = LON_OESTE + (double)(x - MAPA_X) / MAPA_L * (LON_LESTE - LON_OESTE);
  lat = LAT_NORTE - (double)(y - MAPA_Y) / MAPA_A * (LAT_NORTE - LAT_SUL);
}

// =============== DEMO: RECEBE DADOS MANUAIS DO MQTTX ===============
// Nao gera posicoes, nao publica MQTT e nao utiliza GPS fisico ou LoRa.
// O MAC impresso no Monitor Serial identifica qual mensagem e minha.
void iniciarDemoMQTT() {
  topicoDemoMQTT = String("/fg/demo/localizador/") + DEMO_GRUPO + "/posicao";
  String nome = "ESP" + idAparelho.substring(idAparelho.length() - 4);
  strlcpy(nomeUsuario, nome.c_str(), sizeof(nomeUsuario));
  meuLat = 0.0;
  meuLon = 0.0;
  meuGpsValido = false; // a propria bolinha so aparece apos MQTTX informar meu MAC
  numAmigos = 0;
  amigoAtual = 0;
  memset(macAmigosDemo, 0, sizeof(macAmigosDemo));
  vinculado = true;
  idGrupo = DEMO_GRUPO;
  nomeGrupo = "Localizador MANUAL";
  Serial.println("[DEMO MANUAL] Nao ha GPS, LoRa ou geracao automatica de posicoes.");
  Serial.println("[DEMO MANUAL] Meu MAC: " + idAparelho);
  Serial.println("[DEMO MANUAL] Publicar JSON pelo MQTTX no topico: " + topicoDemoMQTT);
  Serial.println("[DEMO MANUAL] Envie uma msg com id=MEU_MAC e outra com id=MAC_DO_OUTRO_ESP.");
  Serial.println("[DEMO MANUAL] Imagem do mapa: topico separado evento/mapa (bitmap Base64).");
  Serial.println("[DEMO MANUAL] Atualizacao de bolinhas: reenvie UM JSON por vez no topico de posicao.");
}

// Recebe posicoes MANUAIS do MQTTX para mim ou para os amigos.
void receberPosicaoDemo(const String &conteudo) {
  JsonDocument doc;
  DeserializationError erro = deserializeJson(doc, conteudo);
  if (erro) { Serial.println("[MOCK RX] JSON invalido"); return; }

  const char *grupo = doc["grupo"] | "";
  const char *idOriginal = doc["id"] | "";
  const char *nome = doc["nome"] | "ESP";
  String idNormalizado = String(idOriginal);
  idNormalizado.toUpperCase(); // MQTTX aceita letras minusculas no MAC
  const char *id = idNormalizado.c_str();
  if (strcmp(grupo, DEMO_GRUPO) != 0) {
    Serial.printf("[MOCK RX IGNORADO] grupo='%s' esperado='%s'\n", grupo, DEMO_GRUPO);
    return;
  }
  if (strlen(id) != 12) {
    Serial.printf("[MQTTX IGNORADO] id '%s' precisa ter 12 caracteres hexadecimais (MAC)\n", id);
    return;
  }
  for (int c = 0; c < 12; ++c) {
    if (!((id[c] >= '0' && id[c] <= '9') ||
          (id[c] >= 'A' && id[c] <= 'F'))) {
      Serial.printf("[MQTTX IGNORADO] id '%s' nao e um MAC em hexadecimal\n", id);
      return;
    }
  }
  if (doc["lat"].isNull() || doc["lon"].isNull()) {
    Serial.println("[MOCK RX IGNORADO] faltou lat/lon");
    return;
  }

  double lat = doc["lat"].as<double>();
  double lon = doc["lon"].as<double>();
  if (!isfinite(lat) || !isfinite(lon) ||
      lat > LAT_NORTE || lat < LAT_SUL || lon < LON_OESTE || lon > LON_LESTE) {
    Serial.printf("[MQTTX IGNORADO] Fora do mapa lat=%.6f lon=%.6f\n", lat, lon);
    return;
  }

  // Todos os dispositivos recebem TODAS as mensagens do mesmo topico.
  // Apenas o ESP com este MAC trata a coordenada como sua propria.
  if (idAparelho.equals(id)) {
    meuLat = lat;
    meuLon = lon;
    meuGpsValido = true;
    strlcpy(nomeUsuario, nome, sizeof(nomeUsuario));
    ultimaMensagemPropriaRecebida = max(millis(), 1UL);
    telaDemoPendente = true;
    Serial.printf("[MQTTX EU] %s (%s): %.6f, %.6f -> minha bolinha\n",
                  nomeUsuario, id, meuLat, meuLon);
    return;
  }

  int indice = -1;
  for (int i = 0; i < numAmigos; ++i) {
    if (strcmp(macAmigosDemo[i], id) == 0) { indice = i; break; }
  }
  if (indice < 0) {
    if (numAmigos < MAX_AMIGOS) {
      indice = numAmigos++;
    } else {
      // Substitui uma entrada apenas se ela nao possui mais posicao.
      for (int i = 0; i < numAmigos; ++i) {
        if (!conectado(i)) { indice = i; break; }
      }
      if (indice < 0) { Serial.println("[MOCK RX] Limite de 3 amigos"); return; }
    }
    amigos[indice] = {};
    strlcpy(macAmigosDemo[indice], id, sizeof(macAmigosDemo[indice]));
    amigos[indice].id = indice + 2; // ID local de interface, NAO ID do LoRa
    strlcpy(amigos[indice].nome, nome, sizeof(amigos[indice].nome));
    amigoAtual = 0;
  }

  Amigo &a = amigos[indice];
  strlcpy(a.nome, nome, sizeof(a.nome)); // atualiza nome se o MQTTX mudar
  a.lat = lat; a.lon = lon;
  a.temPosicao = true;
  a.ultimoPacote = max(millis(), 1UL);
  a.bateria = doc["bateria"] | 90;
  int flag = doc["flag"] | 0;
  int novoSOS = flag == ALERTA_SOS ? 1 : 0;
  int novoReunir = flag == ALERTA_REUNIR ? 1 : 0;
  if (novoSOS && !a.sos) {
    a.sosDesde = millis(); a.sosDispensado = false;
  }
  if (novoReunir && !a.reunir) a.reunirDispensado = false;
  a.sos = novoSOS;
  a.reunir = novoReunir;
  telaDemoPendente = true;
  ultimaMensagemOutroRecebida = millis();
  contadorMensagensOutros++;
  Serial.printf("[MOCK RX OUTRO ESP] %s (%s): %.6f, %.6f | amigos=%d\n",
                a.nome, id, lat, lon, numAmigos);
}

// ---------- Ponto de encontro (Reunir) ----------
// Escolhido pelo grupo antes de receber os aparelhos, então é constante.
// A posição é dada no desenho do mapa, em pixels: assim, se a área do festival
// mudar (LAT_NORTE...), o ponto continua no lugar certo.
// Outros lugares do mapa: Bar (31, 68), WC (265, 68), Balcão (148, 120).
const char* PONTO_NOME = "Palco";
const int   PONTO_X    = 148;
const int   PONTO_Y    = 40;

// ---------- Chegando ----------
// Liga o "perto" abaixo de 20 m e só desliga acima de 30 m.
bool atualizarPerto(float distancia) {
  if (distancia < DIST_PERTO_ENTRA)     pertoAtivo = true;
  else if (distancia > DIST_PERTO_SAI)  pertoAtivo = false;
  return pertoAtivo;
}

// ---------- Nomes sem sobreposição ----------
struct Caixa { int x, y, l, a; };

bool sobrepoe(Caixa c1, Caixa c2) {
  return c1.x < c2.x + c2.l && c2.x < c1.x + c1.l &&
         c1.y < c2.y + c2.a && c2.y < c1.y + c1.a;
}

Caixa ocupados[10];
int numOcupados = 0;

void ocupar(int x, int y, int l, int a) {
  if (numOcupados < 10) {
    ocupados[numOcupados] = { x, y, l, a };
    numOcupados++;
  }
}

bool estaLivre(Caixa c) {
  for (int i = 0; i < numOcupados; i++) {
    if (sobrepoe(c, ocupados[i])) return false;
  }
  return true;
}

void escreverNome(const char* nome, int mx, int my) {
  // Fonte menor para os rotulos do mapa; nao muda as demais telas.
  fontes.setFont(u8g2_font_5x7_tf);
  fontes.setFontMode(1);
  int l = fontes.getUTF8Width(nome);
  int a = 8;

  // Preferir acima da bolinha, depois abaixo, direita e esquerda.
  // Se houver conflito com outra bolinha/nome, tenta outra posicao.
  int cx[4] = { mx - l / 2, mx - l / 2, mx + 8, mx - 8 - l };
  int cy[4] = { my - 8 - a, my + 8, my - 5, my - 5 };

  Caixa escolhida;
  for (int i = 0; i < 4; i++) {
    Caixa c = { cx[i], cy[i], l, a };
    c.x = constrain(c.x, MAPA_X + 2, MAPA_X + MAPA_L - 2 - l);
    c.y = constrain(c.y, MAPA_Y + 2, MAPA_Y + MAPA_A - 2 - a);

    if (i == 0) escolhida = c;
    if (estaLivre(c)) {
      escolhida = c;
      break;
    }
  }

  fontes.setCursor(escolhida.x, escolhida.y + 7);
  fontes.print(nome);
  ocupar(escolhida.x, escolhida.y, escolhida.l, escolhida.a);
}

// ---------- Partes comuns ----------
void desenharPaginas() {
  for (int i = 0; i < NUM_TELAS; i++) {
    int x = 248 + i * 10;
    if (i == telaAtual) tela.fillCircle(x, 8, 3, GxEPD_BLACK);
    else                tela.drawCircle(x, 8, 3, GxEPD_BLACK);
  }
}

void desenharCabecalho(const char* titulo) {
  tela.fillRect(0, 0, 296, 21, GxEPD_WHITE);
  fontes.setFont(u8g2_font_helvB12_te);
  fontes.setFontMode(1);
  fontes.setCursor(4, 14);
  fontes.print(titulo);
  tela.drawLine(0, 17, 296, 17, GxEPD_BLACK);

  // Modo demonstracao usa coordenadas ficticias, nao um GPS real.
  if (MODO_DEMO_MQTT) {
    fontes.setFont(u8g2_font_helvR10_te);
    fontes.setFontMode(1);
    fontes.setCursor(152, 13);
    fontes.print("MOCK");
  } else if (!meuGpsValido) {
    fontes.setFont(u8g2_font_helvR10_te);
    fontes.setFontMode(1);
    fontes.setCursor(150, 13);
    fontes.print("sem GPS");
  }

  if (ehAlerta(telaAtual)) {
    // os alertas não têm bolinhas de página: no lugar delas, a dica do botão
    fontes.setFont(u8g2_font_helvB12_te);
    fontes.setFontMode(1);
    fontes.setCursor(212, 14);
    fontes.print("Centro: ok");
  }
  else {
    // aviso de que EU pedi ajuda
    if (alertaSOS) {
      fontes.setFont(u8g2_font_helvB12_te);
      fontes.setFontMode(1);
      fontes.setCursor(208, 14);
      fontes.print("SOS");
    }
    desenharPaginas();
  }
}

void desenharSeta(int cx, int cy, float angulo) {
  float a = angulo * DEG_TO_RAD;
  float c = cos(a), s = sin(a);
  float px[7] = {  0, -11, 11,  -4,  4,   4,  -4 };
  float py[7] = { 24,   4,  4,   4,  4, -18, -18 };
  int x[7], y[7];
  for (int i = 0; i < 7; i++) {
    x[i] = cx + px[i] * c + py[i] * s;
    y[i] = cy + px[i] * s - py[i] * c;
  }
  tela.fillTriangle(x[0], y[0], x[1], y[1], x[2], y[2], GxEPD_BLACK);
  tela.fillTriangle(x[3], y[3], x[4], y[4], x[5], y[5], GxEPD_BLACK);
  tela.fillTriangle(x[3], y[3], x[5], y[5], x[6], y[6], GxEPD_BLACK);
}

// ---------- Tela 1: Início ----------
void desenharInicio() {
  if (!vinculado) {
    char textoQR[24];
    snprintf(textoQR, sizeof(textoQR), "fg/%s", idAparelho.c_str());

    qrcode.setScale(4);
    qrcode.draw(textoQR, 0, 15);

    for (int i = 0; i < 6; i++) {
      int x = 106 + i * 30;
      tela.drawRect(x, 30, 26, 36, GxEPD_BLACK);
      tela.drawRect(x + 1, 31, 24, 34, GxEPD_BLACK);

      char digito[2] = { codigoVinculo[i], '\0' };
      fontes.setFont(u8g2_font_helvB24_te);
      fontes.setFontMode(1);
      fontes.setCursor(x + 4, 60);
      fontes.print(digito);
    }

    fontes.setFont(u8g2_font_helvB12_te);
    fontes.setFontMode(1);
    fontes.setCursor(106, 86);
    fontes.print("Escaneie ou digite");
    fontes.setCursor(106, 102);
    fontes.print("o código no balcão");

    char texto[40];
    snprintf(texto, sizeof(texto), "Aparelho %.12s", idAparelho.c_str());
    fontes.setFont(u8g2_font_helvR10_te);
    fontes.setFontMode(1);
    fontes.setCursor(106, 120);
    fontes.print(texto);
  }
  else {
    char ola[24];
    sprintf(ola, "Olá, %s!", nomeUsuario);
    fontes.setFont(u8g2_font_helvB24_te);
    fontes.setFontMode(1);
    fontes.setCursor(85, 66);
    fontes.print(ola);

    fontes.setFont(u8g2_font_helvB12_te);
    fontes.setFontMode(1);
    fontes.setCursor(50, 94);
    fontes.print("Aparelho vinculado ao grupo");

    fontes.setFont(u8g2_font_helvR10_te);
    fontes.setFontMode(1);
    fontes.setCursor(60, 120);
    fontes.print("Use o joystick para navegar");
  }

  desenharCabecalho("INÍCIO");
}

// ---------- Tela 2: Grupo ----------
void desenharGrupo() {
  char texto[32];
  char valor[16];
  if (MODO_DEMO_MQTT && numAmigos == 0) {
    fontes.setFont(u8g2_font_helvB12_te);
    fontes.setCursor(18, 66);
    if (WiFi.status() != WL_CONNECTED)
      fontes.print("WiFi desconectado");
    else if (!mqtt.connected())
      fontes.print("MQTT desconectado");
    else if (!mqttAssinaturaOK)
      fontes.print("Falha ao assinar MQTT");
    else
      fontes.print("Aguardando outro ESP...");
  }

  for (int i = 0; i < numAmigos; i++) {
    int y0 = 22 + i * 30;

    if (i == amigoAtual) {
      tela.drawRect(4, y0 + 1, 288, 28, GxEPD_BLACK);
      tela.drawRect(5, y0 + 2, 286, 26, GxEPD_BLACK);
    }

    if (conectado(i)) tela.fillCircle(16, y0 + 15, 4, GxEPD_BLACK);
    else              tela.drawCircle(16, y0 + 15, 4, GxEPD_BLACK);

    fontes.setFont(u8g2_font_helvB14_te);
    fontes.setFontMode(1);
    fontes.setCursor(28, y0 + 21);
    fontes.print(amigos[i].nome);

    // estado, do pior para o melhor caso
    if (!jaRecebeu(i)) {
      sprintf(texto, "aguardando sinal");
    } else if (!conectado(i)) {
      formatarIdade(valor, idadeAmigo(i));
      sprintf(texto, "sem sinal · %s", valor);
    } else if (!podeCalcular(i)) {
      sprintf(texto, "conectado · sem GPS");
    } else {
      float distancia, angulo;
      calcularRumo(i, distancia, angulo);
      if (distancia < 10) {
        sprintf(texto, "conectado · com você");
      } else {
        formatarDistancia(valor, distancia);
        sprintf(texto, "conectado · %s", valor);
      }
    }
    fontes.setFont(u8g2_font_helvB12_te);
    fontes.setFontMode(1);
    fontes.setCursor(100, y0 + 20);
    fontes.print(texto);
  }

  fontes.setFont(u8g2_font_helvR10_te);
  fontes.setFontMode(1);
  fontes.setCursor(8, 124);
  fontes.print("Centro: abrir bússola do amigo");

  desenharCabecalho("SEU GRUPO");
}

// ---------- Tela 3: Mapa ----------
void desenharMapa() {
  if (temMapa) {
    // mapa que chegou pelo MQTT (já tem as bordas, o palco, o bar...)
    tela.drawBitmap(MAPA_X, MAPA_Y, mapa, MAPA_L, MAPA_A, GxEPD_BLACK);
  }
  else {
    // ainda não chegou: mapa simples de exemplo
    tela.drawRect(MAPA_X, MAPA_Y, MAPA_L, MAPA_A, GxEPD_BLACK);
    tela.fillRect(128, 123, 40, 3, GxEPD_WHITE);

    tela.fillCircle(148, 21, 30, GxEPD_BLACK);

    fontes.setFont(u8g2_font_helvR10_te);
    fontes.setFontMode(1);
    tela.drawRect(14, 40, 34, 56, GxEPD_BLACK);
    fontes.setCursor(19, 73);
    fontes.print("Bar");

    tela.drawRect(248, 40, 34, 56, GxEPD_BLACK);
    fontes.setCursor(253, 73);
    fontes.print("WC");
  }

  numOcupados = 0;

  // só aparece no mapa quem tem posição e está dentro da área
  int ax[MAX_AMIGOS], ay[MAX_AMIGOS];
  bool noMapa[MAX_AMIGOS];
  for (int i = 0; i < numAmigos; i++) {
    noMapa[i] = amigos[i].temPosicao &&
                paraPixel(amigos[i].lat, amigos[i].lon, ax[i], ay[i]);
    if (noMapa[i]) ocupar(ax[i] - 5, ay[i] - 5, 11, 11);
  }
  int mx, my;
  bool euNoMapa = meuGpsValido && paraPixel(meuLat, meuLon, mx, my);
  if (euNoMapa) ocupar(mx - 8, my - 8, 17, 17);

  for (int i = 0; i < numAmigos; i++) {
    if (!noMapa[i]) continue;
    tela.drawCircle(ax[i], ay[i], 4, GxEPD_BLACK);
    tela.drawCircle(ax[i], ay[i], 3, GxEPD_BLACK);
  }

  if (euNoMapa) {
    tela.fillCircle(mx, my, 9, GxEPD_WHITE);
    tela.drawCircle(mx, my, 7, GxEPD_BLACK);
    tela.fillCircle(mx, my, 4, GxEPD_BLACK);
  }

  for (int i = 0; i < numAmigos; i++) {
    if (noMapa[i]) escreverNome(amigos[i].nome, ax[i], ay[i]);
  }

  desenharCabecalho("MAPA");
}

// ---------- Layout comum de Bússola, Reunir e SOS ----------
// Círculo à esquerda (seta, alvo ou vazio) e textos à direita.
//   temDados: dá para calcular a distância (senão mostra "-- m")
//   perto:    troca a seta pelo alvo e a distância por "Perto!"
//   total:    quantos itens dá para trocar com cima/baixo (0 = sem setinhas)
void desenharNavegacao(const char* nome, bool temDados, bool perto,
                       float distancia, float angulo,
                       const char* textoBaixo, const char* textoDireita, int xDireita,
                       int indice, int total) {
  char texto[32];

  // círculo da bússola, marcas dos pontos cardeais e N
  tela.drawCircle(52, 74, 36, GxEPD_BLACK);
  tela.drawCircle(52, 74, 35, GxEPD_BLACK);
  tela.fillRect(51, 38, 2, 6, GxEPD_BLACK);
  tela.fillRect(82, 73, 6, 2, GxEPD_BLACK);
  tela.fillRect(51, 104, 2, 6, GxEPD_BLACK);
  tela.fillRect(16, 73, 6, 2, GxEPD_BLACK);

  // A letra N não depende do GPS nem de calibração prévia.
  fontes.setFont(u8g2_font_helvB12_te);
  fontes.setFontMode(1);
  if (bussolaPronta()) {
    float radNorte = (360.0f - azimuteUsuario) * DEG_TO_RAD;
    int nx = 52 + (int)(42.0f * sin(radNorte)) - 4;
    int ny = 74 - (int)(42.0f * cos(radNorte)) + 4;
    fontes.setCursor(nx, ny);
    fontes.print("N");
  } else {
    // Sem leitura do magnetometro: mostrar falha REAL, nao norte falso.
    fontes.setCursor(33, 36);
    fontes.print("MAG");
  }

  // nome do amigo ou do ponto
  fontes.setFont(u8g2_font_helvB14_te);
  fontes.setFontMode(1);
  fontes.setCursor(108, 42);
  fontes.print(nome);

  // centro do círculo + texto grande
  if (!temDados) {
    sprintf(texto, "-- m");
  }
  else if (perto) {
    tela.drawCircle(52, 74, 18, GxEPD_BLACK);   // alvo
    tela.drawCircle(52, 74, 17, GxEPD_BLACK);
    tela.drawCircle(52, 74, 9, GxEPD_BLACK);
    tela.drawCircle(52, 74, 8, GxEPD_BLACK);
    tela.fillCircle(52, 74, 3, GxEPD_BLACK);
    sprintf(texto, "Perto!");
  }
  else {
    // Sem magnetometro, mantém a seta geográfica relativa antiga.
    float anguloRelativo = bussolaPronta() ? (angulo - azimuteUsuario) : angulo;
    while (anguloRelativo < 0.0f) anguloRelativo += 360.0f;
    while (anguloRelativo >= 360.0f) anguloRelativo -= 360.0f;
    desenharSeta(52, 74, anguloRelativo);
    formatarDistancia(texto, distancia);
  }
  fontes.setFont(u8g2_font_helvB24_te);
  fontes.setFontMode(1);
  fontes.setCursor(108, 78);
  fontes.print(texto);

  tela.drawLine(108, 88, 262, 88, GxEPD_BLACK);

  // linha de baixo: texto à esquerda e (opcional) à direita
  fontes.setFont(u8g2_font_helvB12_te);
  fontes.setFontMode(1);
  fontes.setCursor(108, 108);
  fontes.print(textoBaixo);
  if (textoDireita != NULL) {
    fontes.setCursor(xDireita, 108);
    fontes.print(textoDireita);
  }

  // trocar com cima/baixo + contador
  if (total > 0) {
    tela.fillTriangle(282, 25, 278, 33, 286, 34, GxEPD_BLACK);
    sprintf(texto, "%d/%d", indice + 1, total);
    fontes.setCursor(271, 78);
    fontes.print(texto);
    tela.fillTriangle(282, 121, 278, 113, 286, 112, GxEPD_BLACK);
  }
}

// ---------- Tela 4: Bússola ----------
void desenharBussola() {
  if (MODO_DEMO_MQTT && numAmigos == 0) {
    desenharNavegacao("Aguardando MQTT", false, false, 0, 0,
                      "sem amigos", NULL, 0, 0, 0);
    desenharCabecalho("BUSSOLA");
    return;
  }
  Amigo a = amigos[amigoAtual];

  bool temDados = podeCalcular(amigoAtual);
  float distancia = 0, angulo = 0;
  if (temDados) calcularRumo(amigoAtual, distancia, angulo);
  bool perto = temDados && atualizarPerto(distancia);

  char idade[20];
  if (jaRecebeu(amigoAtual)) formatarIdade(idade, idadeAmigo(amigoAtual));
  else                       sprintf(idade, "sem sinal");

  const char* baixo;
  if (!temDados)  baixo = !meuGpsValido ? "sem GPS" : "sem pos.";
  else if (perto) baixo = "olhe em volta";
  else            baixo = nomeDirecao(angulo);

  // perto, o "olhe em volta" é longo: o tempo sai para não encostar
  desenharNavegacao(a.nome, temDados, perto, distancia, angulo,
                    baixo, perto ? NULL : idade, 200, amigoAtual, numAmigos);

  desenharCabecalho("BÚSSOLA");
}

// ---------- Tela 5: Reunir ----------
void desenharReunir() {
  double lat, lon;
  pixelParaCoord(PONTO_X, PONTO_Y, lat, lon);

  bool temDados = meuGpsValido;
  float distancia = 0, angulo = 0;
  if (temDados) rumoEntre(meuLat, meuLon, lat, lon, distancia, angulo);
  bool perto = temDados && atualizarPerto(distancia);

  const char* baixo;
  if (!temDados)  baixo = "sem GPS";
  else if (perto) baixo = "você chegou";
  else            baixo = nomeDirecao(angulo);

  desenharNavegacao(PONTO_NOME, temDados, perto, distancia, angulo,
                    baixo, NULL, 0, 0, 0);   // 0 = sem setinhas de troca

  // dica do centro: chamar o grupo (ou aviso de que já está chamando)
  fontes.setFont(u8g2_font_helvR10_te);
  fontes.setFontMode(1);
  fontes.setCursor(108, 125);
  fontes.print(estouChamando() ? "Chamando o grupo..." : "Centro: chamar o grupo");

  desenharCabecalho("REUNIR");
}

// ---------- Alerta: SOS ----------
void desenharSOS() {
  Amigo a = amigos[amigoSOS];

  bool temDados = podeCalcular(amigoSOS);
  float distancia = 0, angulo = 0;
  if (temDados) calcularRumo(amigoSOS, distancia, angulo);
  bool perto = temDados && atualizarPerto(distancia);

  char idade[20];
  formatarIdade(idade, idadeAmigo(amigoSOS));

  desenharNavegacao(a.nome, temDados, perto, distancia, angulo,
                    "pediu ajuda", idade, 212, 0, 0);

  desenharCabecalho("SOS");
}

// ---------- Alerta: chamado para reunir ----------
// Mostra quem chamou e aponta para o ponto de encontro.
void desenharChamado() {
  double lat, lon;
  pixelParaCoord(PONTO_X, PONTO_Y, lat, lon);

  bool temDados = meuGpsValido;
  float distancia = 0, angulo = 0;
  if (temDados) rumoEntre(meuLat, meuLon, lat, lon, distancia, angulo);
  bool perto = temDados && atualizarPerto(distancia);

  char titulo[32];
  sprintf(titulo, "%s chamou", amigos[amigoChamou].nome);

  char baixo[40];
  if (!temDados)  sprintf(baixo, "%s · sem GPS", PONTO_NOME);
  else if (perto) sprintf(baixo, "%s · você chegou", PONTO_NOME);
  else            sprintf(baixo, "%s · %s", PONTO_NOME, nomeDirecao(angulo));

  desenharNavegacao(titulo, temDados, perto, distancia, angulo,
                    baixo, NULL, 0, 0, 0);

  desenharCabecalho("CHAMADO");
}

// ---------- Desenha a tela atual ----------
void atualizarTela() {
  tela.fillScreen(GxEPD_WHITE);
  if      (telaAtual == TELA_INICIO)  desenharInicio();
  else if (telaAtual == TELA_GRUPO)   desenharGrupo();
  else if (telaAtual == TELA_MAPA)    desenharMapa();
  else if (telaAtual == TELA_BUSSOLA) desenharBussola();
  else if (telaAtual == TELA_REUNIR)  desenharReunir();
  else if (telaAtual == TELA_SOS)     desenharSOS();
  else                                desenharChamado();
  tela.display(false);   // SEMPRE CHAMAR NO FINAL!
  ultimoRedesenho = millis();
}

// ---------- Descida (downlink) em bytes ----------
// Lê o byte número "posicao" de um texto em hexadecimal ("64C8" -> 0x64, 0xC8).
int lerByteHex(String hex, int posicao) {
  String par = hex.substring(posicao * 2, posicao * 2 + 2);
  return (int)strtol(par.c_str(), NULL, 16);
}

// Converte a distância até o ponto (0,0) do mapa (canto noroeste) em coordenada.
//   y: metros para o sul    x: metros para o leste
// É a conta de calcularRumo() ao contrário: metros -> graus.
void deslocamentoParaCoord(int x, int y, double &lat, double &lon) {
  double metrosLeste = x * METROS_POR_UNIDADE;
  double metrosSul   = y * METROS_POR_UNIDADE;
  lat = LAT_NORTE - metrosSul / 110540.0;
  lon = LON_OESTE + metrosLeste / (111320.0 * cos(LAT_NORTE * DEG_TO_RAD));
}

// Atualiza o amigo com esse id (posição e alerta).
void atualizarAmigo(int id, bool temGps, double lat, double lon, int alerta) {
  int i = 0;
  while (i < numAmigos && amigos[i].id != id) i++;
  if (i == numAmigos) {
    Serial.printf("[DESCIDA] id %d não está na lista de amigos\n", id);
    return;
  }

  amigos[i].ultimoPacote = max(millis(), 1UL);   // 0 é reservado para "nunca recebeu"
  if (temGps) {
    amigos[i].lat = lat;
    amigos[i].lon = lon;
    amigos[i].temPosicao = true;
  }

  // alerta: 0 = nada, 1 = SOS, 2 = reunir
  int novoSos    = (alerta == ALERTA_SOS)    ? 1 : 0;
  int novoReunir = (alerta == ALERTA_REUNIR) ? 1 : 0;

  // SOS: guarda quando começou; um SOS novo volta a ser mostrado
  if (novoSos == 1 && amigos[i].sos == 0) {
    amigos[i].sosDesde = millis();
    amigos[i].sosDispensado = false;
    Serial.println(String("[SOS] ") + amigos[i].nome + " pediu ajuda");
  }
  amigos[i].sos = novoSos;

  // Reunir: um chamado novo volta a ser mostrado
  if (novoReunir == 1 && amigos[i].reunir == 0) {
    amigos[i].reunirDispensado = false;
    Serial.println(String("[REUNIR] ") + amigos[i].nome + " chamou o grupo");
  }
  amigos[i].reunir = novoReunir;

  Serial.printf("[DESCIDA] %s %s\n", amigos[i].nome, temGps ? "atualizado" : "sem posição");
}

// Lê todos os blocos da descida: 1º bloco = id 1, 2º = id 2, e assim por diante.
void processarDescida(String hex) {
  hex.trim();
  hex.replace(" ", "");
  int totalBytes = hex.length() / 2;
  int totalPessoas = totalBytes / BYTES_POR_PESSOA;

  // tamanho que não fecha em blocos de 3: o servidor pode estar no formato antigo
  if (totalBytes % BYTES_POR_PESSOA != 0) {
    Serial.printf("[DESCIDA] %d bytes não fecham em blocos de %d: confira o formato\n",
                  totalBytes, BYTES_POR_PESSOA);
  }

  for (int k = 0; k < totalPessoas; k++) {
    int id = k + 1;
    if (id == MEU_ID) continue;                 // o meu bloco: já sei onde estou

    int inicio = k * BYTES_POR_PESSOA;
    int y = lerByteHex(hex, inicio);            // como no código do colega: Y primeiro
    int x = lerByteHex(hex, inicio + 1);
    int alerta = (BYTES_POR_PESSOA >= 3) ? lerByteHex(hex, inicio + 2) : ALERTA_NADA;

    bool temGps = !(x == VALOR_SEM_POSICAO && y == VALOR_SEM_POSICAO);
    double lat = 0, lon = 0;
    if (temGps) deslocamentoParaCoord(x, y, lat, lon);

    atualizarAmigo(id, temGps, lat, lon, alerta);
  }
}

// Trata uma linha do módulo LoRa: "RX:<porta>:<dados>" ou um aviso qualquer.
void processarRespostaLora(String resposta) {
  if (resposta.startsWith("RX:")) {
    int p1 = resposta.indexOf(':');
    int p2 = resposta.indexOf(':', p1 + 1);
    if (p2 < 0) {
      Serial.println("[LORA RX] formato inesperado: " + resposta);
      return;
    }
    int p3 = resposta.indexOf(':', p2 + 1);       // se vier mais algum campo depois
    if (p3 < 0) p3 = resposta.length();
    String hex = resposta.substring(p2 + 1, p3);
    Serial.println("[LORA RX] " + hex);
    processarDescida(hex);
  }
  else {
    Serial.println("[STATUS LORA] " + resposta);   // outros avisos do módulo
  }
}

// ---------- Grupo e mapa pelo MQTT (código do colega) ----------
// Coloca uma pessoa do grupo na lista nova (ou guarda o meu nome, se for eu).
void adicionarPessoa(Amigo lista[], int &n, int id, const char* nome) {
  if (id <= 0) return;

  char primeiroNome[16];
  strlcpy(primeiroNome, nome, sizeof(primeiroNome));

  char* espaco = strchr(primeiroNome, ' ');
  if (espaco != nullptr) {
    *espaco = '\0';
  }

  if (id == MEU_ID) {
    strlcpy(nomeUsuario, primeiroNome, sizeof(nomeUsuario));
    return;
  }

  for (int i = 0; i < n; i++) {
    if (lista[i].id == id) return;
  }

  if (n >= MAX_AMIGOS) {
    Serial.printf("[GRUPO] sem espaço para %s\n", primeiroNome);
    return;
  }

  lista[n] = {};
  strlcpy(lista[n].nome, primeiroNome, sizeof(lista[n].nome));
  lista[n].id = id;
  n++;
}

// JSON do balcão:
// {"grupo":..., "nome_grupo":..., "dono":{"id":1,"nome":"João"},
//  "membros":[{"id":2,"nome":"Clara"}, {"id":3,"nome":"Ana"}]}
// Devolve true se o grupo foi aceito.
bool processarGrupo(String conteudo) {
  JsonDocument dados;
  if (deserializeJson(dados, conteudo)) {
    Serial.println("[GRUPO] erro ao ler o JSON");
    return false;
  }

  const char* nome = dados["dono"]["nome"] | "";

  strlcpy(nomeUsuario, nome, sizeof(nomeUsuario));

  char* espaco = strchr(nomeUsuario, ' ');
  if (espaco != nullptr) {
      *espaco = '\0';
  }

  Amigo novos[MAX_AMIGOS];
  int n = 0;
  adicionarPessoa(novos, n, dados["dono"]["id"] | 0, dados["dono"]["nome"] | "");
  JsonArray membros = dados["membros"];
  for (JsonObject m : membros) {
    adicionarPessoa(novos, n, m["id"] | 0, m["nome"] | "");
  }

  if (n == 0) {
    Serial.println("[GRUPO] nenhum amigo no grupo: mantive a lista antiga");
    return false;
  }

  for (int i = 0; i < n; i++) amigos[i] = novos[i];
  numAmigos = n;
  amigoAtual = 0;
  idGrupo   = dados["grupo"].as<String>();
  nomeGrupo = dados["nome_grupo"].as<String>();
  vinculado = true;

  Serial.println("[GRUPO] " + nomeGrupo + " (" + idGrupo + "), eu: " + nomeUsuario);
  for (int i = 0; i < numAmigos; i++) {
    Serial.printf("[GRUPO] amigo %s | id %d\n", amigos[i].nome, amigos[i].id);
  }
  return true;
}

// Mapa em base64 -> bytes do bitmap.
void processarMapa(String &conteudo) {
  Serial.println("[MAPA] Iniciando processamento...");
  Serial.printf("[MAPA] Base64 recebido: %d caracteres\n", conteudo.length());

  size_t tamanho = 0;

  int resultado = mbedtls_base64_decode(
    mapa,
    TAMANHO_MAPA,
    &tamanho,
    (const unsigned char*)conteudo.c_str(),
    conteudo.length()
  );

  if (resultado != 0 || tamanho != TAMANHO_MAPA) {
    Serial.println("[MAPA] ERRO: tamanho ou formato incompatível!");
    return;
  }

  temMapa = true;
  preferencias.putBytes("mapa", mapa, TAMANHO_MAPA);

  // IMPORTANTE: esta funcao roda dentro do callback de MQTT.
  // O e-paper eh lento; redesenhamos fora do callback, no loop(), para
  // nao interromper o processamento das mensagens do broker.
  if (MODO_DEMO_MQTT) {
    telaDemoPendente = true;
    Serial.println("[MAPA] Bitmap recebido e salvo. Redesenho agendado no loop.");
  } else if (telaAtual == TELA_MAPA) {
    atualizarTela();
  } else {
    Serial.println("[MAPA] Mapa salvo. Abra a tela MAPA para visualizar.");
  }
}

void recebeuMensagem(String &topico, String &conteudo) {
  // DEMO: todas as placas apenas ASSINAM o mesmo topico, identificadas pelo MAC.
  if (MODO_DEMO_MQTT && topico == topicoDemoMQTT) {
    contadorMensagensRX++;
    Serial.printf("[MQTT RECEBEU] #%lu | topico correto | %u bytes\n",
                  contadorMensagensRX, (unsigned int)conteudo.length());
    receberPosicaoDemo(conteudo);
    return;
  }
  if (MODO_DEMO_MQTT && topico != "evento/mapa") {
    Serial.println("[MQTT RECEBEU OUTRO TOPICO] " + topico);
  }
  // A imagem de fundo do mapa continua podendo chegar por MQTT.
  if (MODO_DEMO_MQTT && topico != "evento/mapa") return;

  Serial.println("[MQTT] mensagem em " + topico);
  String topicoAparelho = "/fg/" + idAparelho;

  // o "+" só vale no subscribe: aqui o tópico chega com o nome inteiro
  if (topico == topicoAparelho) {
    if (processarGrupo(conteudo)) {
      preferencias.putString("grupoJson", conteudo);
      if (!ehAlerta(telaAtual)) atualizarTela();   // "Olá, <nome>!" e lista nova
    }
  }
  else if (topico == "evento/mapa") {
    Serial.println("[MQTT] MAPAAAA Chegou");
    processarMapa(conteudo);
    Serial.println("[MQTT] MAPAAAA feito");
  }
}

// Chamada no loop. Diferente do código original, NÃO fica esperando a rede:
// no evento quase não tem Wi-Fi, e a tela, o joystick e o LoRa não podem travar.
// Node-RED utiliza TLS/8883. A demo tenta TLS primeiro e, se falhar,
// tenta MQTT simples/1883 na reconexao seguinte. Assim sabemos exatamente
// qual transporte o broker aceitou. setInsecure() e APENAS PARA DEMONSTRACAO:
// em producao use um certificado CA valido em vez de desativar a verificacao.
void configurarTransporteMQTT(bool usarTLS) {
  mqttUsandoTLS = usarTLS;
  if (usarTLS) {
    conexaoTLS.setInsecure();
    mqtt.begin(MQTT_SERVIDOR, 8883, conexaoTLS);
  } else {
    mqtt.begin(MQTT_SERVIDOR, 1883, conexao);
  }
  mqtt.onMessage(recebeuMensagem);
  mqtt.setKeepAlive(60);
  mqtt.setTimeout(5000);
}

void manterRede() {
  if (WiFi.status() != WL_CONNECTED) {
    mqttAssinaturaOK = false;
    if (millis() - ultimoLogRede >= 10000UL) {
      ultimoLogRede = millis();
      Serial.printf("[REDE] WiFi desconectado! SSID=%s status=%d\n",
                    WIFI_NOME, (int)WiFi.status());
    }
    return;
  }

  if (mqtt.connected()) {
    if (!mqtt.loop()) {
      Serial.printf("[MQTT] loop falhou: lastError=%d returnCode=%d\n",
                    (int)mqtt.lastError(), (int)mqtt.returnCode());
    }
    return;
  }

  mqttAssinaturaOK = false;
  if (millis() - ultimaTentativaRede < INTERVALO_REDE) return;
  ultimaTentativaRede = millis();

  // Alterna automaticamente: 8883 com TLS, depois 1883 sem TLS.
  bool usarTLS = (tentativasBroker % 2U == 0U);
  tentativasBroker++;
  configurarTransporteMQTT(usarTLS);
  Serial.printf("[REDE] WiFi OK IP=%s RSSI=%d dBm MAC=%s\n",
                WiFi.localIP().toString().c_str(), WiFi.RSSI(), idAparelho.c_str());
  Serial.printf("[MQTT] tentando %s:%d | TLS=%d | ClientID=%s\n",
                MQTT_SERVIDOR, usarTLS ? 8883 : 1883,
                usarTLS ? 1 : 0, idAparelho.c_str());

  if (!mqtt.connect(idAparelho.c_str(), MQTT_USUARIO, MQTT_SENHA)) {
    Serial.printf("[MQTT ERRO] conexao recusada/falhou: lastError=%d returnCode=%d\n",
                  (int)mqtt.lastError(), (int)mqtt.returnCode());
    return;
  }
  Serial.println("[MQTT] CONECTADO: " + String(usarTLS ? "TLS 8883" : "TCP 1883"));

  if (MODO_DEMO_MQTT) {
    mqttAssinaturaOK = mqtt.subscribe(topicoDemoMQTT.c_str(), 1);
    Serial.printf("[MQTT SUBSCRIBE] %s => %s\n", topicoDemoMQTT.c_str(),
                  mqttAssinaturaOK ? "OK" : "FALHOU");
    if (!mqttAssinaturaOK) {
      Serial.printf("[MQTT ERRO] subscribe: lastError=%d returnCode=%d\n",
                    (int)mqtt.lastError(), (int)mqtt.returnCode());
      mqtt.disconnect();
      return;
    }
    // MANTER O MAPA ORIGINAL: o bitmap do evento chega separadamente
    // pelo topico evento/mapa, enquanto os JSONs posicionam as bolinhas.
    bool inscricaoMapa = mqtt.subscribe("evento/mapa", 0);
    Serial.printf("[MQTT SUBSCRIBE MAPA] evento/mapa => %s\n",
                  inscricaoMapa ? "OK" : "FALHOU");
    if (!inscricaoMapa) {
      Serial.printf("[MQTT ERRO MAPA] lastError=%d returnCode=%d\n",
                    (int)mqtt.lastError(), (int)mqtt.returnCode());
    }
    Serial.println("[MQTTX] Aguardando publicacoes manuais. Nenhum envio automatico.");
    telaDemoPendente = true;
  } else {
    // Preserva os topicos do firmware real quando MODO_DEMO_MQTT=0.
    mqtt.subscribe("evento/mapa", 0);
    String topicoMeuGrupo = "/fg/" + idAparelho;
    mqtt.subscribe(topicoMeuGrupo.c_str(), 0);
  }
}

// No início: recupera o grupo e o mapa salvos da última vez.
void carregarSalvos() {
  if (!MODO_DEMO_MQTT) {
    String grupoSalvo = preferencias.getString("grupoJson", "");
    if (grupoSalvo != "") processarGrupo(grupoSalvo);
  }

  if (preferencias.getBytesLength("mapa") == TAMANHO_MAPA) {
    preferencias.getBytes("mapa", mapa, TAMANHO_MAPA);
    temMapa = true;
    Serial.println("[MAPA] carregado da memória");
  }
}

// ---------- LoRa (módulo por comandos AT, código do colega) ----------
void lerLora() {
  if (Serial2.available() > 0) {
    String respostaLora = Serial2.readStringUntil('\n');
    respostaLora.trim();
    if (respostaLora.length() > 0) processarRespostaLora(respostaLora);
  }
}

void enviarPosicao() {
  if (millis() < proximoEnvio) return;

  double lat = meuGpsValido ? meuLat : 0.0;   // 0,0 = sem GPS
  double lon = meuGpsValido ? meuLon : 0.0;

  // mesmo formato do código do colega: id,lat,lon,bateria,alerta
  String pacote = String(MEU_ID) + "," + String(lat, 5) + "," + String(lon, 5) + "," +
                  String(bateria) + "," + String(meuAlerta());

  Serial2.println("AT+SEND=1:" + pacote);
  Serial.println("[LORA TX] " + pacote);

  proximoEnvio = millis() + random(5000, 10000);   // intervalo aleatório evita colisões
}

// ---------- GPS ----------
void lerGPS() {
  while (Serial1.available() > 0) {
    gps.encode(Serial1.read());
  }
  if (gps.location.isUpdated() && gps.location.isValid()) {
    meuLat = gps.location.lat();
    meuLon = gps.location.lng();
    meuGpsValido = true;
  }
}

bool processarComandoMag(const String &linha);
// ---------- Teste pelo Monitor Serial ----------
//   "RX:1:64C800FFFF00"    -> como se a descida tivesse chegado pelo LoRa
//   "-23.58750,-46.65850"  -> simula o meu GPS
void lerSerialTeste() {
  if (Serial.available() > 0) {
    String linha = Serial.readStringUntil('\n');   // espera até 5 s (setTimeout no setup)
    linha.trim();
    if (linha.length() == 0) return;

    if (processarComandoMag(linha)) return;
    if (MODO_DEMO_MQTT) {
      if (linha == "DEMO STATUS") {
        Serial.println("[DEMO] Meu MAC: " + idAparelho + " topico: " + topicoDemoMQTT);
        Serial.printf("[DEMO] WiFi=%d IP=%s RSSI=%d | MQTT=%d TLS=%d porta=%d inscricao=%d\n",
                      WiFi.status() == WL_CONNECTED, WiFi.localIP().toString().c_str(),
                      WiFi.RSSI(), mqtt.connected(), mqttUsandoTLS,
                      mqttUsandoTLS ? 8883 : 1883, mqttAssinaturaOK);
        Serial.printf("[DEMO] Eu %.6f %.6f; amigos=%d; recebidas=%lu; de outros=%lu\n",
                      meuLat, meuLon, numAmigos, contadorMensagensRX,
                      contadorMensagensOutros);
        Serial.printf("[DEMO] Minha posicao chegou=%d | chegou amigo=%d\n",
                      meuGpsValido,
                      ultimaMensagemOutroRecebida != 0);
        for (int i = 0; i < numAmigos; i++) {
          Serial.printf("[DEMO] %s %.6f %.6f online=%d\n",
                        amigos[i].nome, amigos[i].lat, amigos[i].lon, conectado(i));
        }
      } else if (linha == "DEMO LIMPAR") {
        meuLat = meuLon = 0.0;
        meuGpsValido = false;
        numAmigos = 0;
        amigoAtual = 0;
        memset(macAmigosDemo, 0, sizeof(macAmigosDemo));
        telaDemoPendente = true;
        Serial.println("[DEMO] Posicoes locais apagadas. Reenvie os dois JSONs pelo MQTTX.");
      } else {
        Serial.println("[DEMO] Use DEMO STATUS, DEMO LIMPAR ou MAG.");
      }
      return;
    }

    if (linha.startsWith("RX:")) {
      processarRespostaLora(linha);
      return;
    }

    int virgula = linha.indexOf(',');
    if (virgula > 0) {
      meuLat = linha.substring(0, virgula).toDouble();
      meuLon = linha.substring(virgula + 1).toDouble();
      meuGpsValido = true;
      Serial.println("[TESTE] minha posição simulada");
      return;
    }
    Serial.println("[TESTE] use RX:1:<hex> ou lat,lon");
  }
}

// ---------- SOS ----------
// Eu sou a pessoa do grupo mais perto de quem pediu ajuda?
// Compara a minha distância com a de cada amigo que tem posição recente.
bool souOMaisPerto(int i) {
  if (!podeCalcular(i)) return false;

  float minhaDist, angulo;
  calcularRumo(i, minhaDist, angulo);

  for (int j = 0; j < numAmigos; j++) {
    if (j == i || !conectado(j) || !amigos[j].temPosicao) continue;
    float dist, ang;
    rumoEntre(amigos[j].lat, amigos[j].lon, amigos[i].lat, amigos[i].lon, dist, ang);
    if (dist < minhaDist) return false;   // outro amigo está mais perto
  }
  return true;
}

// Mostrar o alerta do amigo i? Só para o mais perto, ou para todos depois de 2 min.
bool deveAlertar(int i) {
  if (amigos[i].sos != 1 || amigos[i].sosDispensado) return false;
  bool sosAntigo = millis() - amigos[i].sosDesde >= TEMPO_SOS_TODOS;
  return souOMaisPerto(i) || sosAntigo;
}

void voltarDoAlerta() {
  telaAtual = telaAntesDoAlerta;
  pertoAtivo = false;
  atualizarTela();
}

// Abre uma tela de alerta, guardando a tela de onde viemos.
void abrirAlerta(int telaDoAlerta) {
  if (!ehAlerta(telaAtual)) telaAntesDoAlerta = telaAtual;   // não perde a tela original
  telaAtual = telaDoAlerta;
  pertoAtivo = false;
  atualizarTela();
}

// Chamada no loop: abre os alertas quando precisa. O SOS tem prioridade.
void verificarAlertas() {
  if (telaAtual == TELA_SOS) {
    if (amigos[amigoSOS].sos == 0) {          // o amigo cancelou o SOS
      Serial.println("[SOS] encerrado");
      voltarDoAlerta();
    }
    return;
  }

  // SOS: aparece mesmo se a tela de chamado estiver aberta
  for (int i = 0; i < numAmigos; i++) {
    if (deveAlertar(i)) {
      amigoSOS = i;
      abrirAlerta(TELA_SOS);
      return;
    }
  }

  // chamado para reunir: vai para todos e fica até a pessoa apertar "ok"
  if (telaAtual == TELA_CHAMADO) return;
  for (int i = 0; i < numAmigos; i++) {
    if (amigos[i].reunir == 1 && !amigos[i].reunirDispensado) {
      amigoChamou = i;
      abrirAlerta(TELA_CHAMADO);
      return;
    }
  }
}

// Liga ou desliga o chamado para o ponto de encontro (tela Reunir).
void alternarChamado() {
  if (estouChamando()) {
    chamando = false;
    Serial.println("[REUNIR] chamado cancelado");
  } else {
    chamando = true;
    inicioChamado = millis();
    Serial.println("[REUNIR] chamando o grupo por 2 min");
  }
  proximoEnvio = millis();   // envia já, sem esperar o próximo intervalo
  atualizarTela();
}

// Liga ou desliga o MEU pedido de ajuda.
void alternarMeuSOS() {
  alertaSOS = alertaSOS ? 0 : 1;
  Serial.println(alertaSOS ? "[SOS] meu pedido de ajuda LIGADO" : "[SOS] meu pedido de ajuda DESLIGADO");
  proximoEnvio = millis();   // envia já, sem esperar o próximo intervalo
  atualizarTela();
}

// ---------- Ações do joystick ----------
void mostrarDirecao(const char* nome) {
  Serial.print("Joystick: ");
  Serial.println(nome);
}

void telaAnterior(GFButton& b) {
  mostrarDirecao("ESQUERDA");
  if (ehAlerta(telaAtual)) return;   // nos alertas, só o centro funciona
  telaAtual = (telaAtual + NUM_TELAS - 1) % NUM_TELAS;
  pertoAtivo = false;
  atualizarTela();
}

void proximaTela(GFButton& b) {
  mostrarDirecao("DIREITA");
  if (ehAlerta(telaAtual)) return;
  telaAtual = (telaAtual + 1) % NUM_TELAS;
  pertoAtivo = false;
  atualizarTela();
}

// Cima/baixo: troca o amigo (Grupo e Bússola).
void apertouCima(GFButton& b) {
  Serial.println("Apertou Cima");
  mostrarDirecao("CIMA");
  if (telaAtual != TELA_GRUPO && telaAtual != TELA_BUSSOLA) return;
  if (numAmigos == 0) return;
  amigoAtual = (amigoAtual + numAmigos - 1) % numAmigos;
  pertoAtivo = false;
  atualizarTela();
}

void apertouBaixo(GFButton& b) {
  mostrarDirecao("BAIXO");
  if (telaAtual != TELA_GRUPO && telaAtual != TELA_BUSSOLA) return;
  if (numAmigos == 0) return;
  amigoAtual = (amigoAtual + 1) % numAmigos;
  pertoAtivo = false;
  atualizarTela();
}

// Toque curto no centro (ao soltar, se não foi segurado por 3 s).
void acaoCentro() {
  mostrarDirecao("CENTRO");
  if (telaAtual == TELA_SOS) {
    amigos[amigoSOS].sosDispensado = true;   // "ok": não mostra de novo este SOS
    voltarDoAlerta();
  }
  else if (telaAtual == TELA_CHAMADO) {
    amigos[amigoChamou].reunirDispensado = true;   // "ok": vai para a tela Reunir
    telaAtual = TELA_REUNIR;
    pertoAtivo = false;
    atualizarTela();
  }
  else if (telaAtual == TELA_REUNIR) {
    alternarChamado();                       // chama (ou cancela) o grupo
  }
  else if (telaAtual == TELA_INICIO) {
    if (!MODO_DEMO_MQTT) vinculado = !vinculado;
    atualizarTela();
  }
  else if (telaAtual == TELA_GRUPO) {
    telaAtual = TELA_BUSSOLA;
    pertoAtivo = false;
    atualizarTela();
  }
}

// ---------- Centro: toque curto x segurar 3 s ----------
unsigned long inicioCentro = 0;
bool centroSegurado = false;

void apertouCentro(GFButton& b) {
  inicioCentro = millis();
  centroSegurado = false;
}

void soltouCentro(GFButton& b) {
  if (!centroSegurado) acaoCentro();   // foi um toque curto
}

// Chamada no loop: se o centro continua apertado há 3 s, liga/desliga o SOS.
void verificarCentroSegurado() {
  if (botaoCentro.isPressed() && !centroSegurado &&
      millis() - inicioCentro >= TEMPO_SEGURAR_SOS) {
    centroSegurado = true;
    alternarMeuSOS();
  }
}

// ---------- Bussola: aquisicao e calibracao verificaveis ----------
bool escreverRegistro(int registrador, int valor) {
  Wire.beginTransmission(ENDERECO_BUSSOLA);
  Wire.write((uint8_t)registrador);
  Wire.write((uint8_t)valor);
  return Wire.endTransmission() == 0;
}

bool lerRegistro(uint8_t registrador, uint8_t &valor) {
  Wire.beginTransmission(ENDERECO_BUSSOLA);
  Wire.write(registrador);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(ENDERECO_BUSSOLA, (uint8_t)1) != 1) return false;
  valor = Wire.read();
  return true;
}

bool iniciarBussola() {
  uint8_t id = 0;
  if (!lerRegistro(0x00, id)) {
    Serial.println("[MAG] Nao respondeu no endereco 0x2C");
    return false;
  }
  Serial.printf("[MAG] Chip ID: 0x%02X (QMC5883P esperado: 0x80)\n", id);
  if (id != 0x80) return false;
  // Registradores: exemplo oficial QMC5883P, revisao E.
  return escreverRegistro(0x29, 0x06) &&
         escreverRegistro(0x0B, 0x08) &&
         escreverRegistro(0x0A, 0xCD);
}

void lerBussola() {
  if (!temBussola || millis() - ultimaLeituraBussola < 100UL) return;
  ultimaLeituraBussola = millis();

  uint8_t status = 0;
  if (!lerRegistro(0x09, status)) return;
  if (status & 0x02) { // OVFL: descartar dado saturado
    static unsigned long aviso = 0;
    if (millis() - aviso > 3000UL) {
      Serial.println("[MAG] OVFL: campo magnetico muito intenso; afaste imas/metais.");
      aviso = millis();
    }
    return;
  }
  if ((status & 0x01) == 0) return; // DRDY: somente amostras novas

  Wire.beginTransmission(ENDERECO_BUSSOLA);
  Wire.write((uint8_t)0x01);
  if (Wire.endTransmission(false) != 0) return;
  if (Wire.requestFrom(ENDERECO_BUSSOLA, (uint8_t)6) != 6) return;
  uint8_t b[6];
  for (int i = 0; i < 6; i++) b[i] = (uint8_t)Wire.read();

  magRawX = (int16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
  magRawY = (int16_t)((uint16_t)b[2] | ((uint16_t)b[3] << 8));
  magRawZ = (int16_t)((uint16_t)b[4] | ((uint16_t)b[5] << 8));
  if (magRawX == INT16_MIN || magRawX == INT16_MAX ||
      magRawY == INT16_MIN || magRawY == INT16_MAX) return;

  ultimaMedicaoValida = millis();
  if (magEmCalibracao) {
    magMinX = min(magMinX, magRawX);
    magMaxX = max(magMaxX, magRawX);
    magMinY = min(magMinY, magRawY);
    magMaxY = max(magMaxY, magRawY);
    magAmostras++;
    // A leitura do norte também funciona DURANTE a calibração.
  }

  float cx = ((float)magRawX - magOffsetX) * magEscalaX;
  float cy = ((float)magRawY - magOffsetY) * magEscalaY;
  if (hypotf(cx, cy) < 30.0f) return;

  if (!magFiltroIniciado) {
    campoX = cx; campoY = cy;
    magFiltroIniciado = true;
  } else {
    // Reduz pequenas oscilações sem congelar o norte.
    campoX = 0.82f * campoX + 0.18f * cx;
    campoY = 0.82f * campoY + 0.18f * cy;
  }
  // X aponta para o topo do display; Y para a esquerda (placa da foto).
  float headingMag = atan2f(campoY, campoX) * RAD_TO_DEG;
  azimuteUsuario = magNormalizar360(headingMag + DECLINACAO_MAG + magReferencia);
}

// Monitor Serial: MAG | MAG INICIAR | MAG FIM | MAG REF 230 | MAG RESET
bool processarComandoMag(const String &linha) {
  String cmd = linha;
  cmd.trim();
  cmd.toUpperCase();
  if (!cmd.startsWith("MAG")) return false;

  if (cmd == "MAG") {
    Serial.printf("[MAG] detectado=%d calibrado=%d girando=%d amostras=%u recente=%d\n",
                  temBussola, magCalibrada, magEmCalibracao, magAmostras,
                  ultimaMedicaoValida != 0 && millis() - ultimaMedicaoValida < 2000UL);
    Serial.printf("[MAG] RAW X=%d Y=%d Z=%d; off X=%.1f Y=%.1f; escala X=%.3f Y=%.3f\n",
                  magRawX, magRawY, magRawZ, magOffsetX, magOffsetY, magEscalaX, magEscalaY);
    Serial.printf("[MAG] campo X=%.1f Y=%.1f rumo=%.1f correcao=%.1f\n",
                  campoX, campoY, azimuteUsuario, magReferencia);
    return true;
  }
  if (cmd == "MAG INICIAR") {
    if (!temBussola) { Serial.println("[MAG] Sensor ausente."); return true; }
    magEmCalibracao = true;
    magCalibrada = false;
    preferencias.putBool("magOK", false); // evita recarregar calibracao antiga
    magFiltroIniciado = false;
    magOffsetX = magOffsetY = 0.0f;
    magEscalaX = magEscalaY = 1.0f;
    magReferencia = 0.0f;
    magAmostras = 0;
    magMinX = magMinY = INT16_MAX;
    magMaxX = magMaxY = INT16_MIN;
    Serial.println("[MAG] Calibrando: aparelho HORIZONTAL, gire lentamente 2-3 voltas COMPLETAS. Depois MAG FIM.");
    return true;
  }
  if (cmd == "MAG FIM") {
    if (!magEmCalibracao) { Serial.println("[MAG] Use MAG INICIAR primeiro."); return true; }
    magEmCalibracao = false;
    float raioX = ((float)magMaxX - magMinX) * 0.5f;
    float raioY = ((float)magMaxY - magMinY) * 0.5f;
    if (magAmostras < 40 || raioX < 100.0f || raioY < 100.0f) {
      Serial.printf("[MAG] Giro insuficiente ou interferencia. amostras=%u raioX=%.0f raioY=%.0f. Repita.\n", magAmostras, raioX, raioY);
      return true;
    }
    if (raioX / raioY > 5.0f || raioY / raioX > 5.0f) {
      Serial.println("[MAG] Escalas muito diferentes; suspeita de interferencia/campo local. Reposicione o sensor.");
      return true;
    }
    magOffsetX = ((float)magMaxX + magMinX) * 0.5f;
    magOffsetY = ((float)magMaxY + magMinY) * 0.5f;
    float raioMedio = (raioX + raioY) * 0.5f;
    magEscalaX = raioMedio / raioX;
    magEscalaY = raioMedio / raioY;
    magReferencia = 0.0f;
    magFiltroIniciado = false;
    magCalibrada = true;
    preferencias.putFloat("magOX", magOffsetX);
    preferencias.putFloat("magOY", magOffsetY);
    preferencias.putFloat("magSX", magEscalaX);
    preferencias.putFloat("magSY", magEscalaY);
    preferencias.putFloat("magREF", magReferencia);
    preferencias.putBool("magOK", true);
    Serial.printf("[MAG] Calibrado! offsetX=%.1f offsetY=%.1f escalaX=%.3f escalaY=%.3f\n",
                  magOffsetX, magOffsetY, magEscalaX, magEscalaY);
    Serial.println("[MAG] Compare duas ou mais direcoes com o celular, longe de metais. Opcional MAG REF <graus>.");
    return true;
  }
  if (cmd.startsWith("MAG REF ")) {
    if (!bussolaPronta()) { Serial.println("[MAG] Aguarde uma leitura válida do magnetometro."); return true; }
    String valor = cmd.substring(8);
    valor.trim();
    if (valor.length() == 0 || !(valor[0] >= '0' && valor[0] <= '9')) {
      Serial.println("[MAG] Exemplo: MAG REF 230"); return true;
    }
    float referencia = valor.toFloat();
    if (!isfinite(referencia) || referencia < 0.0f || referencia >= 360.0f) {
      Serial.println("[MAG] Angulo fora de 0..359.9"); return true;
    }
    // Compensa apenas o alinhamento constante. NAO corrige distorcoes magneticas.
    magReferencia = magNormalizar360(magReferencia + referencia - azimuteUsuario);
    azimuteUsuario = referencia;
    preferencias.putFloat("magREF", magReferencia);
    Serial.printf("[MAG] Referencia ajustada: %.1f. Agora teste tambem em outra direcao!\n", magReferencia);
    return true;
  }
  if (cmd == "MAG LOG ON") {
    magLogAtivo = true;
    Serial.println("[MAG] Log ligado. Mantenha o aparelho parado para verificar oscilacao.");
    return true;
  }
  if (cmd == "MAG LOG OFF") {
    magLogAtivo = false;
    Serial.println("[MAG] Log desligado.");
    return true;
  }
  if (cmd == "MAG RESET") {
    magCalibrada = false;
    magEmCalibracao = false;
    magFiltroIniciado = false;
    magReferencia = 0.0f;
    magOffsetX = magOffsetY = 0.0f;
    magEscalaX = magEscalaY = 1.0f;
    preferencias.putBool("magOK", false);
    preferencias.putFloat("magREF", 0.0f);
    Serial.println("[MAG] Calibracao limpa. O norte segue funcionando com os valores brutos.");
    return true;
  }
  Serial.println("[MAG] Comandos: MAG, MAG INICIAR, MAG FIM, MAG REF 230, MAG LOG ON/OFF, MAG RESET");
  return true;
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {}   // espera o USB, mas não trava se estiver na bateria
  Serial.setTimeout(5000);                // tempo para terminar de digitar um pacote de teste

  Wire.begin(SDA_MAG, SCL_MAG);
  Wire.setTimeOut(30); // evita travamento longo se houver falha I2C
  temBussola = iniciarBussola();
  Serial.println(temBussola ? "[BUSSOLA] encontrada" : "[BUSSOLA] nao respondeu");

  // identificação automática pelo MAC do ESP32 (código do colega)
  uint64_t mac = ESP.getEfuseMac();
  char identificador[13];
  snprintf(identificador, sizeof(identificador), "%04X%08X",
           (unsigned int)(mac >> 32), (unsigned int)(mac & 0xFFFFFFFF));
  idAparelho = String(identificador);
  Serial.println("ID Aparelho: " + idAparelho);

  preferencias.begin("festival", false);
  //preferencias.remove("grupoJson"); // Desvincular
  carregarCalibracaoBussola();
  carregarSalvos();
  if (MODO_DEMO_MQTT) {
    iniciarDemoMQTT();
  } else {
    Serial1.setRxBufferSize(1024);
    Serial1.begin(9600, SERIAL_8N1, RX_GPS, TX_GPS);
    Serial2.begin(9600, SERIAL_8N1, RX_LORA, TX_LORA);
  }

  botaoEsquerda.setPressHandler(telaAnterior);
  botaoDireita.setPressHandler(proximaTela);
  botaoCima.setPressHandler(apertouCima);
  botaoBaixo.setPressHandler(apertouBaixo);
  botaoCentro.setPressHandler(apertouCentro);    // marca o início do toque
  botaoCentro.setReleaseHandler(soltouCentro);   // toque curto = ação da tela

  SPI.begin(45, MISO, MOSI, 10);
  tela.init();
  tela.setRotation(3);
  tela.fillScreen(GxEPD_WHITE);
  tela.display(true);

  fontes.begin(tela);
  fontes.setForegroundColor(GxEPD_BLACK);

  // Wi-Fi e MQTT: começa a conectar, mas não espera
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_NOME, WIFI_SENHA);
  configurarTransporteMQTT(true); // configura TLS 8883; fallback automatico para 1883

  atualizarTela();

  Serial.println("[REDE] Conectando ao WiFi; verifique no Serial mensagens [MQTT] e [MOCK].");
  if (!MODO_DEMO_MQTT) {
    Serial2.println("AT+JOIN");
    proximoEnvio = millis() + random(5000, 10000);
  }
}

void loop() {
  botaoCima.process();
  botaoBaixo.process();
  botaoEsquerda.process();
  botaoDireita.process();
  botaoCentro.process();
  verificarCentroSegurado();

  manterRede();

  // Demo MQTTX: coordenadas somente chegam via MQTT callback, nunca geradas aqui.
  if (!MODO_DEMO_MQTT) lerGPS();
  lerBussola();
  if (magLogAtivo && millis() - ultimaLinhaMag >= 1000UL) {
    ultimaLinhaMag = millis();
    Serial.printf("[MAG LOG] X=%d Y=%d Z=%d Rumo=%.1f valido=%d\n",
                  magRawX, magRawY, magRawZ, azimuteUsuario, bussolaPronta());
  }
  if (!MODO_DEMO_MQTT) lerLora();
  lerSerialTeste();  // na demo: MAG, DEMO STATUS e DEMO LIMPAR
  if (!MODO_DEMO_MQTT) enviarPosicao();
  verificarAlertas();

  // Desenha a mudanca recebida via MQTT (fora do callback), sem sobrecarregar e-paper.
  if (MODO_DEMO_MQTT && telaDemoPendente &&
      millis() - ultimoRedesenho > DEMO_REDRAW_MIN_MS &&
      (telaAtual == TELA_MAPA || telaAtual == TELA_GRUPO ||
       telaAtual == TELA_BUSSOLA || telaAtual == TELA_REUNIR)) {
    telaDemoPendente = false;
    if (telaAtual == TELA_MAPA) {
      int x = 0, y = 0;
      if (meuGpsValido && paraPixel(meuLat, meuLon, x, y)) {
        Serial.printf("[MAPA REDESENHO] EU %s: pixel=(%d,%d) lat=%.6f lon=%.6f\n",
                      nomeUsuario, x, y, meuLat, meuLon);
      } else {
        Serial.println("[MAPA REDESENHO] minha posicao ainda nao recebida pelo MQTTX");
      }
      for (int i = 0; i < numAmigos; i++) {
        if (amigos[i].temPosicao && paraPixel(amigos[i].lat, amigos[i].lon, x, y)) {
          Serial.printf("[MAPA REDESENHO] AMIGO %s: pixel=(%d,%d) lat=%.6f lon=%.6f\n",
                        amigos[i].nome, x, y, amigos[i].lat, amigos[i].lon);
        }
      }
    }
    atualizarTela();
  }

  // Atualizacao da bussola: não depende do GPS nem de calibracao.
  bool telaDeDirecao = (telaAtual == TELA_BUSSOLA || telaAtual == TELA_REUNIR ||
                       telaAtual == TELA_SOS || telaAtual == TELA_CHAMADO);
  float diffAngulo = 360.0f;
  if (ultimoAzimuteDesenhado >= 0.0f) {
    diffAngulo = fabsf(azimuteUsuario - ultimoAzimuteDesenhado);
    if (diffAngulo > 180.0f) diffAngulo = 360.0f - diffAngulo;
  }

  if (bussolaPronta() && telaDeDirecao &&
      millis() - ultimoRedesenho > 3000 && diffAngulo > 8.0f) {
    ultimoAzimuteDesenhado = azimuteUsuario;
    atualizarTela();
  }
  else if (telaAtual != TELA_INICIO &&
           millis() - ultimoRedesenho > INTERVALO_REDESENHO) {
    ultimoAzimuteDesenhado = azimuteUsuario;
    atualizarTela();
  }
}