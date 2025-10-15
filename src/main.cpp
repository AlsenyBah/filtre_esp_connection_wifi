#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <ArduinoJson.h>

WebServer server(80);
Preferences preferences;

const char* AP_SSID = "FiltreAir";
const char* AP_PWD  = nullptr; // AP ouvert
bool wifi_connected = false;
bool isConnecting = false; // pour éviter les boucles STA

// ---------- Preferences ----------
bool hasSavedWifi() {
  preferences.begin("wifi", true);
  bool ok = preferences.isKey("ssid") && preferences.isKey("pwd");
  preferences.end();
  return ok;
}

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

// ---------- HTML ----------
String generateWiFiOptions() {
  String options = "";
  int n = WiFi.scanNetworks();
  if(n == 0){
    options += "<option>Aucun réseau détecté</option>";
  } else {
    for(int i = 0; i < n; ++i){
      String ssid = WiFi.SSID(i);
      options += "<option value=\"" + ssid + "\">" + ssid + " (" + String(WiFi.RSSI(i)) + " dBm)</option>";
    }
  }
  return options;
}

String INDEX_HTML() {
  String html = R"rawliteral(
<!doctype html>
<html>
<head>
  <meta charset="utf-8">
  <title>Configurer Wi-Fi</title>
  <style>
    body{font-family:Arial;margin:20px;}
    label{display:block;margin-top:8px;}
    input, select{padding:6px;margin-top:4px;width:220px;}
    button{margin-top:10px;padding:8px 12px;background:#4caf50;color:white;border:none;border-radius:4px;}
  </style>
</head>
<body>
  <h2>Configuration Wi‑Fi</h2>
  <p>Choisissez un réseau et saisissez le mot de passe :</p>

  <form id="wifiForm">
    <label>Réseau Wi-Fi:
      <select id="ssid" name="ssid">
)rawliteral";
  html += generateWiFiOptions();
  html += R"rawliteral(
      </select>
    </label>
    <label>Mot de passe:
      <input id="pwd" name="pwd" type="password" placeholder="Mot de passe">
    </label>
    <button type="submit">Enregistrer et connecter</button>
  </form>

  <form id="disconnectForm" style="margin-top:15px;">
    <button type="submit">Se déconnecter du Wi-Fi</button>
  </form>

  <div id="message" style="margin-top:12px;color:#333;"></div>

<script>
document.getElementById('wifiForm').addEventListener('submit', async function(e){
  e.preventDefault();
  const ssid = document.getElementById('ssid').value;
  const pwd  = document.getElementById('pwd').value;
  if(!ssid){ alert('Sélectionnez un réseau'); return; }

  document.getElementById('message').innerText = 'Connexion en cours...';
  try {
    const res = await fetch('/connect', {
      method: 'POST',
      headers: {'Content-Type':'application/json'},
      body: JSON.stringify({ssid: ssid, pwd: pwd})
    });
    const j = await res.json();
    document.getElementById('message').innerText = j.success ? 
        'Connexion en cours...' : 'Erreur: ' + j.message;
  } catch(err) {
    document.getElementById('message').innerText = 'Erreur requête: ' + err;
  }
});

document.getElementById('disconnectForm').addEventListener('submit', async function(e){
  e.preventDefault();
  document.getElementById('message').innerText = 'Déconnexion...';
  try {
    const res = await fetch('/disconnect');
    const j = await res.json();
    document.getElementById('message').innerText = j.success ? 'Déconnecté.' : 'Erreur.';
  } catch(err) {
    document.getElementById('message').innerText = 'Erreur requête: ' + err;
  }
});
</script>
</body>
</html>
)rawliteral";
  return html;
}

// ---------- Handlers ----------
void handleRoot() { server.send(200, "text/html", INDEX_HTML()); }

