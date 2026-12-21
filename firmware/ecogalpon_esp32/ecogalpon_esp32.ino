/*
  ECOGALPON SMART - Maqueta con ESP32 (placa de 30 pines, USB-C)
  ----------------------------------------------------------------
  - Los sensores se SIMULAN dentro del ESP32 (temperatura, humedad, amoníaco, luz).
  - Los equipos (criadoras, extractores, servo de comida, red, solar, alertas, luces)
    se muestran con diodos LED.
  - Portal cautivo: al conectarse a la red, el celular abre la app solo.
  - El ESP32 crea su propia red WiFi "ECOGALPON-SMART". Conecta el celular a esa red
    y abre http://192.168.4.1 para ver y controlar la granja.
  - Opcional: una fotorresistencia (LDR) en D34 mide la luz real (mueve una linterna
    como si fuera el sol). Si no la conectas, deja HAY_LDR en false.

  Probado con: Arduino IDE 2 + "esp32 by Espressif Systems" versión 3.x
  Placa a elegir en el IDE: "ESP32 Dev Module"
*/

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

// ---------------- Configuración ----------------
const char* AP_SSID = "ECOGALPON-SMART";   // red WiFi que crea el ESP32
const char* AP_PASS = "pollos2026";        // mínimo 8 caracteres
const bool  HAY_LDR = false;               // true si conectas la fotorresistencia en D34
const int   P_LDR   = 34;                  // entrada analógica (solo entrada)

// LEDs del centro de datos y la energía
const int P_RED    = 26;   // verde: hay red eléctrica
const int P_SOLAR  = 27;   // amarillo: los paneles generan (brillo según el sol)
const int P_ALERTA = 14;   // rojo: parpadea si algún galpón tiene un problema
const int P_LUCES  = 13;   // blanco: luces LED de los galpones

struct Galpon {
  const char* nombre;
  int pCriadora;   // LED rojo
  int pExtractor;  // LED azul
  int pComida;     // LED amarillo (servo de la tolva)
  int edad;        // días de los pollos
  float temp, hum, nh3;
  bool criadora, extractor, comida;
  bool quiereCalor, quiereAire;
  int modoCriadora, modoExtractor;   // 0 = auto, 1 = encendido, 2 = apagado
  int minutosComida;                 // minutos simulados que le quedan al servo abierto
};

Galpon G[4] = {
  {"Galpon 1", 23, 22, 21,  7, 30.0, 60, 5,  false, false, false, false, false, 0, 0, 0},
  {"Galpon 2", 19, 18,  5, 16, 28.0, 60, 8,  false, false, false, false, false, 0, 0, 0},
  {"Galpon 3", 17, 16,  4, 28, 25.0, 60, 11, false, false, false, false, false, 0, 0, 0},
  {"Galpon 4", 32, 33, 25, 38, 23.0, 60, 14, false, false, false, false, false, 0, 0, 0},
};

// ---------------- Estado de la simulación ----------------
float hora = 6.5;          // hora simulada (0 a 24)
int   velocidad = 1;       // minutos simulados por segundo real
bool  redOK = true;        // false = corte de luz
float bateria = 80;        // %
float luz = 0;             // lux exteriores
float solarW = 0;          // potencia solar simulada
int   pollos = 5000;       // por galpón
unsigned long ultimoPaso = 0;
int   ultimoMinuto = -1;

WebServer server(80);
DNSServer dns;   // portal cautivo: cualquier dirección lleva a la app

float objetivo(int edad) { float t = 32 - 0.27 * (edad - 1); return t < 21 ? 21 : t; }
float tempExterior() { return 2 + 18 * (0.5 + 0.5 * cos(2 * PI * (hora - 14) / 24)); } // sierra

float leerLuz() {
  if (HAY_LDR) {
    int v = analogRead(P_LDR);              // 0 (oscuro) a 4095 (mucha luz)
    return v / 4095.0 * 100000.0;
  }
  if (hora <= 6 || hora >= 18) return 1;
  return sin(PI * (hora - 6) / 12) * 100000.0;
}

void darComida(int i) {
  if (G[i].minutosComida == 0) G[i].minutosComida = 10;
}

