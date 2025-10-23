// esp32_filtre.ino
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <Preferences.h>
#include <ArduinoJson.h>

WebServer server(80);
Preferences preferences;

const char* AP_SSID = "FiltreAir_Config";
const char* AP_PWD = nullptr;

bool wifi_connected = false;
bool isConnecting = false;

int filtre_id = 1; // ID du filtre air dans la BDD Django à modifier selon le filtre
String backend_url = "http://192.168.20.181:8000/api/filtres/1/esp_update/"; // adapte URL Django

// Preferences helpers
void saveWifiCredentials(const String& ssid, const String& pwd) {
  preferences.begin("wifi", false); 
  preferences.putString("ssid", ssid);
  preferences.putString("pwd", pwd);
  preferences.end();
}

bool loadWifiCredentials(String &out_ssid, String &out_pwd) {
  preferences.begin("wifi", true);
  if (!preferences.isKey("ssid")) { preferences.end(); return false; }
  out_ssid = preferences.getString("ssid", "");
  out_pwd  = preferences.getString("pwd", "");
  preferences.end();
  return true;
}

void clearSavedWifi() {
  preferences.begin("wifi", false);
  preferences.remove("ssid");
  preferences.remove("pwd");
  preferences.end();
}

String generateWiFiOptions() {
  String options = "";
  int n = WiFi.scanNetworks();
  if(n == 0){
    options += "<option>Aucun réseau</option>";
  } else {
    for(int i=0;i<n;i++){
      String s = WiFi.SSID(i);
      options += "<option value=\"" + s + "\">" + s + " (" + String(WiFi.RSSI(i)) + " dBm)</option>";
    }
  }
  return options;
}

String INDEX_HTML() {
  String html = R"rawliteral(
<!doctype html><html><head><meta charset="utf-8"><title>Config WiFi</title></head><body>
<h2>Config WiFi</h2>
<form id="wifiForm"><label>SSID: <select id="ssid">)rawliteral";
  html += generateWiFiOptions();
  html += R"rawliteral(</select></label><label>Mot de passe: <input id="pwd" type="password"></label><button type="submit">Connecter</button></form>
<div id="msg"></div>
<script>
document.getElementById('wifiForm').addEventListener('submit', async function(e){
  e.preventDefault();
  const ssid = document.getElementById('ssid').value;
  const pwd = document.getElementById('pwd').value;
  const res = await fetch('/connect',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid,pwd})});
  const j = await res.json();
  document.getElementById('msg').innerText = j.success ? 'Connexion...':'Erreur: '+(j.message||'');
});
</script>
</body></html>
)rawliteral";
  return html;
}

void handleRoot(){ server.send(200, "text/html", INDEX_HTML()); }

void handleConnect(){
  if(server.method() != HTTP_POST) { server.send(405, "application/json", "{\"success\":false}"); return; }
  String body = server.arg("plain");
  DynamicJsonDocument doc(512);
  if(deserializeJson(doc, body)) { server.send(400, "application/json", "{\"success\":false,\"message\":\"JSON invalide\"}"); return; }
  const char* ssid = doc["ssid"];
  const char* pwd = doc["pwd"];
  if(!ssid || strlen(ssid)==0){ server.send(400, "application/json", "{\"success\":false,\"message\":\"ssid manquant\"}"); return; }
  saveWifiCredentials(String(ssid), String(pwd));
  server.send(200, "application/json", "{\"success\":true}");
  WiFi.disconnect();
  isConnecting = true;
  WiFi.begin(ssid, pwd);
}

void handleDisconnect(){ WiFi.disconnect(true); clearSavedWifi(); wifi_connected=false; isConnecting=false; server.send(200,"application/json","{\"success\":true}"); }

void setup(){
  Serial.begin(115200);
  delay(200);
  WiFi.mode(WIFI_AP_STA);
  if(AP_PWD && strlen(AP_PWD)>0) WiFi.softAP(AP_SSID, AP_PWD);
  else WiFi.softAP(AP_SSID);
  Serial.print("AP up, IP: "); Serial.println(WiFi.softAPIP());

  server.on("/", HTTP_GET, handleRoot);
  server.on("/connect", HTTP_POST, handleConnect);
  server.on("/disconnect", HTTP_GET, handleDisconnect);
  server.begin();

  String ssid, pwd;
  if(loadWifiCredentials(ssid, pwd)){
    Serial.printf("Try connect to %s\n", ssid.c_str());
    WiFi.begin(ssid.c_str(), pwd.c_str());
    isConnecting = true;
  }
}

unsigned long lastSend = 0;

void sendSimulatedData(){
  if(!wifi_connected) return;
  HTTPClient http;
  http.begin(backend_url);
  http.addHeader("Content-Type","application/json");
  DynamicJsonDocument doc(256);
  doc["etat"] = true;
  doc["vitesse"] = random(20,80);
  doc["temperature"] = random(200,300)/10.0;
  doc["humidite"] = random(400,700)/10.0;
  String payload; serializeJson(doc, payload);
  int code = http.POST(payload);
  Serial.printf("HTTP code: %d\n", code);
  http.end();
}

void loop(){
  server.handleClient();
  if(isConnecting && WiFi.status()==WL_CONNECTED){
    Serial.print("STA connected IP: "); Serial.println(WiFi.localIP());
    wifi_connected = true;
    isConnecting = false;
  } else if(isConnecting && WiFi.status()==WL_CONNECT_FAILED){
    Serial.println("STA failed");
    isConnecting = false;
  }
  if(wifi_connected && millis()-lastSend > 10000){
    sendSimulatedData();
    lastSend = millis();
  }
}