void handleConnect() {
  if (server.method() != HTTP_POST) {
    server.send(405, "application/json", "{\"success\":false}");
    return;
  }
  if (isConnecting) {
    server.send(400, "application/json", "{\"success\":false,\"message\":\"Connexion en cours\"}");
    return;
  }

  String body = server.arg("plain");
  DynamicJsonDocument doc(1024);
  auto err = deserializeJson(doc, body);
  if (err) {
    server.send(400, "application/json", "{\"success\":false,\"message\":\"JSON invalide\"}");
    return;
  }

  const char* ssid = doc["ssid"];
  const char* pwd  = doc["pwd"];
  if (!ssid || strlen(ssid) == 0) {
    server.send(400, "application/json", "{\"success\":false,\"message\":\"SSID manquant\"}");
    return;
  }

  saveWifiCredentials(String(ssid), String(pwd));
  server.send(200, "application/json", "{\"success\":true}");

  Serial.println("Tentative de connexion STA...");
  WiFi.disconnect(); // déconnecter l'ancien réseau
  isConnecting = true;
  WiFi.begin(ssid, pwd);
}

void handleDisconnect() {
  WiFi.disconnect(true);
  clearSavedWifi();
  wifi_connected = false;
  isConnecting = false;
  server.send(200, "application/json", "{\"success\":true}");
  Serial.println("Wi-Fi déconnecté et identifiants effacés.");
}

// ---------- setup ----------
void setup() {
  Serial.begin(115200);
  delay(200);

  WiFi.mode(WIFI_AP_STA);
  if (AP_PWD && strlen(AP_PWD) > 0)
    WiFi.softAP(AP_SSID, AP_PWD);
  else
    WiFi.softAP(AP_SSID);

  IPAddress ip = WiFi.softAPIP();
  Serial.print("AP actif, IP: "); Serial.println(ip);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/connect", HTTP_POST, handleConnect);
  server.on("/disconnect", HTTP_GET, handleDisconnect);
  server.begin();

  // tentative de connexion initiale seulement si identifiants sauvegardés
  String ssid, pwd;
  if (loadWifiCredentials(ssid, pwd)) {
    Serial.printf("Tentative connexion au SSID '%s' ...\n", ssid.c_str());
    WiFi.begin(ssid, pwd);
    isConnecting = true;
  }
}

// ---------- loop ----------
void loop() {
  server.handleClient();

  // vérifier connexion STA
  if (isConnecting && WiFi.status() == WL_CONNECTED) {
    Serial.print("Connecté au STA ! IP: "); Serial.println(WiFi.localIP());
    wifi_connected = true;
    isConnecting = false;
  } else if (isConnecting && WiFi.status() == WL_CONNECT_FAILED) {
    Serial.println("Échec connexion STA");
    isConnecting = false;
  }
}





// #include <Arduino.h>
// #include <WiFi.h>
// #include <WebServer.h>
// #include <Preferences.h>
// #include <ArduinoJson.h>
// #include <BLEDevice.h>
// #include <BLEServer.h>
// #include <BLEUtils.h>
// #include <BLE2902.h>

// // -------------------------
// // Déclarations globales
// // -------------------------
// WebServer server(80);
// Preferences preferences;

// const char* AP_SSID = "FiltreAir";
// const char* AP_PWD  = nullptr; // AP ouvert
// bool wifi_connected = false;
// bool isConnecting = false; // éviter boucles STA

// // -------------------------
// // BLE : Déclarations
// // -------------------------
// BLEServer* bleServer = nullptr;
// BLECharacteristic* bleCharacteristic = nullptr;
// bool deviceConnected = false;

// // UUIDs arbitraires (on peux les changer si tu veux)
// #define SERVICE_UUID           "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
// #define CHARACTERISTIC_UUID_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"

// // -------------------------
// // Fonctions Wi-Fi (Preferences)
// // -------------------------
// bool hasSavedWifi() {
//   preferences.begin("wifi", true);
//   bool ok = preferences.isKey("ssid") && preferences.isKey("pwd");
//   preferences.end();
//   return ok;
// }

// void saveWifiCredentials(const String& ssid, const String& pwd) {
//   preferences.begin("wifi", false);
//   preferences.putString("ssid", ssid);
//   preferences.putString("pwd", pwd);
//   preferences.end();
// }

// bool loadWifiCredentials(String &out_ssid, String &out_pwd) {
//   preferences.begin("wifi", true);
//   if (!preferences.isKey("ssid")) { preferences.end(); return false; }
//   out_ssid = preferences.getString("ssid", "");
//   out_pwd  = preferences.getString("pwd", "");
//   preferences.end();
//   return true;
// }

// void clearSavedWifi() {
//   preferences.begin("wifi", false);
//   preferences.remove("ssid");
//   preferences.remove("pwd");
//   preferences.end();
// }