// Un minuto simulado
void paso() {
  hora += 1.0 / 60.0;
  if (hora >= 24) { hora -= 24; for (auto &g : G) if (g.edad < 45) g.edad++; }
  int minuto = (int)(hora * 60 + 0.5) % 1440;
  if (minuto != ultimoMinuto) {
    if (minuto == 360 || minuto == 600 || minuto == 840 || minuto == 1080)
      for (int i = 0; i < 4; i++) darComida(i);
    ultimoMinuto = minuto;
  }

  luz = leerLuz();
  solarW = luz / 100000.0 * 1800 * 0.8;
  float tExt = tempExterior();
  float consumo = 60;

  for (auto &g : G) {
    float obj = objetivo(g.edad);
    if (g.temp < obj - 1.5) g.quiereCalor = true; else if (g.temp > obj - 0.3) g.quiereCalor = false;
    if (g.temp > obj + 2 || g.nh3 > 20) g.quiereAire = true; else if (g.temp < obj + 0.5 && g.nh3 < 12) g.quiereAire = false;

    bool energiaCalor = redOK || bateria > 50;   // sin red, la criadora solo si hay batería
    bool energiaAire  = redOK || bateria > 15;
    g.criadora  = g.modoCriadora == 1 ? true : g.modoCriadora == 2 ? false : (g.quiereCalor && energiaCalor);
    g.extractor = g.modoExtractor == 1 ? true : g.modoExtractor == 2 ? false : (g.quiereAire && energiaAire);

    g.comida = g.minutosComida > 0;
    if (g.minutosComida > 0) g.minutosComida--;

    float k = 0.01 + (g.extractor ? 0.06 : 0);
    g.temp += (tExt - g.temp) * k + pollos * (0.8e-5 + 0.05e-5 * g.edad) + (luz / 100000.0) * 0.03 + (g.criadora ? 0.22 : 0);
    g.hum  += 0.35 * pollos / 5000.0 - k * 3 * (g.hum - 50) - (g.criadora ? 0.15 : 0);
    g.hum = constrain(g.hum, 25, 98);
    g.nh3  += 0.25 * pollos / 5000.0 * (1 + g.edad / 20.0) - g.nh3 * k * 3;
    if (g.nh3 < 0) g.nh3 = 0;
    consumo += (g.criadora ? 3000 : 0) + (g.extractor ? 740 : 0) + (g.comida ? 20 : 0);
  }

  float neto = solarW - consumo;                       // W
  if (redOK) { if (neto > 0) bateria += neto / 60.0 / 4800.0 * 100; }
  else bateria += neto / 60.0 / 4800.0 * 100;
  bateria = constrain(bateria, 0, 100);
}

bool hayAlerta() {
  for (auto &g : G) {
    float d = g.temp - objetivo(g.edad);
    if (g.nh3 > 25 || d > 4 || d < -3) return true;
  }
  return !redOK && bateria < 30;
}

void actualizarLEDs() {
  for (auto &g : G) {
    digitalWrite(g.pCriadora, g.criadora);
    digitalWrite(g.pExtractor, g.extractor);
    digitalWrite(g.pComida, g.comida ? ((millis() / 250) % 2) : LOW);   // parpadea mientras da comida
  }
  digitalWrite(P_RED, redOK);
  analogWrite(P_SOLAR, constrain((int)(solarW / 1440.0 * 255), 0, 255)); // brillo según el sol
  digitalWrite(P_ALERTA, hayAlerta() ? ((millis() / 300) % 2) : LOW);
  bool noche = luz < 20000;
  digitalWrite(P_LUCES, (hora >= 5 && hora < 22 && noche) ? HIGH : LOW);
}