// // -------------------------
// // Génération du HTML Wi-Fi
// // -------------------------
// String generateWiFiOptions() {
//   String options = "";
//   int n = WiFi.scanNetworks();
//   if(n == 0){
//     options += "<option>Aucun réseau détecté</option>";
//   } else {
//     for(int i = 0; i < n; ++i){
//       String ssid = WiFi.SSID(i);
//       options += "<option value=\"" + ssid + "\">" + ssid + " (" + String(WiFi.RSSI(i)) + " dBm)</option>";
//     }
//   }
//   return options;
// }

// String INDEX_HTML() {
//   String html = R"rawliteral(
// <!doctype html>
// <html>
// <head>
//   <meta charset="utf-8">
//   <title>Configurer Wi-Fi</title>
//   <style>
//     body{font-family:Arial;margin:20px;}
//     label{display:block;margin-top:8px;}
//     input, select{padding:6px;margin-top:4px;width:220px;}
//     button{margin-top:10px;padding:8px 12px;background:#4caf50;color:white;border:none;border-radius:4px;}
//   </style>
// </head>
// <body>
//   <h2>Configuration Wi-Fi</h2>
//   <p>Choisissez un réseau et saisissez le mot de passe :</p>

//   <form id="wifiForm">
//     <label>Réseau Wi-Fi:
//       <select id="ssid" name="ssid">
// )rawliteral";
//   html += generateWiFiOptions();
//   html += R"rawliteral(
//       </select>
//     </label>
//     <label>Mot de passe:
//       <input id="pwd" name="pwd" type="password" placeholder="Mot de passe">
//     </label>
//     <button type="submit">Enregistrer et connecter</button>
//   </form>

//   <form id="disconnectForm" style="margin-top:15px;">
//     <button type="submit">Se déconnecter du Wi-Fi</button>
//   </form>

//   <div id="message" style="margin-top:12px;color:#333;"></div>

// <script>
// document.getElementById('wifiForm').addEventListener('submit', async function(e){
//   e.preventDefault();
//   const ssid = document.getElementById('ssid').value;
//   const pwd  = document.getElementById('pwd').value;
//   if(!ssid){ alert('Sélectionnez un réseau'); return; }

//   document.getElementById('message').innerText = 'Connexion en cours...';
//   try {
//     const res = await fetch('/connect', {
//       method: 'POST',
//       headers: {'Content-Type':'application/json'},
//       body: JSON.stringify({ssid: ssid, pwd: pwd})
//     });
//     const j = await res.json();
//     document.getElementById('message').innerText = j.success ? 
//         'Connexion en cours...' : 'Erreur: ' + j.message;
//   } catch(err) {
//     document.getElementById('message').innerText = 'Erreur requête: ' + err;
//   }
// });

// document.getElementById('disconnectForm').addEventListener('submit', async function(e){
//   e.preventDefault();
//   document.getElementById('message').innerText = 'Déconnexion...';
//   try {
//     const res = await fetch('/disconnect');
//     const j = await res.json();
//     document.getElementById('message').innerText = j.success ? 'Déconnecté.' : 'Erreur.';
//   } catch(err) {
//     document.getElementById('message').innerText = 'Erreur requête: ' + err;
//   }
// });
// </script>
// </body>
// </html>
// )rawliteral";
//   return html;
// }

// // -------------------------
// // Handlers HTTP
// // -------------------------
// void handleRoot() { server.send(200, "text/html", INDEX_HTML()); }

// void handleConnect() {
//   if (server.method() != HTTP_POST) {
//     server.send(405, "application/json", "{\"success\":false}");
//     return;
//   }
//   if (isConnecting) {
//     server.send(400, "application/json", "{\"success\":false,\"message\":\"Connexion en cours\"}");
//     return;
//   }

//   String body = server.arg("plain");
//   DynamicJsonDocument doc(1024);
//   auto err = deserializeJson(doc, body);
//   if (err) {
//     server.send(400, "application/json", "{\"success\":false,\"message\":\"JSON invalide\"}");
//     return;
//   }

//   const char* ssid = doc["ssid"];
//   const char* pwd  = doc["pwd"];
//   if (!ssid || strlen(ssid) == 0) {
//     server.send(400, "application/json", "{\"success\":false,\"message\":\"SSID manquant\"}");
//     return;
//   }

//   saveWifiCredentials(String(ssid), String(pwd));
//   server.send(200, "application/json", "{\"success\":true}");

//   Serial.println("Tentative de connexion STA...");
//   WiFi.disconnect(); 
//   isConnecting = true;
//   WiFi.begin(ssid, pwd);
// }

// void handleDisconnect() {
//   WiFi.disconnect(true);
//   clearSavedWifi();
//   wifi_connected = false;
//   isConnecting = false;
//   server.send(200, "application/json", "{\"success\":true}");
//   Serial.println("Wi-Fi déconnecté et identifiants effacés.");
// }

// // -------------------------
// // BLE Callback
// // -------------------------
// class BLECallbackHandler: public BLECharacteristicCallbacks {
//   void onWrite(BLECharacteristic *pCharacteristic) override {
//     std::string rxValue = pCharacteristic->getValue();
//     if (rxValue.length() > 0) {
//       Serial.print("Données BLE reçues: ");
//       Serial.println(rxValue.c_str());

//       DynamicJsonDocument doc(256);
//       auto err = deserializeJson(doc, rxValue);
//       if (!err) {
//         String ssid = doc["ssid"].as<String>();
//         String pwd  = doc["pwd"].as<String>();
//         if (ssid.length() > 0) {
//           Serial.printf("Connexion via BLE -> SSID: %s\n", ssid.c_str());
//           saveWifiCredentials(ssid, pwd);
//           WiFi.disconnect(true);
//           delay(100);
//           WiFi.begin(ssid.c_str(), pwd.c_str());
//           isConnecting = true;
//         } else {
//           Serial.println("SSID vide !");
//         }
//       } else {
//         Serial.println("JSON invalide reçu via BLE");
//       }
//     }
//   }
// };

// // -------------------------
// // Setup principal
// // -------------------------
// void setup() {
//   Serial.begin(115200);
//   delay(200);

//   WiFi.mode(WIFI_AP_STA);
//   if (AP_PWD && strlen(AP_PWD) > 0)
//     WiFi.softAP(AP_SSID, AP_PWD);
//   else
//     WiFi.softAP(AP_SSID);

//   IPAddress ip = WiFi.softAPIP();
//   Serial.print("AP actif, IP: "); Serial.println(ip);

//   server.on("/", HTTP_GET, handleRoot);
//   server.on("/connect", HTTP_POST, handleConnect);
//   server.on("/disconnect", HTTP_GET, handleDisconnect);
//   server.begin();

//   // Connexion initiale si identifiants enregistrés
//   String ssid, pwd;
//   if (loadWifiCredentials(ssid, pwd)) {
//     Serial.printf("Tentative connexion au SSID '%s' ...\n", ssid.c_str());
//     WiFi.begin(ssid, pwd);
//     isConnecting = true;
//   }

//   // ---------- Initialisation BLE ----------
//   Serial.println("Initialisation du Bluetooth BLE...");
//   BLEDevice::init("ESP32_FiltreAir");
//   bleServer = BLEDevice::createServer();

//   BLEService *service = bleServer->createService(SERVICE_UUID);
//   bleCharacteristic = service->createCharacteristic(
//                         CHARACTERISTIC_UUID_RX,
//                         BLECharacteristic::PROPERTY_WRITE
//                       );
//   bleCharacteristic->setCallbacks(new BLECallbackHandler());
//   service->start();

//   BLEAdvertising *advertising = BLEDevice::getAdvertising();
//   advertising->addServiceUUID(SERVICE_UUID);
//   advertising->start();

//   Serial.println("BLE actif. Connecte-toi et envoie JSON {\"ssid\":\"...\",\"pwd\":\"...\"}");
// }

// // -------------------------
// // Boucle principale
// // -------------------------
// void loop() {
//   server.handleClient();

//   // Vérifie la connexion STA
//   if (isConnecting && WiFi.status() == WL_CONNECTED) {
//     Serial.print("Connecté au STA ! IP: "); Serial.println(WiFi.localIP());
//     wifi_connected = true;
//     isConnecting = false;
//   } else if (isConnecting && WiFi.status() == WL_CONNECT_FAILED) {
//     Serial.println("Échec connexion STA");
//     isConnecting = false;
//   }
// }