// ---------------- App web ----------------
const char PAGINA[] PROGMEM = R"HTML(
<!DOCTYPE html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ECOGALPON SMART</title>
<style>
body{margin:0;font-family:system-ui,sans-serif;background:#eef1f4;color:#1a1c1f}
header{background:#1c232c;color:#fff;padding:14px 16px}
header b{font-size:20px}header small{display:block;color:#aab4bf}
main{padding:12px;display:grid;gap:10px;max-width:520px;margin:auto}
.c{background:#fff;border-radius:14px;padding:12px 14px}
.k{font-size:13px;color:#5c636b}.v{font-size:26px;font-weight:700}
.g2{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.pill{font-size:13px;font-weight:700;padding:2px 10px;border-radius:20px;color:#fff;float:right}
.row{display:flex;justify-content:space-between;align-items:center;padding:6px 0;border-top:1px solid #e3e5e8;font-size:15px}
.seg button{border:1px solid #ccd;background:#fff;padding:6px 9px;font-size:13px;min-height:36px}
.seg button.on{background:#f0a81a;border-color:#f0a81a}
button.b{border:0;border-radius:10px;padding:10px 14px;font-size:15px;font-weight:600;background:#1c232c;color:#fff;min-height:44px}
input[type=range]{width:100%;accent-color:#f0a81a;height:32px}
.on1{color:#2f9a5a;font-weight:700}.off1{color:#8a9199}
</style></head><body>
<header><b>ECOGALPON SMART</b><small id="st">Conectando...</small></header>
<main>
<div class="c"><div class="g2">
<div><div class="k">Hora</div><div class="v" id="hora">--</div></div>
<div><div class="k">Luz exterior</div><div class="v" id="luz">--</div></div>
<div><div class="k">Solar</div><div class="v" id="sol">--</div></div>
<div><div class="k">Batería</div><div class="v" id="bat">--</div></div></div>
<div class="k" style="margin-top:8px">Mover el sol (hora)</div>
<input type="range" id="sl" min="0" max="23.9" step="0.1">
<div class="row"><span>Red eléctrica: <b id="red">--</b></span><button class="b" id="corte">Simular corte</button></div>
<div class="row"><span>Velocidad</span><span class="seg" id="vel"></span></div>
</div>
<div id="gs"></div>
<p class="k">Simulación conceptual: los sensores se simulan en el ESP32 y los equipos se ven con LEDs.</p>
</main>
<script>
const $=i=>document.getElementById(i);let S=null,mov=false;
const hh=h=>{const m=Math.floor(h*60);return String(Math.floor(m/60)).padStart(2,'0')+':'+String(m%60).padStart(2,'0')};
const cmd=q=>fetch('/cmd?'+q).then(cargar);
function seg(g,eq,m){return [['Auto',0],['Sí',1],['No',2]].map(([t,v])=>'<button class="'+(m==v?'on':'')+'" data-g="'+g+'" data-e="'+eq+'" data-m="'+v+'">'+t+'</button>').join('')}
function pintar(){
 $('st').textContent='En línea · '+S.galpones.length*S.pollos+' pollos';
 $('hora').textContent=hh(S.hora);$('luz').textContent=Math.round(S.luz).toLocaleString('es-PE')+' lx';
 $('sol').textContent=Math.round(S.solar)+' W';$('bat').textContent=Math.round(S.bateria)+' %';
 if(!mov)$('sl').value=S.hora;$('red').textContent=S.red?'Con energía':'CORTE';$('corte').textContent=S.red?'Simular corte':'Restablecer red';
 $('vel').innerHTML=[1,5,20].map(v=>'<button class="'+(S.vel==v?'on':'')+'" data-v="'+v+'">'+v+'×</button>').join('');
 $('gs').innerHTML=S.galpones.map((g,i)=>{const d=g.temp-g.obj,ok=Math.abs(d)<=2,col=ok?'#2f9a5a':d<0?'#2a78b5':'#d9412b',tx=ok?'Óptimo':d<0?'Frío':'Calor';
  return '<div class="c"><span class="pill" style="background:'+col+'">'+tx+'</span><b>Galpón '+(i+1)+'</b> <span class="k">'+g.edad+' días</span>'+
  '<div class="g2" style="margin:8px 0"><div><div class="k">Temperatura</div><div class="v">'+g.temp.toFixed(1)+' °C</div><div class="k">objetivo '+g.obj.toFixed(0)+' °C</div></div>'+
  '<div><div class="k">Amoníaco</div><div class="v" style="color:'+(g.nh3>20?'#d9412b':'inherit')+'">'+g.nh3.toFixed(1)+' ppm</div><div class="k">humedad '+Math.round(g.hum)+' %</div></div></div>'+
  '<div class="row"><span>Criadora <span class="'+(g.criadora?'on1':'off1')+'">'+(g.criadora?'encendida':'apagada')+'</span></span><span class="seg">'+seg(i,'c',g.mc)+'</span></div>'+
  '<div class="row"><span>Extractor <span class="'+(g.extractor?'on1':'off1')+'">'+(g.extractor?'encendido':'apagado')+'</span></span><span class="seg">'+seg(i,'e',g.me)+'</span></div>'+
  '<div class="row"><span>Comida <span class="'+(g.comida?'on1':'off1')+'">'+(g.comida?'dando comida':'servo cerrado')+'</span></span><button class="b" data-f="'+i+'">Dar comida</button></div></div>'}).join('');
}
function cargar(){return fetch('/api').then(r=>r.json()).then(j=>{S=j;pintar()}).catch(()=>{$('st').textContent='Sin conexión con el ESP32'})}
document.addEventListener('click',e=>{const b=e.target.closest('button');if(!b)return;const d=b.dataset;
 if(d.m!==undefined)cmd('g='+d.g+'&eq='+d.e+'&m='+d.m);else if(d.f!==undefined)cmd('comida='+d.f);else if(d.v)cmd('vel='+d.v);else if(b.id==='corte')cmd('red='+(S.red?0:1))});
$('sl').addEventListener('input',()=>{mov=true});$('sl').addEventListener('change',e=>{mov=false;cmd('hora='+e.target.value)});
cargar();setInterval(cargar,1000);
</script></body></html>
)HTML";

void enviarPagina() { server.send_P(200, "text/html; charset=utf-8", PAGINA); }

void enviarEstado() {
  String j = "{\"hora\":" + String(hora, 2) + ",\"luz\":" + String(luz, 0) + ",\"solar\":" + String(solarW, 0) +
             ",\"bateria\":" + String(bateria, 1) + ",\"red\":" + (redOK ? "true" : "false") +
             ",\"vel\":" + String(velocidad) + ",\"pollos\":" + String(pollos) + ",\"galpones\":[";
  for (int i = 0; i < 4; i++) {
    Galpon &g = G[i];
    if (i) j += ",";
    j += "{\"edad\":" + String(g.edad) + ",\"temp\":" + String(g.temp, 1) + ",\"obj\":" + String(objetivo(g.edad), 1) +
         ",\"hum\":" + String(g.hum, 0) + ",\"nh3\":" + String(g.nh3, 1) +
         ",\"criadora\":" + (g.criadora ? "true" : "false") + ",\"extractor\":" + (g.extractor ? "true" : "false") +
         ",\"comida\":" + (g.comida ? "true" : "false") + ",\"mc\":" + String(g.modoCriadora) + ",\"me\":" + String(g.modoExtractor) + "}";
  }
  j += "]}";
  server.send(200, "application/json", j);
}

void recibirComando() {
  if (server.hasArg("g") && server.hasArg("eq") && server.hasArg("m")) {
    int i = constrain(server.arg("g").toInt(), 0, 3), m = constrain(server.arg("m").toInt(), 0, 2);
    if (server.arg("eq") == "c") G[i].modoCriadora = m; else G[i].modoExtractor = m;
  }
  if (server.hasArg("comida")) darComida(constrain(server.arg("comida").toInt(), 0, 3));
  if (server.hasArg("red")) redOK = server.arg("red").toInt() == 1;
  if (server.hasArg("hora")) { hora = constrain(server.arg("hora").toFloat(), 0, 23.9); ultimoMinuto = (int)(hora * 60 + 0.5) % 1440; }
  if (server.hasArg("vel")) velocidad = constrain(server.arg("vel").toInt(), 1, 20);
  server.send(200, "text/plain", "ok");
}

void setup() {
  Serial.begin(115200);
  int pines[] = {P_RED, P_SOLAR, P_ALERTA, P_LUCES};
  for (int p : pines) pinMode(p, OUTPUT);
  for (auto &g : G) { pinMode(g.pCriadora, OUTPUT); pinMode(g.pExtractor, OUTPUT); pinMode(g.pComida, OUTPUT); }

  // Prueba de LEDs al encender: todos se prenden 1 segundo
  for (int p : pines) digitalWrite(p, HIGH);
  for (auto &g : G) { digitalWrite(g.pCriadora, HIGH); digitalWrite(g.pExtractor, HIGH); digitalWrite(g.pComida, HIGH); }
  delay(1000);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("WiFi: "); Serial.print(AP_SSID); Serial.print("  -> abre http://"); Serial.println(WiFi.softAPIP());

  server.on("/", enviarPagina);
  server.on("/api", enviarEstado);
  server.on("/cmd", recibirComando);
  // Portal cautivo: el celular abre la app solo al conectarse a la red
  server.onNotFound([]() {
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
  });
  dns.start(53, "*", WiFi.softAPIP());
  server.begin();
}

void loop() {
  dns.processNextRequest();
  server.handleClient();
  if (millis() - ultimoPaso >= 1000) {          // cada segundo real
    ultimoPaso = millis();
    for (int k = 0; k < velocidad; k++) paso();
  }
  actualizarLEDs();
}
