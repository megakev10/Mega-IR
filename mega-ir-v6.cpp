/*MEGA IR GATEWAY - v5.0 TV ONLY + WiFi Web Control
  Mega-Ique Digital
 
  LIBRAIRIES REQUISES (Library Manager Arduino IDE) :
    - IRremote by shirriff   (v4.x)
    - Preferences            (incluse ESP32)
    - WiFi                   (incluse ESP32)
    - WebServer              (incluse ESP32)
 
  UTILISATION :
 
    1. Mettre ton SSID et mot de passe WiFi ci-dessous
    2. Uploader sur l'ESP32
    3. Ouvrir le Serial Monitor a 115200 bauds
    4. L'ESP32 affiche son adresse IP
   5. Ouvrir cette IP dans un navigateur sur le meme WiFi
 */

#define IR_RECEIVE_PIN 14
#define IR_SEND_PIN    5
#include <IRremote.hpp>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>


// ============================================================
//   !! METTRE TES IDENTIFIANTS WIFI ICI !!
// ============================================================
const char* WIFI_SSID     = "laptop de Andersson";
const char* WIFI_PASSWORD = "Death Note";
// ============================================================


Preferences preferences;
WebServer   server(80);

// ─── Structures ──────────────────────────────────────────────

struct IRCommand {
  decode_type_t protocol;
  uint32_t      address;
  uint32_t      command;
  char          name[32];
  bool          isValid;
};

#define MAX_COMMANDS_PER_DEVICE 30
struct TVDevice {
  char      deviceName[32];
  char      brand[32];
  int       deviceId;
  IRCommand commands[MAX_COMMANDS_PER_DEVICE];
  int       commandCount;
  bool      isActive;
};

struct MacroStep {
  int  deviceId;
  char commandName[32];
  int  delayMs;
};

#define MAX_MACRO_STEPS 10
struct Macro {
  char      name[32];
  MacroStep steps[MAX_MACRO_STEPS];
  int       stepCount;
  bool      isActive;
};

#define MAX_GROUP_DEVICES 5
struct DeviceGroup {
  char name[32];
  int  deviceIds[MAX_GROUP_DEVICES];
  int  deviceCount;
  bool isActive;
};

struct Favorite {
  char shortcut[8];
  int  deviceId;
  char commandName[32];
  bool isActive;
};

struct IRTimer {
  unsigned long targetTime;
  int           deviceId;
  char          commandName[32];
  bool          isActive;
};

// ─── Variables globales ───────────────────────────────────────

#define MAX_DEVICES   10
#define MAX_MACROS     5
#define MAX_GROUPS     5
#define MAX_FAVORITES 10
#define MAX_TIMERS     5

TVDevice    devices[MAX_DEVICES];
int         deviceCount        = 0;
int         currentDeviceIndex = -1;

Macro       macros[MAX_MACROS];
int         macroCount         = 0;

DeviceGroup groups[MAX_GROUPS];
int         groupCount         = 0;

Favorite    favorites[MAX_FAVORITES];
int         favoriteCount      = 0;

IRTimer     timers[MAX_TIMERS];
int         timerCount         = 0;

enum Mode { MODE_IDLE, MODE_LEARN };
unsigned long lastSignalMs = 0;  // anti-doublon
#define MIN_SIGNAL_GAP_MS 400
Mode currentMode          = MODE_IDLE;
int  learningCommandIndex = 0;

// Signal capture en attente de nom
// Le navigateur poll /learn_status pour recuperer ces infos
struct CaptureState {
  bool          hasPending;      // true = signal capture, attend un NAME
  decode_type_t protocol;
  uint32_t      address;
  uint32_t      command;
  int           totalCaptured;   // nb total de commandes capturees cette session
} capture = { false, UNKNOWN, 0, 0, 0 };

// ─── Declarations anticipees ──────────────────────────────────
// En C++ le compilateur lit de haut en bas : toute fonction
// appelee avant sa definition doit etre declaree ici.
void        sendIRCommand(IRCommand* cmd);
void        saveDevices();
void        saveMacros();
void        saveGroups();
void        saveFavorites();
String      executeCommand(String cmd);
String      buildJsonStatus();
void        handleLearnedSignal();
void        checkTimers();
// Appareils
String      cmdAddDevice(String info);
String      cmdSelectDevice(int id);
String      cmdDeleteDevice(int id);
String      cmdSendCommand(String cmdName);
// Apprentissage
String      cmdStartLearn();
String      cmdStopLearn();
String      cmdNameCommand(String name);
// Macros
String      cmdMacroCreate(String name);
String      cmdMacroAdd(String params);
String      cmdMacroRun(String name);
String      cmdMacroDelete(String name);
// Groupes
String      cmdGroupCreate(String name);
String      cmdGroupAdd(String params);
String      cmdGroupSend(String params);
String      cmdGroupDelete(String name);
// Favoris
String      cmdFavAdd(String params);
String      cmdFavExec(String sc);
String      cmdFavDelete(String sc);
// Timers
String      cmdTimerAdd(String params);
String      cmdTimerDelete(int index);
// Affichage Serial Monitor
void        printMenu();
void        printStatus();
void        listDevices();
void        showCurrentDeviceCommands();
void        listMacros();
void        listGroups();
void        listFavorites();
void        listTimers();
// Export profil
String      protoName(decode_type_t p);
String      makeVarName(String brand, String model);
String      makeFileName(String brand, String model);

// ── Profils IR pre-appris ─────────────────────────────────────
// Le #include DOIT etre ici — apres les structs et variables,
// sinon TVDevice / IRCommand / deviceCount ne sont pas encore connus.
// Copier les fichiers .h dans le meme dossier que ce .ino :
#include "TELEFUNKEN_TV_profile_3.h"
#include "LG_TELEVISION_profile.h" 
// #include "Samsung_TV65_profile.h"
// #include "LG_TV_profile.h"

// ══════════════════════════════════════════════════════════════
//   PAGE WEB EMBARQUEE
// ══════════════════════════════════════════════════════════════

const char INDEX_HTML[] PROGMEM = R"=====(
<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>MEGA IR GATEWAY</title>
<style>
:root{--bg:#080c10;--panel:#0d1520;--panel2:#111d2e;--border:#1a3a5c;--accent:#00d4ff;--accent2:#ff6b35;--accent3:#39ff14;--text:#c8dff0;--muted:#4a6a85;--danger:#ff3355;--warn:#ffc107;--font-mono:'Courier New',monospace;--font-main:'Arial',sans-serif}
*{margin:0;padding:0;box-sizing:border-box}
body{background:var(--bg);color:var(--text);font-family:var(--font-main);min-height:100vh;overflow-x:hidden;background-image:radial-gradient(ellipse at 20% 0%,rgba(0,80,120,.15) 0%,transparent 60%),radial-gradient(ellipse at 80% 100%,rgba(0,50,80,.1) 0%,transparent 60%)}
body::before{content:'';position:fixed;inset:0;background-image:linear-gradient(rgba(0,212,255,.03) 1px,transparent 1px),linear-gradient(90deg,rgba(0,212,255,.03) 1px,transparent 1px);background-size:40px 40px;pointer-events:none;z-index:0}
header{position:relative;z-index:10;display:flex;align-items:center;justify-content:space-between;padding:14px 24px;background:linear-gradient(180deg,rgba(0,212,255,.06) 0%,transparent 100%);border-bottom:1px solid var(--border);flex-wrap:wrap;gap:10px}
.logo{display:flex;align-items:center;gap:12px}
.logo-icon{width:40px;height:40px;background:linear-gradient(135deg,var(--accent),#0066aa);border-radius:8px;display:flex;align-items:center;justify-content:center;font-size:20px;box-shadow:0 0 20px rgba(0,212,255,.4);animation:pglow 3s ease-in-out infinite}
@keyframes pglow{0%,100%{box-shadow:0 0 20px rgba(0,212,255,.4)}50%{box-shadow:0 0 35px rgba(0,212,255,.7)}}
.logo h1{font-size:18px;font-weight:700;letter-spacing:3px;color:var(--accent);text-transform:uppercase}
.logo span{font-family:var(--font-mono);font-size:10px;color:var(--muted)}
.sstatus{display:flex;align-items:center;gap:8px;font-family:var(--font-mono);font-size:12px}
.sdot{width:8px;height:8px;border-radius:50%;background:var(--accent3);box-shadow:0 0 8px var(--accent3);animation:blink 2s infinite}
@keyframes blink{0%,100%{opacity:1}50%{opacity:.4}}
.layout{position:relative;z-index:1;display:grid;grid-template-columns:240px 1fr 300px;height:calc(100vh - 65px)}
@media(max-width:900px){.layout{grid-template-columns:1fr;height:auto}}
.sidebar-l{border-right:1px solid var(--border);display:flex;flex-direction:column;overflow:hidden}
.sidebar-r{border-left:1px solid var(--border);display:flex;flex-direction:column}
.sec-title{padding:10px 14px;font-size:10px;font-weight:700;letter-spacing:2px;text-transform:uppercase;color:var(--muted);background:rgba(0,0,0,.2);border-bottom:1px solid var(--border);display:flex;align-items:center;justify-content:space-between}
.badge{background:var(--accent);color:var(--bg);font-size:10px;padding:1px 6px;border-radius:2px;font-family:var(--font-mono)}
.stat-grid{display:grid;grid-template-columns:1fr 1fr;gap:6px;padding:10px}
.stat-box{background:rgba(0,0,0,.3);border:1px solid var(--border);border-radius:6px;padding:8px;text-align:center}
.stat-val{font-family:var(--font-mono);font-size:20px;color:var(--accent);font-weight:bold}
.stat-lbl{font-size:9px;color:var(--muted);letter-spacing:1px}
.dev-list{overflow-y:auto;flex:1}
.dev-item{padding:9px 14px;display:flex;align-items:center;gap:8px;cursor:pointer;border-left:3px solid transparent;transition:all .15s;font-size:13px}
.dev-item:hover{background:rgba(0,212,255,.05);border-left-color:var(--muted)}
.dev-item.active{background:rgba(0,212,255,.08);border-left-color:var(--accent);color:var(--accent)}
.dev-info{flex:1;min-width:0}
.dev-name{font-weight:600;font-size:12px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.dev-brand{font-size:10px;color:var(--muted);font-family:var(--font-mono)}
.add-form{padding:10px 14px;border-top:1px solid var(--border);display:flex;flex-direction:column;gap:6px}
input,select{background:var(--bg);border:1px solid var(--border);color:var(--text);font-family:var(--font-mono);font-size:12px;padding:6px 8px;border-radius:4px;outline:none;transition:border-color .2s;width:100%}
input:focus,select:focus{border-color:var(--accent)}
.row{display:flex;gap:6px}.row input{flex:1}
button{cursor:pointer;font-family:var(--font-main);font-weight:700;font-size:12px;border:none;border-radius:4px;padding:6px 12px;transition:all .2s;text-transform:uppercase;letter-spacing:.5px}
.btn-p{background:var(--accent);color:var(--bg)}.btn-p:hover{filter:brightness(1.2)}
.btn-d{background:rgba(255,51,85,.15);color:var(--danger);border:1px solid rgba(255,51,85,.3)}.btn-d:hover{background:var(--danger);color:#fff}
.btn-w{background:rgba(255,193,7,.15);color:var(--warn);border:1px solid rgba(255,193,7,.3)}
.btn-g{background:transparent;color:var(--muted);border:1px solid var(--border)}.btn-g:hover{color:var(--text);border-color:var(--text)}
.center{display:flex;flex-direction:column;overflow:hidden}
.tabs{display:flex;border-bottom:1px solid var(--border);background:rgba(0,0,0,.2);overflow-x:auto}
.tab{padding:11px 16px;background:transparent;border:none;border-bottom:2px solid transparent;color:var(--muted);font-family:var(--font-main);font-weight:600;font-size:12px;letter-spacing:1px;cursor:pointer;text-transform:uppercase;white-space:nowrap;transition:all .2s}
.tab:hover{color:var(--text)}.tab.on{color:var(--accent);border-bottom-color:var(--accent)}
.pane{display:none;flex:1;overflow-y:auto;padding:16px;flex-direction:column;gap:12px}.pane.on{display:flex}
.remote-wrap{display:flex;justify-content:center;padding:10px 0}
.remote-body{background:linear-gradient(180deg,#1a2535 0%,#0d1520 100%);border:1px solid var(--border);border-radius:20px;padding:18px 14px;width:240px;box-shadow:0 8px 32px rgba(0,0,0,.5)}
.remote-hdr{text-align:center;margin-bottom:14px;padding-bottom:12px;border-bottom:1px solid var(--border)}
.remote-brand{font-family:var(--font-mono);font-size:10px;color:var(--accent);letter-spacing:3px;text-transform:uppercase}
.remote-model{font-size:11px;color:var(--muted);margin-top:2px;font-family:var(--font-mono)}
.remote-empty{text-align:center;padding:30px 0;color:var(--muted);font-size:12px}
.rsec{margin-bottom:10px}
.rsec-lbl{font-size:8px;letter-spacing:2px;color:var(--muted);text-transform:uppercase;text-align:center;margin-bottom:6px;opacity:.6}
.rrow{display:flex;justify-content:center;gap:5px;margin-bottom:5px}
.ib{background:rgba(255,255,255,.04);border:1px solid rgba(255,255,255,.08);color:var(--text);border-radius:7px;padding:0;cursor:pointer;font-family:var(--font-mono);font-size:10px;transition:all .15s;display:flex;align-items:center;justify-content:center;text-align:center;line-height:1.2}
.ib.big{width:52px;height:52px;font-size:20px;border-radius:50%}
.ib.med{width:44px;height:36px;font-size:11px}
.ib.sml{width:34px;height:30px;font-size:10px}
.ib.wide{width:80px;height:30px;font-size:11px}
.ib.dyn{min-width:34px;height:32px;padding:0 8px;font-size:10px;border-radius:6px}
.ib:hover{border-color:var(--accent);color:var(--accent);background:rgba(0,212,255,.08);box-shadow:0 0 10px rgba(0,212,255,.15)}.ib:active{transform:scale(.92)}
.ib.pwr{border-color:rgba(255,51,85,.5);color:var(--danger);background:rgba(255,51,85,.08)}
.ib.pwr:hover{background:rgba(255,51,85,.2)}
.ib.nav-ok{border-radius:50%;background:rgba(0,212,255,.08);border-color:rgba(0,212,255,.3)}
.dpad{display:grid;grid-template-columns:1fr 1fr 1fr;grid-template-rows:1fr 1fr 1fr;width:104px;height:104px;gap:3px;margin:0 auto 8px}
.dpad .ib{width:100%;height:100%;border-radius:4px}
.dyn-row{display:flex;flex-wrap:wrap;justify-content:center;gap:4px;margin-bottom:5px}
.learn-box{background:var(--panel);border:1px solid var(--border);border-radius:8px;padding:14px;display:flex;align-items:center;gap:12px}
.learn-icon{width:44px;height:44px;border-radius:50%;background:rgba(0,212,255,.1);border:2px solid var(--border);display:flex;align-items:center;justify-content:center;font-size:20px;transition:all .3s;flex-shrink:0}
.learn-icon.on{border-color:var(--accent3);background:rgba(57,255,20,.1);animation:plrn 1s ease-in-out infinite}
@keyframes plrn{0%,100%{box-shadow:0 0 0 0 rgba(57,255,20,.4)}50%{box-shadow:0 0 0 10px rgba(57,255,20,0)}}
.learn-info h3{font-size:14px;font-weight:700;margin-bottom:2px}
.learn-info p{font-size:11px;color:var(--muted);font-family:var(--font-mono)}
.steps{display:flex;flex-direction:column;gap:5px}
.step{display:flex;align-items:center;gap:8px;padding:8px 12px;background:var(--panel);border:1px solid var(--border);border-radius:5px;font-size:12px;opacity:.5;transition:all .2s}
.step.cur{opacity:1;border-color:var(--accent);background:rgba(0,212,255,.05)}
.step.done{opacity:.7;border-color:var(--accent3)}
.step-n{width:20px;height:20px;border-radius:50%;background:var(--border);display:flex;align-items:center;justify-content:center;font-size:10px;font-family:var(--font-mono);flex-shrink:0}
.step.cur .step-n{background:var(--accent);color:var(--bg)}.step.done .step-n{background:var(--accent3);color:var(--bg)}
.capture{background:var(--panel);border:2px dashed var(--border);border-radius:12px;padding:28px 20px;text-align:center;transition:all .4s}
.capture.listen{border-color:var(--accent3);background:rgba(57,255,20,.03);animation:bglow 1.2s ease-in-out infinite}
@keyframes bglow{0%,100%{box-shadow:none}50%{box-shadow:0 0 28px rgba(57,255,20,.18)}}
.capture.got{border-color:var(--accent);border-style:solid;background:rgba(0,212,255,.05)}
.cap-icon{font-size:44px;margin-bottom:12px;display:block}
.cap-status{font-size:15px;font-weight:700;margin-bottom:6px}
.cap-proto{font-family:var(--font-mono);font-size:14px;color:var(--accent3);font-weight:bold;display:none;margin-bottom:4px}
.cap-detail{font-family:var(--font-mono);font-size:11px;color:var(--muted);display:none;margin-bottom:16px}
.name-row{display:none;flex-direction:column;align-items:center;gap:8px;margin-top:4px}
.name-row input{width:220px;font-size:14px;padding:8px 12px;text-align:center}
.name-row button{padding:8px 24px;font-size:13px}
.session-chips{display:flex;flex-wrap:wrap;gap:5px;margin-top:6px}
.macro-card{background:var(--panel);border:1px solid var(--border);border-radius:7px;overflow:hidden;margin-bottom:6px}
.macro-hdr{padding:10px 14px;display:flex;align-items:center;justify-content:space-between;cursor:pointer}
.macro-hdr:hover{background:rgba(255,255,255,.02)}
.macro-name{font-size:13px;font-weight:700}.macro-meta{font-family:var(--font-mono);font-size:10px;color:var(--muted)}.macro-actions{display:flex;gap:5px}
.macro-steps{padding:0 14px 10px;display:none}.macro-steps.open{display:block}
.mstep{display:flex;align-items:center;gap:6px;padding:4px 0;font-size:11px;font-family:var(--font-mono);color:var(--muted);border-bottom:1px solid rgba(26,58,92,.3)}.mstep:last-child{border:none}
.arr{color:var(--accent)}
.group-card{background:var(--panel);border:1px solid var(--border);border-radius:7px;padding:12px 14px;display:flex;align-items:center;justify-content:space-between;gap:10px;margin-bottom:6px}
.group-info h3{font-size:13px;font-weight:700}.group-info p{font-size:10px;color:var(--muted);font-family:var(--font-mono)}
.fav-grid{display:flex;flex-wrap:wrap;gap:6px}
.fav-chip{background:var(--panel2);border:1px solid var(--border);color:var(--accent2);border-radius:6px;padding:7px 12px;font-family:var(--font-mono);font-size:12px;cursor:pointer;transition:all .15s;display:flex;align-items:center;gap:6px}
.fav-chip:hover{border-color:var(--accent2);background:rgba(255,107,53,.08)}
.fav-chip button{background:none;border:none;color:var(--muted);cursor:pointer;font-size:12px;padding:0}
.timer-card{background:var(--panel);border:1px solid var(--border);border-radius:7px;padding:10px 14px;display:flex;align-items:center;justify-content:space-between;gap:10px;margin-bottom:6px}
.timer-cd{font-family:var(--font-mono);font-size:22px;color:var(--accent2);font-weight:bold;width:60px}
.timer-info{flex:1}.timer-tgt{font-size:12px;font-weight:600}.timer-cmd{font-size:10px;color:var(--muted);font-family:var(--font-mono)}
.clog{flex:1;overflow-y:auto;padding:10px;font-family:var(--font-mono);font-size:11px;line-height:1.7}
.ll{display:flex;gap:6px}.lt{color:var(--muted);flex-shrink:0;font-size:10px}
.ll.info .lm{color:var(--text)}.ll.ok .lm{color:var(--accent3)}.ll.err .lm{color:var(--danger)}.ll.snd .lm{color:var(--accent)}.ll.warn .lm{color:var(--warn)}.ll.sys .lm{color:var(--muted);font-style:italic}
.con-in{border-top:1px solid var(--border);padding:8px 10px;display:flex;gap:6px;background:rgba(0,0,0,.2)}
.prompt{color:var(--accent);font-family:var(--font-mono);font-size:12px;line-height:26px;flex-shrink:0}
#cin{flex:1;background:transparent;border:none;outline:none;color:var(--text);font-family:var(--font-mono);font-size:12px}
.modal-bg{position:fixed;inset:0;background:rgba(0,0,0,.7);backdrop-filter:blur(4px);z-index:100;display:none;align-items:center;justify-content:center}
.modal-bg.open{display:flex}
.modal{background:var(--panel);border:1px solid var(--border);border-radius:10px;padding:20px;width:340px;max-width:90vw}
.modal-title{font-size:14px;font-weight:700;color:var(--accent);margin-bottom:14px;letter-spacing:1px}
.fg{margin-bottom:10px}.fl{font-size:10px;letter-spacing:1px;color:var(--muted);margin-bottom:3px;display:block}
.mfoot{display:flex;gap:6px;justify-content:flex-end;margin-top:14px}.mfoot button{padding:7px 16px;font-size:12px}
.empty{text-align:center;padding:30px;color:var(--muted)}.empty .ei{font-size:36px;margin-bottom:8px}
.sec-hdr{display:flex;align-items:center;justify-content:space-between;margin-bottom:10px}
.sec-ttl{font-size:10px;letter-spacing:2px;text-transform:uppercase;color:var(--muted);font-weight:700}
::-webkit-scrollbar{width:3px}::-webkit-scrollbar-track{background:var(--bg)}::-webkit-scrollbar-thumb{background:var(--border);border-radius:2px}
.toast{position:fixed;bottom:20px;right:20px;background:var(--panel);border:1px solid var(--border);border-radius:7px;padding:10px 16px;font-family:var(--font-mono);font-size:12px;z-index:200;transform:translateY(60px);opacity:0;transition:all .3s;max-width:260px}
.toast.show{transform:translateY(0);opacity:1}.toast.ok{border-color:var(--accent3);color:var(--accent3)}.toast.err{border-color:var(--danger);color:var(--danger)}.toast.inf{border-color:var(--accent);color:var(--accent)}
</style>
</head>
<body>
<header>
  <div class="logo">
    <div class="logo-icon">📡</div>
    <div><h1>Mega IR Gateway</h1><span id="ip-label">v5.0 — Mega-Ique Digital</span></div>
  </div>
  <div class="sstatus"><div class="sdot" id="sdot"></div><span id="slabel">Connexion...</span></div>
</header>

<div class="layout">

<!-- SIDEBAR GAUCHE -->
<div class="sidebar-l">
  <div class="sec-title">Statut <span class="badge" id="dev-badge">0/10</span></div>
  <div class="stat-grid">
    <div class="stat-box"><div class="stat-val" id="s-dev">0</div><div class="stat-lbl">Appareils</div></div>
    <div class="stat-box"><div class="stat-val" id="s-mac">0</div><div class="stat-lbl">Macros</div></div>
    <div class="stat-box"><div class="stat-val" id="s-grp">0</div><div class="stat-lbl">Groupes</div></div>
    <div class="stat-box"><div class="stat-val" id="s-fav">0</div><div class="stat-lbl">Favoris</div></div>
  </div>
  <div class="sec-title">Appareils</div>
  <div class="dev-list" id="dev-list"><div class="empty"><div class="ei">📺</div><p>Aucun appareil</p></div></div>
  <div class="add-form">
    <input id="nb" placeholder="Marque (ex: Samsung)" />
    <div class="row">
      <input id="nm" placeholder="Modele (ex: TV65)" />
      <button class="btn-p" onclick="addDevice()">+ADD</button>
    </div>
  </div>
</div>

<!-- CENTRE -->
<div class="center">
  <div class="tabs">
    <button class="tab on" onclick="switchTab('remote',this)">🎮 Telecommande</button>
    <button class="tab" onclick="switchTab('learn',this)">🎓 Apprentissage</button>
    <button class="tab" onclick="switchTab('macros',this)">🎬 Macros</button>
    <button class="tab" onclick="switchTab('groups',this)">👥 Groupes</button>
    <button class="tab" onclick="switchTab('favs',this)">⭐ Favoris</button>
    <button class="tab" onclick="switchTab('timers',this)">⏰ Timers</button>
  </div>

  <!-- TELECOMMANDE DYNAMIQUE -->
  <div class="pane on" id="pane-remote">
    <div id="no-dev-msg" style="color:var(--muted);font-size:13px;padding:10px 0">← Selectionner un appareil</div>
    <div id="remote-area" style="display:none">
      <div class="remote-wrap">
        <div class="remote-body" id="dynamic-remote">
          <div class="remote-hdr">
            <div class="remote-brand" id="r-brand">—</div>
            <div class="remote-model" id="r-model">—</div>
          </div>
          <div id="remote-sections">
            <div class="remote-empty">Aucune commande apprise</div>
          </div>
        </div>
      </div>
    </div>
  </div>

  <!-- APPRENTISSAGE -->
  <div class="pane" id="pane-learn">
    <div class="learn-box">
      <div class="learn-icon" id="l-icon">🎓</div>
      <div class="learn-info">
        <h3 id="l-title">Mode Apprentissage</h3>
        <p id="l-sub">Selectionner un appareil, puis START</p>
      </div>
    </div>
    <div class="steps">
      <div class="step cur" id="ls1"><div class="step-n">1</div>Selectionner un appareil a gauche</div>
      <div class="step" id="ls2"><div class="step-n">2</div>Cliquer START LEARNING ci-dessous</div>
      <div class="step" id="ls3"><div class="step-n">3</div>Pointer la telecommande vers le recepteur IR (GPIO 14) et appuyer sur un bouton</div>
      <div class="step" id="ls4"><div class="step-n">4</div>Le protocole s'affiche — donner un nom et sauvegarder</div>
      <div class="step" id="ls5"><div class="step-n">5</div>Repeter 3-4 pour chaque bouton, puis STOP</div>
    </div>
    <div style="display:flex;gap:8px">
      <button class="btn-p" style="padding:9px 20px;font-size:13px" onclick="startLearn()">▶ Start Learning</button>
      <button class="btn-w" style="padding:9px 20px;font-size:13px" onclick="stopLearn()">■ Stop</button>
    </div>

    <!-- Zone de capture centrale -->
    <div class="capture" id="cap-area">
      <span class="cap-icon" id="cap-icon">📡</span>
      <div class="cap-status" id="cap-status" style="color:var(--muted)">En attente du mode apprentissage...</div>
      <div class="cap-proto" id="cap-proto"></div>
      <div class="cap-detail" id="cap-detail"></div>
      <div class="name-row" id="name-row">
        <input id="cmd-name" placeholder="Nom du bouton (ex: POWER, VOL+)" />
        <button class="btn-p" onclick="nameCmd()">💾 Sauvegarder</button>
      </div>
    </div>

    <div id="session-wrap" style="display:none">
      <div class="sec-ttl" style="margin-bottom:6px">✓ Appris cette session</div>
      <div class="session-chips" id="session-chips"></div>
    </div>
  </div>

  <!-- MACROS -->
  <div class="pane" id="pane-macros">
    <div class="sec-hdr"><span class="sec-ttl">Macros</span><button class="btn-p" onclick="openM('m-macro')">+ Creer</button></div>
    <div id="macro-list"><div class="empty"><div class="ei">🎬</div><p>Aucune macro</p></div></div>
  </div>

  <!-- GROUPES -->
  <div class="pane" id="pane-groups">
    <div class="sec-hdr"><span class="sec-ttl">Groupes</span><button class="btn-p" onclick="openM('m-group')">+ Creer</button></div>
    <div id="group-list"><div class="empty"><div class="ei">👥</div><p>Aucun groupe</p></div></div>
  </div>

  <!-- FAVORIS -->
  <div class="pane" id="pane-favs">
    <div class="sec-hdr"><span class="sec-ttl">Raccourcis</span><button class="btn-p" onclick="openM('m-fav')">+ Ajouter</button></div>
    <div class="fav-grid" id="fav-grid"><div class="empty" style="width:100%"><div class="ei">⭐</div><p>Aucun raccourci</p></div></div>
  </div>

  <!-- TIMERS -->
  <div class="pane" id="pane-timers">
    <div class="sec-hdr"><span class="sec-ttl">Commandes differees</span><button class="btn-p" onclick="openM('m-timer')">+ Ajouter</button></div>
    <div id="timer-list"><div class="empty"><div class="ei">⏰</div><p>Aucun timer</p></div></div>
  </div>
</div>

<!-- CONSOLE -->
<div class="sidebar-r">
  <div class="sec-title">Console <button class="btn-g" style="padding:3px 8px;font-size:9px" onclick="clearLog()">CLEAR</button></div>
  <div class="clog" id="clog"></div>
  <div class="con-in">
    <span class="prompt">›</span>
    <input type="text" id="cin" placeholder="Commande brute..." onkeydown="ckey(event)" />
  </div>
</div>
</div>

<!-- MODALS -->
<div class="modal-bg" id="m-macro"><div class="modal">
  <div class="modal-title">🎬 Creer une Macro</div>
  <div class="fg"><label class="fl">Nom</label><input id="mac-name" placeholder="ex: Cinema, BonneNuit" /></div>
  <div class="mfoot"><button class="btn-g" onclick="closeM('m-macro')">Annuler</button><button class="btn-p" onclick="createMacro()">Creer</button></div>
</div></div>
<div class="modal-bg" id="m-mac-step"><div class="modal">
  <div class="modal-title">➕ Ajouter une etape</div>
  <input type="hidden" id="step-mac" />
  <div class="fg"><label class="fl">Appareil</label><select id="step-dev"></select></div>
  <div class="fg"><label class="fl">Commande</label><input id="step-cmd" placeholder="ex: POWER" /></div>
  <div class="fg"><label class="fl">Delai apres (ms)</label><input id="step-dly" type="number" value="500" min="0" /></div>
  <div class="mfoot"><button class="btn-g" onclick="closeM('m-mac-step')">Annuler</button><button class="btn-p" onclick="addMacStep()">Ajouter</button></div>
</div></div>
<div class="modal-bg" id="m-group"><div class="modal">
  <div class="modal-title">👥 Creer un Groupe</div>
  <div class="fg"><label class="fl">Nom</label><input id="grp-name" placeholder="ex: Salon, Chambre" /></div>
  <div class="mfoot"><button class="btn-g" onclick="closeM('m-group')">Annuler</button><button class="btn-p" onclick="createGroup()">Creer</button></div>
</div></div>
<div class="modal-bg" id="m-grp-send"><div class="modal">
  <div class="modal-title">📡 Envoyer au Groupe</div>
  <input type="hidden" id="gs-name" />
  <div class="fg"><label class="fl">Commande</label><input id="gs-cmd" placeholder="ex: POWER" /></div>
  <div class="mfoot"><button class="btn-g" onclick="closeM('m-grp-send')">Annuler</button><button class="btn-p" onclick="sendGrpCmd()">Envoyer</button></div>
</div></div>
<div class="modal-bg" id="m-fav"><div class="modal">
  <div class="modal-title">⭐ Ajouter un Favori</div>
  <div class="fg"><label class="fl">Raccourci (ex: F1)</label><input id="fav-sc" placeholder="F1" maxlength="7" /></div>
  <div class="fg"><label class="fl">Appareil</label><select id="fav-dev"></select></div>
  <div class="fg"><label class="fl">Commande</label><input id="fav-cmd" placeholder="ex: POWER" /></div>
  <div class="mfoot"><button class="btn-g" onclick="closeM('m-fav')">Annuler</button><button class="btn-p" onclick="addFav()">Sauvegarder</button></div>
</div></div>
<div class="modal-bg" id="m-timer"><div class="modal">
  <div class="modal-title">⏰ Ajouter un Timer</div>
  <div class="fg"><label class="fl">Delai (secondes)</label><input id="tmr-sec" type="number" placeholder="60" min="1" /></div>
  <div class="fg"><label class="fl">Appareil</label><select id="tmr-dev"></select></div>
  <div class="fg"><label class="fl">Commande</label><input id="tmr-cmd" placeholder="ex: POWER" /></div>
  <div class="mfoot"><button class="btn-g" onclick="closeM('m-timer')">Annuler</button><button class="btn-p" onclick="addTimer()">Programmer</button></div>
</div></div>

<div class="toast" id="toast"></div>

<script>
// ══════════════════════════════════════════════════════
//  ETAT LOCAL
// ══════════════════════════════════════════════════════
const S = { devices:[], selected:-1, macros:[], groups:[], favs:[], timers:[], learning:false };
let sessionLearned = [];
let learnPollTimer = null;   // intervalle de polling pendant apprentissage
let lastCaptureIndex = -1;   // index du dernier signal capture, pour eviter les doublons

// ══════════════════════════════════════════════════════
//  INITIALISATION
// ══════════════════════════════════════════════════════
window.onload = async () => {
  document.getElementById('ip-label').textContent = 'v5.0 — ' + window.location.hostname;
  await loadState();
  document.getElementById('sdot').className = 'sdot';
  document.getElementById('sdot').style.cssText = 'background:var(--accent3);box-shadow:0 0 8px var(--accent3);animation:blink 2s infinite';
  document.getElementById('slabel').textContent = window.location.hostname;
  log('ok', 'Connecte a ' + window.location.hostname);
};

// ══════════════════════════════════════════════════════
//  API — toutes les commandes passent par POST /cmd
// ══════════════════════════════════════════════════════
async function api(cmd, silent) {
  try {
    const r = await fetch('/cmd', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ cmd: cmd }),
      signal: AbortSignal.timeout(5000)
    });
    const d = await r.json();
    if (!silent) {
      log('snd', '> ' + cmd);
      if (d.response) log('info', d.response);
    }
    return d;
  } catch(e) {
    if (!silent) log('err', 'Erreur reseau : ' + e.message);
    return null;
  }
}

// ══════════════════════════════════════════════════════
//  CHARGEMENT ETAT
// ══════════════════════════════════════════════════════
async function loadState() {
  try {
    const r = await fetch('/state');
    const d = await r.json();
    S.devices  = d.devices  || [];
    S.macros   = d.macros   || [];
    S.groups   = d.groups   || [];
    S.favs     = d.favs     || [];
    S.timers   = d.timers   || [];
    S.selected = (d.selected !== undefined) ? d.selected : -1;
    renderAll();
  } catch(e) {
    log('err', 'Impossible de charger l\'etat : ' + e.message);
  }
}

// ══════════════════════════════════════════════════════
//  RENDU INTERFACE
// ══════════════════════════════════════════════════════
function renderAll() { renderDevs(); renderRemote(); renderCmds(); renderMacros(); renderGroups(); renderFavs(); renderTimers(); renderStats(); updateSelects(); }

function renderStats() {
  document.getElementById('s-dev').textContent = S.devices.length;
  document.getElementById('s-mac').textContent = S.macros.length;
  document.getElementById('s-grp').textContent = S.groups.length;
  document.getElementById('s-fav').textContent = S.favs.length;
  document.getElementById('dev-badge').textContent = S.devices.length + '/10';
}

function renderDevs() {
  const el = document.getElementById('dev-list');
  if (!S.devices.length) { el.innerHTML = '<div class="empty"><div class="ei">📺</div><p>Aucun appareil</p></div>'; return; }
  el.innerHTML = S.devices.map(function(d,i) {
    return '<div class="dev-item ' + (S.selected===i?'active':'') + '" onclick="selectDev(' + i + ')">' +
      '<span>📺</span>' +
      '<div class="dev-info"><div class="dev-name">' + d.name + '</div><div class="dev-brand">' + d.brand + '</div></div>' +
      '<div style="display:flex;flex-direction:column;align-items:flex-end;gap:3px">' +
        '<span style="font-family:var(--font-mono);font-size:10px;color:var(--muted)">' + d.commands.length + ' cmds</span>' +
        (d.commands.length > 0 ?
          '<a href="/export_profile?id=' + i + '" download title="Exporter profil .h" style="font-size:9px;color:var(--accent2);text-decoration:none;border:1px solid rgba(255,107,53,.3);border-radius:3px;padding:1px 5px;white-space:nowrap" onclick="event.stopPropagation();logExport(\'' + d.brand + ' ' + d.name + '\')">⬇ .h</a>'
          : '') +
      '</div>' +
      '</div>';
  }).join('');
}

// ── Icones et groupes pour les boutons connus ──────────────
var BTN_MAP = {
  // Alimentation
  'POWER':{'icon':'⏻','group':'power','cls':'big pwr'},
  'INPUT':{'icon':'⎘','group':'power','cls':'big'},
  'SOURCE':{'icon':'⬚','group':'power','cls':'big'},
  'MENU':{'icon':'☰','group':'power','cls':'big'},
  // Navigation
  'UP':{'icon':'▲','group':'nav','cls':'nav-up'},
  'DOWN':{'icon':'▼','group':'nav','cls':'nav-dn'},
  'LEFT':{'icon':'◄','group':'nav','cls':'nav-lt'},
  'RIGHT':{'icon':'►','group':'nav','cls':'nav-rt'},
  'OK':{'icon':'OK','group':'nav','cls':'nav-ok'},
  'DIR-UP':{'icon':'▲','group':'nav','cls':'nav-up'},
  'DIR-DOWN':{'icon':'▼','group':'nav','cls':'nav-dn'},
  'DIR-LEFT':{'icon':'◄','group':'nav','cls':'nav-lt'},
  'DIR-RIGHT':{'icon':'►','group':'nav','cls':'nav-rt'},
  'BACK':{'icon':'↩','group':'nav2','cls':'med'},
  'HOME':{'icon':'⌂','group':'nav2','cls':'med'},
  'EXIT':{'icon':'✕','group':'nav2','cls':'med'},
  // Volume
  'VOL+':{'icon':'VOL+','group':'vol','cls':'sml'},
  'VOL-':{'icon':'VOL-','group':'vol','cls':'sml'},
  'MUTE':{'icon':'🔇','group':'vol','cls':'sml'},
  'SOUND-OFF':{'icon':'🔇','group':'vol','cls':'sml'},
  // Chaine
  'CH+':{'icon':'CH+','group':'ch','cls':'sml'},
  'CH-':{'icon':'CH-','group':'ch','cls':'sml'},
  'C+':{'icon':'C+','group':'ch','cls':'sml'},
  'C-':{'icon':'C-','group':'ch','cls':'sml'},
  'INFO':{'icon':'ℹ','group':'ch','cls':'sml'},
  // Numerique
  '0':{'icon':'0','group':'num','cls':'sml'},
  '01':{'icon':'1','group':'num','cls':'sml'},
  '02':{'icon':'2','group':'num','cls':'sml'},
  '03':{'icon':'3','group':'num','cls':'sml'},
  '04':{'icon':'4','group':'num','cls':'sml'},
  '05':{'icon':'5','group':'num','cls':'sml'},
  '06':{'icon':'6','group':'num','cls':'sml'},
  '07':{'icon':'7','group':'num','cls':'sml'},
  '08':{'icon':'8','group':'num','cls':'sml'},
  '09':{'icon':'9','group':'num','cls':'sml'},
  '1':{'icon':'1','group':'num','cls':'sml'},
  '2':{'icon':'2','group':'num','cls':'sml'},
  '3':{'icon':'3','group':'num','cls':'sml'},
  '4':{'icon':'4','group':'num','cls':'sml'},
  '5':{'icon':'5','group':'num','cls':'sml'},
  '6':{'icon':'6','group':'num','cls':'sml'},
  '7':{'icon':'7','group':'num','cls':'sml'},
  '8':{'icon':'8','group':'num','cls':'sml'},
  '9':{'icon':'9','group':'num','cls':'sml'},
  // Media
  'PLAY':{'icon':'▶','group':'media','cls':'sml'},
  'PAUSE':{'icon':'⏸','group':'media','cls':'sml'},
  'STOP_M':{'icon':'⏹','group':'media','cls':'sml'},
  'REW':{'icon':'⏮','group':'media','cls':'sml'},
  'FF':{'icon':'⏭','group':'media','cls':'sml'},
};

var GROUP_ORDER = ['power','nav','nav2','vol','ch','num','media','other'];
var GROUP_LABEL = {
  'power':'Alimentation','nav':'Navigation','nav2':'',
  'vol':'Volume','ch':'Chaine','num':'Numerique',
  'media':'Media','other':'Autres'
};

function renderRemote() {
  var has = S.selected >= 0 && S.devices[S.selected];
  document.getElementById('no-dev-msg').style.display = has ? 'none' : '';
  document.getElementById('remote-area').style.display = has ? '' : 'none';
  if (!has) return;
  var dev = S.devices[S.selected];
  document.getElementById('r-brand').textContent = dev.brand;
  document.getElementById('r-model').textContent = dev.name;
  buildDynamicRemote(dev.commands);
}

function renderCmds() {}  // plus utilise — tout est dans renderRemote

function buildDynamicRemote(cmds) {
  var el = document.getElementById('remote-sections');
  if (!cmds || !cmds.length) {
    el.innerHTML = '<div class="remote-empty">Aucune commande.<br><span style="font-size:10px">Utilise l\'onglet Apprentissage</span></div>';
    return;
  }

  // Classer chaque commande dans son groupe
  var groups = {};
  GROUP_ORDER.forEach(function(g) { groups[g] = []; });

  cmds.forEach(function(name) {
    var up = name.toUpperCase();
    var info = BTN_MAP[up] || BTN_MAP[name];
    var grp = info ? info.group : 'other';
    groups[grp].push({ name: name, info: info });
  });

  var html = '';

  GROUP_ORDER.forEach(function(grp) {
    var btns = groups[grp];
    if (!btns.length) return;

    var lbl = GROUP_LABEL[grp];
    if (lbl) html += '<div class="rsec"><div class="rsec-lbl">' + lbl + '</div>';
    else      html += '<div class="rsec">';

    if (grp === 'nav') {
      // D-pad pour la navigation
      var up    = btns.find(function(b) { return b.info && b.info.cls.indexOf('nav-up') >= 0; });
      var dn    = btns.find(function(b) { return b.info && b.info.cls.indexOf('nav-dn') >= 0; });
      var lt    = btns.find(function(b) { return b.info && b.info.cls.indexOf('nav-lt') >= 0; });
      var rt    = btns.find(function(b) { return b.info && b.info.cls.indexOf('nav-rt') >= 0; });
      var ok    = btns.find(function(b) { return b.info && b.info.cls.indexOf('nav-ok') >= 0; });
      function dBtn(b) {
        if (!b) return '<div></div>';
        return '<button class="ib ' + b.info.cls + '" onclick="sendCmd(\'' + b.name + '\')">' + b.info.icon + '</button>';
      }
      html += '<div class="dpad">';
      html += '<div></div>' + dBtn(up) + '<div></div>';
      html += dBtn(lt) + dBtn(ok) + dBtn(rt);
      html += '<div></div>' + dBtn(dn) + '<div></div>';
      html += '</div>';
      // Boutons nav non affiches dans le dpad
      var extra = btns.filter(function(b) {
        return !b.info || (b.info.cls.indexOf('nav-') < 0 && b.info.cls.indexOf('nav-ok') < 0);
      });
      if (extra.length) {
        html += '<div class="rrow">';
        extra.forEach(function(b) {
          html += '<button class="ib med" onclick="sendCmd(\'' + b.name + '\')">' + (b.info ? b.info.icon : b.name) + '</button>';
        });
        html += '</div>';
      }
    } else if (grp === 'num') {
      // Clavier numerique 3x3 + 0
      var digits = ['1','2','3','4','5','6','7','8','9'];
      var zero = btns.find(function(b) { return b.name === '0' || b.name === '00'; });
      html += '<div class="rrow">';
      digits.forEach(function(d, i) {
        var b = btns.find(function(x) { return x.name === d || x.name === '0' + d; });
        if (b) html += '<button class="ib sml" onclick="sendCmd(\'' + b.name + '\')">' + d + '</button>';
        if (i === 2 || i === 5) html += '</div><div class="rrow">';
      });
      html += '</div>';
      if (zero) html += '<div class="rrow"><button class="ib wide" onclick="sendCmd(\'' + zero.name + '\')">0</button></div>';
    } else if (grp === 'power') {
      // Boutons en ligne centree
      html += '<div class="rrow">';
      btns.forEach(function(b) {
        var cls = b.info ? b.info.cls : 'big';
        var icon = b.info ? b.info.icon : b.name;
        html += '<button class="ib ' + cls + '" onclick="sendCmd(\'' + b.name + '\')" title="' + b.name + '">' + icon + '</button>';
      });
      html += '</div>';
    } else if (grp === 'vol' || grp === 'ch') {
      // Vol et chaine sur la meme ligne si possible
      html += '<div class="rrow">';
      btns.forEach(function(b) {
        var icon = b.info ? b.info.icon : b.name;
        html += '<button class="ib sml" onclick="sendCmd(\'' + b.name + '\')">' + icon + '</button>';
      });
      html += '</div>';
    } else {
      // Tous les autres — grille adaptative
      var perRow = btns.length <= 3 ? btns.length : (btns.length <= 6 ? 3 : 4);
      btns.forEach(function(b, i) {
        if (i % perRow === 0) html += '<div class="dyn-row">';
        var icon = b.info ? b.info.icon : b.name;
        var cls  = b.info ? 'ib ' + b.info.cls : 'ib dyn';
        html += '<button class="' + cls + '" onclick="sendCmd(\'' + b.name + '\')" title="' + b.name + '">' + icon + '</button>';
        if (i % perRow === perRow - 1 || i === btns.length - 1) html += '</div>';
      });
    }

    html += '</div>';
  });

  el.innerHTML = html || '<div class="remote-empty">Commandes non reconnues</div>';
}

function renderMacros() {
  const el = document.getElementById('macro-list');
  if (!S.macros.length) { el.innerHTML = '<div class="empty"><div class="ei">🎬</div><p>Aucune macro</p></div>'; return; }
  el.innerHTML = S.macros.map(function(m) {
    var steps = m.steps.map(function(s,i) {
      return '<div class="mstep"><span>' + (i+1) + '.</span><span class="arr">›</span><span>Dev ' + s.devId + '</span><span class="arr">›</span><span>' + s.cmd + '</span><span style="color:var(--border)"> +' + s.delay + 'ms</span></div>';
    }).join('') || '<p style="font-size:11px;color:var(--muted);padding:4px 0">Aucune etape</p>';
    return '<div class="macro-card">' +
      '<div class="macro-hdr" onclick="toggleSteps(\'ms-' + m.name + '\')">' +
        '<div><div class="macro-name">' + m.name + '</div><div class="macro-meta">' + m.steps.length + ' etape(s)</div></div>' +
        '<div class="macro-actions">' +
          '<button class="btn-p" style="font-size:11px;padding:4px 10px" onclick="event.stopPropagation();runMacro(\'' + m.name + '\')">▶ RUN</button>' +
          '<button class="btn-g" style="font-size:11px;padding:4px 10px" onclick="event.stopPropagation();openAddStep(\'' + m.name + '\')"">+Etape</button>' +
          '<button class="btn-d" style="font-size:11px;padding:4px 8px" onclick="event.stopPropagation();delMacro(\'' + m.name + '\')">🗑</button>' +
        '</div>' +
      '</div>' +
      '<div class="macro-steps" id="ms-' + m.name + '">' + steps + '</div>' +
      '</div>';
  }).join('');
}

function renderGroups() {
  const el = document.getElementById('group-list');
  if (!S.groups.length) { el.innerHTML = '<div class="empty"><div class="ei">👥</div><p>Aucun groupe</p></div>'; return; }
  el.innerHTML = S.groups.map(function(g) {
    return '<div class="group-card">' +
      '<div class="group-info"><h3>' + g.name + '</h3><p>' + (g.devices.join(', ')||'Aucun appareil') + '</p></div>' +
      '<div style="display:flex;gap:5px">' +
        '<button class="btn-p" style="font-size:11px;padding:4px 10px" onclick="openGrpSend(\'' + g.name + '\')">📡 Envoyer</button>' +
        '<button class="btn-d" style="font-size:11px;padding:4px 8px" onclick="delGroup(\'' + g.name + '\')">🗑</button>' +
      '</div></div>';
  }).join('');
}

function renderFavs() {
  const el = document.getElementById('fav-grid');
  if (!S.favs.length) { el.innerHTML = '<div class="empty" style="width:100%"><div class="ei">⭐</div><p>Aucun raccourci</p></div>'; return; }
  el.innerHTML = S.favs.map(function(f) {
    return '<div class="fav-chip" onclick="execFav(\'' + f.shortcut + '\')" title="Dev ' + f.devId + ' > ' + f.cmd + '">⭐ ' + f.shortcut +
      '<button onclick="event.stopPropagation();delFav(\'' + f.shortcut + '\')">✕</button></div>';
  }).join('');
}

function renderTimers() {
  const el = document.getElementById('timer-list');
  if (!S.timers.length) { el.innerHTML = '<div class="empty"><div class="ei">⏰</div><p>Aucun timer</p></div>'; return; }
  el.innerHTML = S.timers.map(function(t,i) {
    return '<div class="timer-card" id="tc-' + i + '">' +
      '<div class="timer-cd" id="tcd-' + i + '">' + t.remaining + 's</div>' +
      '<div class="timer-info"><div class="timer-tgt">Dev ' + t.devId + ' › ' + t.cmd + '</div></div>' +
      '<button class="btn-d" style="font-size:11px;padding:4px 8px" onclick="delTimer(' + i + ')">✕</button>' +
      '</div>';
  }).join('');
  countdownTimers();
}

function countdownTimers() {
  S.timers.forEach(function(t,i) {
    var el = document.getElementById('tcd-' + i);
    if (!el || t.remaining <= 0) return;
    var iv = setInterval(function() {
      t.remaining--;
      if (el) el.textContent = t.remaining + 's';
      if (t.remaining <= 0) { clearInterval(iv); setTimeout(loadState, 1500); }
    }, 1000);
  });
}

function updateSelects() {
  var opts = S.devices.map(function(d,i) { return '<option value="' + i + '">' + i + ': ' + d.brand + ' ' + d.name + '</option>'; }).join('');
  ['step-dev','fav-dev','tmr-dev'].forEach(function(id) {
    var e = document.getElementById(id);
    if (e) e.innerHTML = opts || '<option value="">Aucun appareil</option>';
  });
}

// ══════════════════════════════════════════════════════
//  APPAREILS
// ══════════════════════════════════════════════════════
async function addDevice() {
  var brand = document.getElementById('nb').value.trim();
  var model = document.getElementById('nm').value.trim() || 'Generic';
  if (!brand) { toast('Entrer une marque', 'err'); return; }
  var r = await api('ADD ' + brand + ' ' + model);
  if (!r) return;
  S.devices.push({ id: S.devices.length, brand: brand, name: model, commands: [] });
  document.getElementById('nb').value = '';
  document.getElementById('nm').value = '';
  renderAll();
  toast('Ajoute : ' + brand + ' ' + model, 'ok');
}

async function selectDev(id) {
  var r = await api('SELECT ' + id);
  if (!r) return;
  S.selected = id;
  log('info', 'Selectionne : ' + S.devices[id].brand + ' ' + S.devices[id].name);
  renderAll();
}

// ══════════════════════════════════════════════════════
//  TELECOMMANDE
// ══════════════════════════════════════════════════════
async function sendCmd(cmd) {
  if (S.selected < 0) { toast('Selectionner un appareil', 'err'); return; }
  var r = await api('SEND ' + cmd);
  if (r) toast('Envoye : ' + cmd, 'inf');
}

// ══════════════════════════════════════════════════════
//  APPRENTISSAGE
//
//  Principe :
//  - START LEARNING : active le mode sur l'ESP32
//  - Le navigateur poll /learn_status toutes les 500ms
//    pour savoir si un signal a ete capture
//  - Quand capture.hasPending = true, on affiche
//    le protocole et on demande un nom
//  - NAME : envoie le nom, l'ESP32 sauvegarde
//  - La zone de capture se remet en attente
//  - Tres rapide (500ms max de delai) — imperceptible
// ══════════════════════════════════════════════════════

async function startLearn() {
  if (S.selected < 0) { toast('Selectionner un appareil d\'abord', 'err'); return; }
  var r = await api('LEARN');
  if (!r) return;
  S.learning = true;
  sessionLearned = [];
  lastCaptureIndex = -1;
  // UI
  document.getElementById('l-icon').className = 'learn-icon on';
  document.getElementById('l-title').textContent = 'Apprentissage Actif';
  document.getElementById('l-sub').textContent = S.devices[S.selected].brand + ' ' + S.devices[S.selected].name;
  document.getElementById('cap-area').className = 'capture listen';
  document.getElementById('cap-icon').textContent = '📡';
  document.getElementById('cap-status').style.color = 'var(--muted)';
  document.getElementById('cap-status').textContent = 'Pointer la telecommande et appuyer sur un bouton...';
  document.getElementById('cap-proto').style.display = 'none';
  document.getElementById('cap-detail').style.display = 'none';
  document.getElementById('name-row').style.display = 'none';
  document.getElementById('session-wrap').style.display = '';
  setStep(1,'done'); setStep(2,'done'); setStep(3,'cur'); setStep(4,''); setStep(5,'');
  // Demarrer le polling — rapide (500ms) pendant apprentissage uniquement
  if (learnPollTimer) clearInterval(learnPollTimer);
  learnPollTimer = setInterval(pollLearnStatus, 500);
}

async function stopLearn() {
  if (learnPollTimer) { clearInterval(learnPollTimer); learnPollTimer = null; }
  var r = await api('STOP');
  if (!r) return;
  S.learning = false;
  document.getElementById('l-icon').className = 'learn-icon';
  document.getElementById('l-title').textContent = 'Mode Apprentissage';
  document.getElementById('l-sub').textContent = 'Selectionner un appareil, puis START';
  document.getElementById('cap-area').className = 'capture';
  document.getElementById('cap-icon').textContent = '📡';
  document.getElementById('cap-status').style.color = 'var(--muted)';
  document.getElementById('cap-status').textContent = 'En attente du mode apprentissage...';
  document.getElementById('cap-proto').style.display = 'none';
  document.getElementById('cap-detail').style.display = 'none';
  document.getElementById('name-row').style.display = 'none';
  setStep(1,'cur'); setStep(2,''); setStep(3,''); setStep(4,''); setStep(5,'done');
  toast('Apprentissage termine : ' + sessionLearned.length + ' commande(s)', 'ok');
  // Recharger les commandes de l'appareil
  await loadState();
}

// Poll /learn_status — uniquement pendant apprentissage (500ms)
// Retourne : { learning, hasPending, protocol, address, command, totalCaptured }
async function pollLearnStatus() {
  if (!S.learning) return;
  try {
    var r = await fetch('/learn_status');
    var d = await r.json();
    if (!d.learning) {
      // L'apprentissage a ete stoppe depuis le Serial Monitor
      if (learnPollTimer) { clearInterval(learnPollTimer); learnPollTimer = null; }
      S.learning = false;
      return;
    }
    // Nouveau signal capture ?
    if (d.hasPending && d.totalCaptured !== lastCaptureIndex) {
      lastCaptureIndex = d.totalCaptured;
      showCaptured(d.protocol, d.address, d.command);
    }
  } catch(e) {
    // Silencieux — pas de spam dans la console pendant le polling
  }
}

function showCaptured(protocol, address, command) {
  document.getElementById('cap-area').className = 'capture got';
  document.getElementById('cap-icon').textContent = '✅';
  document.getElementById('cap-status').style.color = 'var(--accent3)';
  document.getElementById('cap-status').textContent = 'Signal recu !';
  document.getElementById('cap-proto').style.display = '';
  document.getElementById('cap-proto').textContent = 'Protocole : ' + protocol;
  document.getElementById('cap-detail').style.display = '';
  document.getElementById('cap-detail').textContent = 'Adresse : 0x' + address + '     Commande : 0x' + command;
  document.getElementById('name-row').style.display = 'flex';
  document.getElementById('cmd-name').value = '';
  document.getElementById('cmd-name').focus();
  setStep(3,'done'); setStep(4,'cur');
  toast('Signal capture ! Entre un nom.', 'ok');
  log('ok', 'Capture : ' + protocol + '  Adr=0x' + address + '  Cmd=0x' + command);
}

async function nameCmd() {
  var name = document.getElementById('cmd-name').value.trim().toUpperCase();
  if (!name) { toast('Entrer un nom', 'err'); return; }
  var r = await api('NAME ' + name);
  if (!r) return;
  // Ajouter dans la session et dans l'etat local
  sessionLearned.push(name);
  if (S.selected >= 0) S.devices[S.selected].commands.push(name);
  renderCmds(); renderStats();
  // Afficher dans la liste de session
  var chips = document.getElementById('session-chips');
  chips.innerHTML += '<div class="cmd-chip" style="border-color:var(--accent3);color:var(--accent3)">✓ ' + name + '</div>';
  // Remettre la zone en attente du prochain bouton
  document.getElementById('cap-area').className = 'capture listen';
  document.getElementById('cap-icon').textContent = '📡';
  document.getElementById('cap-status').style.color = 'var(--muted)';
  document.getElementById('cap-status').textContent = 'Pointer la telecommande et appuyer sur le prochain bouton...';
  document.getElementById('cap-proto').style.display = 'none';
  document.getElementById('cap-detail').style.display = 'none';
  document.getElementById('name-row').style.display = 'none';
  setStep(3,'cur'); setStep(4,'done');
  toast('Sauvegarde : ' + name, 'ok');
}

function setStep(n, st) {
  var e = document.getElementById('ls' + n);
  if (!e) return;
  e.className = 'step' + (st ? ' ' + st : '');
}

// ══════════════════════════════════════════════════════
//  MACROS
// ══════════════════════════════════════════════════════
async function createMacro() {
  var name = document.getElementById('mac-name').value.trim();
  if (!name) { toast('Entrer un nom', 'err'); return; }
  var r = await api('MACRO CREATE ' + name);
  if (!r) return;
  S.macros.push({ name: name, steps: [] });
  document.getElementById('mac-name').value = '';
  closeM('m-macro'); renderMacros(); renderStats();
  toast('Macro creee : ' + name, 'ok');
}

function openAddStep(name) { document.getElementById('step-mac').value = name; openM('m-mac-step'); }

async function addMacStep() {
  var mac = document.getElementById('step-mac').value;
  var dev = document.getElementById('step-dev').value;
  var cmd = document.getElementById('step-cmd').value.trim().toUpperCase();
  var dly = document.getElementById('step-dly').value || '0';
  if (!cmd) { toast('Entrer une commande', 'err'); return; }
  var r = await api('MACRO ADD ' + mac + ' ' + dev + ' ' + cmd + ' ' + dly);
  if (!r) return;
  var m = S.macros.find(function(x) { return x.name === mac; });
  if (m) m.steps.push({ devId: dev, cmd: cmd, delay: dly });
  closeM('m-mac-step'); renderMacros();
  toast('Etape ajoutee', 'ok');
}

async function runMacro(name) { var r = await api('MACRO RUN ' + name); if (r) toast('Execution : ' + name, 'inf'); }

async function delMacro(name) {
  var r = await api('MACRO DELETE ' + name);
  if (!r) return;
  S.macros = S.macros.filter(function(m) { return m.name !== name; });
  renderMacros(); renderStats();
  toast('Macro supprimee', 'inf');
}

function toggleSteps(id) { var e = document.getElementById(id); if (e) e.classList.toggle('open'); }

// ══════════════════════════════════════════════════════
//  GROUPES
// ══════════════════════════════════════════════════════
async function createGroup() {
  var name = document.getElementById('grp-name').value.trim();
  if (!name) { toast('Entrer un nom', 'err'); return; }
  var r = await api('GROUP CREATE ' + name);
  if (!r) return;
  S.groups.push({ name: name, devices: [] });
  document.getElementById('grp-name').value = '';
  closeM('m-group'); renderGroups();
  toast('Groupe cree : ' + name, 'ok');
}

function openGrpSend(name) { document.getElementById('gs-name').value = name; document.getElementById('gs-cmd').value = ''; openM('m-grp-send'); }

async function sendGrpCmd() {
  var name = document.getElementById('gs-name').value;
  var cmd = document.getElementById('gs-cmd').value.trim().toUpperCase();
  var r = await api('GROUP SEND ' + name + ' ' + cmd);
  if (!r) return;
  closeM('m-grp-send');
  toast('Envoye ' + cmd + ' au groupe ' + name, 'inf');
}

async function delGroup(name) {
  var r = await api('GROUP DELETE ' + name);
  if (!r) return;
  S.groups = S.groups.filter(function(g) { return g.name !== name; });
  renderGroups();
  toast('Groupe supprime', 'inf');
}

// ══════════════════════════════════════════════════════
//  FAVORIS
// ══════════════════════════════════════════════════════
async function addFav() {
  var sc = document.getElementById('fav-sc').value.trim().toUpperCase();
  var dev = document.getElementById('fav-dev').value;
  var cmd = document.getElementById('fav-cmd').value.trim().toUpperCase();
  if (!sc || !cmd) { toast('Remplir tous les champs', 'err'); return; }
  var r = await api('FAV ADD ' + sc + ' ' + dev + ' ' + cmd);
  if (!r) return;
  S.favs.push({ shortcut: sc, devId: dev, cmd: cmd });
  document.getElementById('fav-sc').value = '';
  closeM('m-fav'); renderFavs(); renderStats();
  toast('Raccourci sauvegarde : ' + sc, 'ok');
}

async function execFav(sc) { var r = await api('FAV ' + sc); if (r) toast('Execute : ' + sc, 'inf'); }

async function delFav(sc) {
  var r = await api('FAV DELETE ' + sc);
  if (!r) return;
  S.favs = S.favs.filter(function(f) { return f.shortcut !== sc; });
  renderFavs(); renderStats();
  toast('Raccourci supprime', 'inf');
}

// ══════════════════════════════════════════════════════
//  TIMERS
// ══════════════════════════════════════════════════════
async function addTimer() {
  var sec = document.getElementById('tmr-sec').value;
  var dev = document.getElementById('tmr-dev').value;
  var cmd = document.getElementById('tmr-cmd').value.trim().toUpperCase();
  if (!sec || !cmd) { toast('Remplir tous les champs', 'err'); return; }
  var r = await api('TIMER ' + sec + ' ' + dev + ' ' + cmd);
  if (!r) return;
  S.timers.push({ devId: dev, cmd: cmd, remaining: parseInt(sec) });
  document.getElementById('tmr-sec').value = '';
  closeM('m-timer'); renderTimers();
  toast('Timer programme : ' + sec + 's', 'ok');
}

async function delTimer(idx) {
  var r = await api('TIMER DELETE ' + idx);
  if (!r) return;
  S.timers.splice(idx, 1);
  renderTimers();
  toast('Timer supprime', 'inf');
}

// ══════════════════════════════════════════════════════
//  CONSOLE
// ══════════════════════════════════════════════════════
function log(type, msg) {
  var el = document.getElementById('clog');
  var ts = new Date().toTimeString().slice(0, 8);
  var d = document.createElement('div');
  d.className = 'll ' + type;
  d.innerHTML = '<span class="lt">' + ts + '</span><span class="lm">' + String(msg).replace(/</g,'&lt;') + '</span>';
  el.appendChild(d);
  el.scrollTop = el.scrollHeight;
}
function clearLog() { document.getElementById('clog').innerHTML = ''; }
function logExport(name) { log('ok', 'Export profil : ' + name + '_profile.h telecharge'); toast('Profil .h telecharge !', 'ok'); }
function ckey(e) {
  if (e.key === 'Enter') {
    var v = document.getElementById('cin').value.trim();
    if (v) { api(v); document.getElementById('cin').value = ''; }
  }
}

// ══════════════════════════════════════════════════════
//  ONGLETS ET MODALS
// ══════════════════════════════════════════════════════
function switchTab(name, btn) {
  document.querySelectorAll('.pane').forEach(function(p) { p.classList.remove('on'); });
  document.querySelectorAll('.tab').forEach(function(b) { b.classList.remove('on'); });
  document.getElementById('pane-' + name).classList.add('on');
  btn.classList.add('on');
}
function openM(id) { document.getElementById(id).classList.add('open'); }
function closeM(id) { document.getElementById(id).classList.remove('open'); }
document.querySelectorAll('.modal-bg').forEach(function(m) {
  m.addEventListener('click', function(e) { if (e.target === m) m.classList.remove('open'); });
});

// TOAST
var tt;
function toast(msg, type) {
  var el = document.getElementById('toast');
  el.textContent = msg;
  el.className = 'toast ' + (type||'inf') + ' show';
  clearTimeout(tt);
  tt = setTimeout(function() { el.classList.remove('show'); }, 3000);
}
</script>
</body>
</html>
)=====";


// ══════════════════════════════════════════════════════════════════════════════
//  HANDLERS WEB
// ══════════════════════════════════════════════════════════════════════════════

void handleRoot() {
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, "text/html", INDEX_HTML);
}

// GET /state — etat complet JSON (chargement initial de la page)
void handleState() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-cache");
  server.send(200, "application/json", buildJsonStatus());
}

// GET /learn_status — etat de l'apprentissage (poll pendant LEARN)
// Retourne un JSON leger et rapide
void handleLearnStatus() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-cache");
  String proto = String(getProtocolString(capture.protocol));
  String addrH = String(capture.address, HEX);
  String cmdH  = String(capture.command, HEX);
  String j = "{\"learning\":" + String(currentMode == MODE_LEARN ? "true" : "false") +
             ",\"hasPending\":" + String(capture.hasPending ? "true" : "false") +
             ",\"protocol\":\"" + proto + "\"" +
             ",\"address\":\"" + addrH + "\"" +
             ",\"command\":\"" + cmdH + "\"" +
             ",\"totalCaptured\":" + String(capture.totalCaptured) + "}";
  server.send(200, "application/json", j);
}

// POST /cmd — execute une commande et retourne la reponse
void handleCmd() {
  if (!server.hasArg("plain")) { server.send(400, "application/json", "{\"error\":\"no body\"}"); return; }
  String body = server.arg("plain");
  // Extraire la valeur de "cmd"
  int start = body.indexOf("\"cmd\"");
  if (start < 0) { server.send(400, "application/json", "{\"error\":\"no cmd\"}"); return; }
  start = body.indexOf("\"", start + 5) + 1;
  int end = body.indexOf("\"", start);
  if (start <= 0 || end < 0) { server.send(400, "application/json", "{\"error\":\"parse\"}"); return; }
  String cmd = body.substring(start, end);
  String result = executeCommand(cmd);
  // Echapper pour JSON
  result.replace("\\", "\\\\");
  result.replace("\"", "\\\"");
  result.replace("\n", "\\n");
  result.replace("\r", "");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", "{\"ok\":true,\"response\":\"" + result + "\"}");
}

void handleOptions() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "POST, GET, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(200, "text/plain", "");
}


// ══════════════════════════════════════════════════════════════════════════════
//  EXPORT PROFIL  — genere un fichier .h teleChargeable depuis le navigateur
//
//  Le fichier genere ressemble a ceci :
//
//    // Samsung_TV65_profile.h — genere par MEGA IR GATEWAY v5.0
//    #pragma once
//    #include "mega_ir_profile_loader.h"
//
//    static const ProfileCommand SAMSUNG_TV65_CMDS[] = {
//      { "POWER", NEC,     0x0707, 0x08F7 },
//      { "VOL+",  NEC,     0x0707, 0x48B7 },
//      ...
//    };
//    static const ProfileDevice SAMSUNG_TV65 = {
//      "Samsung", "TV65", SAMSUNG_TV65_CMDS, 12
//    };
//
//  Pour charger le profil dans ton prochain projet :
//    1. Copier le .h dans le dossier du .ino
//    2. Ajouter en haut du .ino :
//         #include "Samsung_TV65_profile.h"
//         #include "mega_ir_profile_loader.h"   // charge auto au setup()
//    3. Appeler loadProfile(SAMSUNG_TV65) dans setup()
// ══════════════════════════════════════════════════════════════════════════════

// Convertit le protocole en nom de constante C++ (ex: NEC, SAMSUNG, RC5...)
String protoName(decode_type_t p) {
  switch (p) {
    case NEC:     return "NEC";
    case RC5:     return "RC5";
    case RC6:     return "RC6";
    case SAMSUNG: return "SAMSUNG";
    case SONY:    return "SONY";
    case LG:      return "LG";
    default:      return "NEC";
  }
}

// Transforme "Samsung TV65" en "SAMSUNG_TV65" (nom de variable C++ valide)
String makeVarName(String brand, String model) {
  String v = brand + "_" + model;
  v.toUpperCase();
  // Remplacer les espaces et caracteres speciaux par _
  for (int i = 0; i < (int)v.length(); i++) {
    char c = v[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) v[i] = '_';
  }
  return v;
}

// Transforme "Samsung TV65" en "Samsung_TV65_profile.h"
String makeFileName(String brand, String model) {
  String f = brand + "_" + model + "_profile.h";
  for (int i = 0; i < (int)f.length(); i++) {
    char c = f[i];
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) f[i] = '_';
  }
  return f;
}

// GET /export_profile?id=X  — renvoie le fichier .h en telechargement
void handleExportProfile() {
  if (!server.hasArg("id")) { server.send(400, "text/plain", "Parametre id manquant"); return; }
  int id = server.arg("id").toInt();
  if (id < 0 || id >= deviceCount) { server.send(404, "text/plain", "Appareil introuvable"); return; }

  TVDevice* dev = &devices[id];
  String brand = String(dev->brand);
  String model = String(dev->deviceName);
  String varName  = makeVarName(brand, model);
  String fileName = makeFileName(brand, model);

  // ── Generer le contenu du fichier .h ──
  String h = "";
  h += "// " + fileName + "\n";
  h += "// Profil IR genere par MEGA IR GATEWAY v5.0 — Mega-Ique Digital\n";
  h += "// Appareil : " + brand + " " + model + "\n";
  h += "// Commandes : " + String(dev->commandCount) + "\n";
  h += "//\n";
  h += "// UTILISATION :\n";
  h += "//   1. Copier ce fichier dans le dossier de ton .ino\n";
  h += "//   2. Ajouter en haut du .ino :\n";
  h += "//        #include \"" + fileName + "\"\n";
  h += "//   3. Dans setup(), appeler : loadIRProfile(&" + varName + "_PROFILE);\n";
  h += "//      Cette fonction charge toutes les commandes automatiquement\n";
  h += "//      sans refaire l'apprentissage.\n";
  h += "//\n";
  h += "#pragma once\n\n";
  h += "// Structure d'une commande IR\n";
  h += "struct IR_ProfileCommand {\n";
  h += "  const char*   name;\n";
  h += "  uint8_t       protocol;  // 0=NEC 1=RC5 2=RC6 3=SAMSUNG 4=SONY 5=LG\n";
  h += "  uint32_t      address;\n";
  h += "  uint32_t      command;\n";
  h += "};\n\n";
  h += "// Structure d'un profil d'appareil\n";
  h += "struct IR_Profile {\n";
  h += "  const char*             brand;\n";
  h += "  const char*             model;\n";
  h += "  const IR_ProfileCommand* commands;\n";
  h += "  int                     commandCount;\n";
  h += "};\n\n";
  h += "// ── Commandes apprises ──────────────────────────────\n";
  h += "static const IR_ProfileCommand " + varName + "_CMDS[] = {\n";
  h += "//  { \"NOM\",    PROTOCOLE,  ADRESSE,      COMMANDE    }\n";
  for (int i = 0; i < dev->commandCount; i++) {
    IRCommand* c = &dev->commands[i];
    String pn = protoName(c->protocol);
    String nm = String(c->name);
    // Padding pour aligner les colonnes
    while (nm.length() < 12) nm += " ";
    while (pn.length() < 8)  pn += " ";
    h += "  { \"" + String(c->name) + "\", ";
    // Protocole comme entier pour etre independant de la librairie
    h += String((uint8_t)c->protocol) + ", ";
    h += "0x" + String(c->address, HEX) + ", ";
    h += "0x" + String(c->command, HEX) + " },";
    h += "  // " + protoName(c->protocol) + "\n";
  }
  h += "};\n\n";
  h += "// ── Profil complet ──────────────────────────────────\n";
  h += "static const IR_Profile " + varName + "_PROFILE = {\n";
  h += "  \"" + brand + "\",\n";
  h += "  \"" + model + "\",\n";
  h += "  " + varName + "_CMDS,\n";
  h += "  " + String(dev->commandCount) + "\n";
  h += "};\n\n";
  h += "// ── Fonction de chargement ──────────────────────────\n";
  h += "// Appeler dans setup() pour charger ce profil dans la gateway\n";
  h += "// Elle utilise les structures TVDevice/IRCommand de ton .ino principal.\n";
  h += "// IMPORTANT : appeler avant server.begin()\n";
  h += "//\n";
  h += "// extern TVDevice devices[]; extern int deviceCount; extern int currentDeviceIndex;\n";
  h += "// (ces variables viennent de MEGA_IR_GATEWAY_v5.ino)\n";
  h += "//\n";
  h += "inline void loadIRProfile(const IR_Profile* profile) {\n";
  h += "  if (deviceCount >= 10) return;  // maximum 10 appareils\n";
  h += "  TVDevice* dev = &devices[deviceCount];\n";
  h += "  strncpy(dev->brand,      profile->brand, 31);\n";
  h += "  strncpy(dev->deviceName, profile->model, 31);\n";
  h += "  dev->deviceId     = deviceCount;\n";
  h += "  dev->commandCount = 0;\n";
  h += "  dev->isActive     = true;\n";
  h += "  int limit = profile->commandCount < 30 ? profile->commandCount : 30;\n";
  h += "  for (int i = 0; i < limit; i++) {\n";
  h += "    IRCommand* c = &dev->commands[i];\n";
  h += "    strncpy(c->name, profile->commands[i].name, 31);\n";
  h += "    c->protocol = (decode_type_t)profile->commands[i].protocol;\n";
  h += "    c->address  = profile->commands[i].address;\n";
  h += "    c->command  = profile->commands[i].command;\n";
  h += "    c->isValid  = true;\n";
  h += "    dev->commandCount++;\n";
  h += "  }\n";
  h += "  if (currentDeviceIndex < 0) currentDeviceIndex = deviceCount;\n";
  h += "  deviceCount++;\n";
  h += "  Serial.println(\"Profil charge : \" + String(profile->brand) + \" \" + String(profile->model) + \" (\" + String(dev->commandCount) + \" cmds)\");\n";
  h += "}\n";

  // Envoyer en telechargement
  server.sendHeader("Content-Disposition", "attachment; filename=\"" + fileName + "\"");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "text/plain", h);

  Serial.println(">>> Profil exporte : " + fileName + " (" + String(dev->commandCount) + " commandes)");
}

// ══════════════════════════════════════════════════════════════════════════════
//  AJOUTER LA FONCTION getProtocolString ICI (avant setup)
// ══════════════════════════════════════════════════════════════════════════════
/*String getProtocolString(decode_type_t protocol) {
  switch (protocol) {
    case NEC:     return "NEC";
    case RC5:     return "RC5";
    case RC6:     return "RC6";
    case SAMSUNG: return "SAMSUNG";
    case SONY:    return "SONY";
    case LG:      return "LG";
    default:      return "UNKNOWN";
  }
}*/

// ══════════════════════════════════════════════════════════════════════════════
//  SETUP
// ══════════════════════════════════════════════════════════════════════════════
// ══════════════════════════════════════════════════════════════════════════════
//  FONCTION DE CHARGEMENT DES PROFILS
// ══════════════════════════════════════════════════════════════════════════════
void loadIRProfile(const IR_Profile* profile) {
  if (deviceCount >= MAX_DEVICES) return;
  
  TVDevice* dev = &devices[deviceCount];
  strncpy(dev->brand, profile->brand, 31);
  strncpy(dev->deviceName, profile->model, 31);
  dev->deviceId = deviceCount;
  dev->commandCount = 0;
  dev->isActive = true;
  
  int limit = profile->commandCount < MAX_COMMANDS_PER_DEVICE ? profile->commandCount : MAX_COMMANDS_PER_DEVICE;
  for (int i = 0; i < limit; i++) {
    IRCommand* c = &dev->commands[i];
    strncpy(c->name, profile->commands[i].name, 31);
    c->protocol = (decode_type_t)profile->commands[i].protocol;
    c->address = profile->commands[i].address;
    c->command = profile->commands[i].command;
    c->isValid = true;
    dev->commandCount++;
  }
  
  if (currentDeviceIndex < 0) currentDeviceIndex = deviceCount;
  deviceCount++;
  Serial.print("Profil chargé : ");
  Serial.print(profile->brand);
  Serial.print(" ");
  Serial.print(profile->model);
  Serial.print(" (");
  Serial.print(dev->commandCount);
  Serial.println(" commandes)");
}
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n===========================================");
  Serial.println("  MEGA IR GATEWAY v5.0 — Mega-Ique Digital");
  Serial.println("===========================================\n");

  // ══════════════════════════════════════════════════════════════════════════════
  //  AJOUTER L'INITIALISATION IR ICI
  // ══════════════════════════════════════════════════════════════════════════════
  IrReceiver.begin(IR_RECEIVE_PIN, ENABLE_LED_FEEDBACK);
  IrSender.begin();
  Serial.println("OK IR Receiver GPIO " + String(IR_RECEIVE_PIN));
  Serial.println("OK IR Sender   GPIO " + String(IR_SEND_PIN));

  preferences.begin("mega-ir-gw", false);
  deviceCount   = preferences.getInt("deviceCount", 0);
  macroCount    = preferences.getInt("macroCount",  0);
  groupCount    = preferences.getInt("groupCount",  0);
  favoriteCount = preferences.getInt("favCount",    0);

  for (int i = 0; i < deviceCount; i++) {
    String px = "dev" + String(i) + "_";
    preferences.getString((px + "brand").c_str(), "").toCharArray(devices[i].brand, 32);
    preferences.getString((px + "name").c_str(),  "").toCharArray(devices[i].deviceName, 32);
    devices[i].deviceId     = i;
    devices[i].commandCount = preferences.getInt((px + "cmdCnt").c_str(), 0);
    devices[i].isActive     = true;
    for (int j = 0; j < devices[i].commandCount; j++) {
      String cp = px + "cmd" + String(j) + "_";
      IRCommand* c = &devices[i].commands[j];
      preferences.getString((cp + "name").c_str(), "").toCharArray(c->name, 32);
      c->protocol = (decode_type_t)preferences.getUChar((cp + "proto").c_str(), 0);
      c->address  = preferences.getUInt((cp + "addr").c_str(), 0);
      c->command  = preferences.getUInt((cp + "cmd").c_str(), 0);
      c->isValid  = true;
    }
  }
  Serial.println("OK " + String(deviceCount) + " appareil(s) depuis la flash\n");

  // ── Chargement des profils pre-appris ──────────────────
  // Ces appareils sont toujours disponibles meme apres un reset
  // sans refaire l'apprentissage.
  // Ajouter une ligne par profil #include ci-dessus :
  loadIRProfile(&TELEFUNKEN_TV_PROFILE);
  loadIRProfile(&LG_TELEVISION_PROFILE);
  // loadIRProfile(&SAMSUNG_TV65_PROFILE);
  // loadIRProfile(&LG_TV_PROFILE);
  // ───────────────────────────────────────────────────────

  Serial.print("Connexion WiFi : "); Serial.println(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  int tries = 0;
  while (WiFi.status() != WL_CONNECTED && tries < 40) { delay(500); Serial.print("."); tries++; }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nOK WiFi connecte !");
    Serial.println("OK IP : " + WiFi.localIP().toString());
    Serial.println("\n>>> Ouvrir dans le navigateur :");
    Serial.println("    http://" + WiFi.localIP().toString() + "\n");
  } else {
    Serial.println("\nERREUR WiFi. Verifier SSID/mot de passe.");
  }

  server.on("/",              HTTP_GET,     handleRoot);
  server.on("/state",         HTTP_GET,     handleState);
  server.on("/learn_status",  HTTP_GET,     handleLearnStatus);
  server.on("/export_profile",HTTP_GET,     handleExportProfile);
  server.on("/cmd",           HTTP_POST,    handleCmd);
  server.on("/cmd",           HTTP_OPTIONS, handleOptions);
  server.begin();
  Serial.println("OK Serveur web port 80");
  Serial.println(">>> MENU pour la liste des commandes\n");
}


// ══════════════════════════════════════════════════════════════════════════════
//  LOOP
// ══════════════════════════════════════════════════════════════════════════════
void loop() {
  server.handleClient();

  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    String up = cmd; up.toUpperCase();
    String result = executeCommand(cmd);
    if (up != "STATUS_JSON") Serial.println(result);
  }

  if (currentMode == MODE_LEARN && IrReceiver.decode()) {
    handleLearnedSignal();
    IrReceiver.resume();
  }

  checkTimers();
  delay(5);
}


// ══════════════════════════════════════════════════════════════════════════════
//  EXECUTION COMMANDES
// ══════════════════════════════════════════════════════════════════════════════
String executeCommand(String cmd) {
  cmd.trim();
  String cmdU = cmd; cmdU.toUpperCase();

  if (cmdU == "STATUS_JSON") return buildJsonStatus();
  if (cmdU == "MENU")        { printMenu(); return "OK"; }
  if (cmdU == "STATUS")      { printStatus(); return "OK"; }
  if (cmdU == "LIST")        { listDevices(); return "OK"; }
  if (cmdU == "SHOW")        { showCurrentDeviceCommands(); return "OK"; }
  if (cmdU == "MACRO LIST")  { listMacros(); return "OK"; }
  if (cmdU == "GROUP LIST")  { listGroups(); return "OK"; }
  if (cmdU == "FAV LIST")    { listFavorites(); return "OK"; }
  if (cmdU == "TIMER LIST")  { listTimers(); return "OK"; }
  if (cmdU == "LEARN")       return cmdStartLearn();
  if (cmdU == "STOP")        return cmdStopLearn();

  if (cmdU.startsWith("ADD "))          return cmdAddDevice(cmd.substring(4));
  if (cmdU.startsWith("SELECT "))       return cmdSelectDevice(cmdU.substring(7).toInt());
  if (cmdU.startsWith("DELETE "))       return cmdDeleteDevice(cmdU.substring(7).toInt());
  if (cmdU.startsWith("NAME "))         return cmdNameCommand(cmd.substring(5));
  if (cmdU.startsWith("SEND "))         return cmdSendCommand(cmdU.substring(5));
  if (cmdU.startsWith("MACRO CREATE ")) return cmdMacroCreate(cmd.substring(13));
  if (cmdU.startsWith("MACRO ADD "))    return cmdMacroAdd(cmd.substring(10));
  if (cmdU.startsWith("MACRO RUN "))    return cmdMacroRun(cmd.substring(10));
  if (cmdU.startsWith("MACRO DELETE ")) return cmdMacroDelete(cmd.substring(13));
  if (cmdU.startsWith("GROUP CREATE ")) return cmdGroupCreate(cmd.substring(13));
  if (cmdU.startsWith("GROUP ADD "))    return cmdGroupAdd(cmd.substring(10));
  if (cmdU.startsWith("GROUP SEND "))   return cmdGroupSend(cmd.substring(11));
  if (cmdU.startsWith("GROUP DELETE ")) return cmdGroupDelete(cmd.substring(13));
  if (cmdU.startsWith("FAV ADD "))      return cmdFavAdd(cmd.substring(8));
  if (cmdU.startsWith("FAV DELETE "))   return cmdFavDelete(cmd.substring(11));
  if (cmdU.startsWith("FAV "))          return cmdFavExec(cmdU.substring(4));
  if (cmdU.startsWith("TIMER DELETE ")) return cmdTimerDelete(cmdU.substring(13).toInt());
  if (cmdU.startsWith("TIMER "))        return cmdTimerAdd(cmd.substring(6));

  return "Commande inconnue : " + cmd;
}


// ══════════════════════════════════════════════════════════════════════════════
//  APPRENTISSAGE IR
// ══════════════════════════════════════════════════════════════════════════════

String cmdStartLearn() {
  if (currentDeviceIndex < 0)
    return "ERREUR : Selectionner un appareil (SELECT [ID])";
  if (devices[currentDeviceIndex].commandCount >= MAX_COMMANDS_PER_DEVICE)
    return "ERREUR : Limite 30 commandes atteinte";
  currentMode = MODE_LEARN;
  learningCommandIndex = devices[currentDeviceIndex].commandCount;
  capture.hasPending    = false;
  capture.totalCaptured = learningCommandIndex;
  Serial.println("\n>>> MODE APPRENTISSAGE ACTIF");
  Serial.println("    Pointer la telecommande et appuyer sur un bouton");
  Serial.println("    Puis : NAME [nom]\n");
  return "OK : Apprentissage demarre — " + String(devices[currentDeviceIndex].brand);
}

String cmdStopLearn() {
  int total = learningCommandIndex;
  currentMode = MODE_IDLE;
  capture.hasPending = false;
  Serial.println(">>> Apprentissage termine — " + String(total) + " commande(s)\n");
  return "OK : Apprentissage termine — " + String(total) + " commande(s)";
}

// Appelee dans loop() quand le recepteur IR decode un signal
void handleLearnedSignal() {
  if (currentDeviceIndex < 0 || currentMode != MODE_LEARN) return;

  unsigned long now = millis();
  bool isRepeat  = (IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT);
  bool isUnknown = (IrReceiver.decodedIRData.protocol == UNKNOWN);
  bool isEmpty   = (IrReceiver.decodedIRData.address == 0 &&
                    IrReceiver.decodedIRData.command  == 0);
  bool tooSoon   = (now - lastSignalMs < MIN_SIGNAL_GAP_MS);

  // Ignorer : repetitions, INCONNU, doublons trop rapides
  if (isRepeat || isUnknown || isEmpty || tooSoon) return;

  lastSignalMs = now;

  // Stocker le signal valide
  capture.protocol = IrReceiver.decodedIRData.protocol;
  capture.address  = IrReceiver.decodedIRData.address;
  capture.command  = IrReceiver.decodedIRData.command;
  capture.hasPending = true;
  capture.totalCaptured++;

  // Sauvegarder avec nom temporaire
  IRCommand* slot = &devices[currentDeviceIndex].commands[learningCommandIndex];
  slot->protocol = capture.protocol;
  slot->address  = capture.address;
  slot->command  = capture.command;
  slot->isValid  = true;
  snprintf(slot->name, 32, "CMD_%d", learningCommandIndex);
  devices[currentDeviceIndex].commandCount++;
  learningCommandIndex++;

  // Afficher dans le Serial Monitor (comme l'IDE Arduino)
  Serial.println(">>> Signal capte !");
  Serial.println("    Protocole : " + String(getProtocolString(capture.protocol)));
  Serial.println("    Adresse   : 0x" + String(capture.address, HEX));
  Serial.println("    Commande  : 0x" + String(capture.command, HEX));
  Serial.println("    -> NAME [nom]\n");
}

String cmdNameCommand(String name) {
  name.trim();
  if (name.length() == 0) return "ERREUR : Nom vide";
  if (currentDeviceIndex < 0) return "ERREUR : Aucun appareil selectionne";
  int lastIdx = learningCommandIndex - 1;
  if (lastIdx < 0) return "ERREUR : Aucun signal a nommer";
  name.toCharArray(devices[currentDeviceIndex].commands[lastIdx].name, 32);
  capture.hasPending = false;
  saveDevices();
  Serial.println(">>> Commande nommee : " + name + "\n");
  return "OK : Commande nommee — " + name;
}


// ══════════════════════════════════════════════════════════════════════════════
//  APPAREILS
// ══════════════════════════════════════════════════════════════════════════════

String cmdAddDevice(String info) {
  if (deviceCount >= MAX_DEVICES) return "ERREUR : Maximum 10 appareils";
  info.trim();
  int sp = info.indexOf(' ');
  String brand = sp > 0 ? info.substring(0, sp) : info;
  String model = sp > 0 ? info.substring(sp + 1) : "Generic";
  brand.toCharArray(devices[deviceCount].brand, 32);
  model.toCharArray(devices[deviceCount].deviceName, 32);
  devices[deviceCount].deviceId     = deviceCount;
  devices[deviceCount].commandCount = 0;
  devices[deviceCount].isActive     = true;
  deviceCount++;
  saveDevices();
  return "OK : Ajoute — " + brand + " " + model + " [ID:" + String(deviceCount - 1) + "]";
}

String cmdSelectDevice(int id) {
  if (id < 0 || id >= deviceCount)
    return "ERREUR : ID invalide (0 a " + String(deviceCount - 1) + ")";
  currentDeviceIndex = id;
  return "OK : Selectionne — " + String(devices[id].brand) + " " + String(devices[id].deviceName);
}

String cmdDeleteDevice(int id) {
  if (id < 0 || id >= deviceCount) return "ERREUR : ID invalide";
  for (int i = id; i < deviceCount - 1; i++) { devices[i] = devices[i + 1]; devices[i].deviceId = i; }
  deviceCount--;
  if (currentDeviceIndex == id) currentDeviceIndex = -1;
  else if (currentDeviceIndex > id) currentDeviceIndex--;
  saveDevices();
  return "OK : Appareil " + String(id) + " supprime";
}

String cmdSendCommand(String cmdName) {
  if (currentDeviceIndex < 0) return "ERREUR : SELECT un appareil";
  TVDevice* dev = &devices[currentDeviceIndex];
  for (int i = 0; i < dev->commandCount; i++) {
    String stored = String(dev->commands[i].name); stored.toUpperCase();
    if (stored == cmdName) { sendIRCommand(&dev->commands[i]); return "OK : Envoye — " + cmdName; }
  }
  return "ERREUR : Commande introuvable — " + cmdName;
}


// ══════════════════════════════════════════════════════════════════════════════
//  MACROS
// ══════════════════════════════════════════════════════════════════════════════

String cmdMacroCreate(String name) {
  name.trim();
  if (macroCount >= MAX_MACROS) return "ERREUR : Maximum 5 macros";
  name.toCharArray(macros[macroCount].name, 32);
  macros[macroCount].stepCount = 0;
  macros[macroCount].isActive  = true;
  macroCount++;
  saveMacros();
  return "OK : Macro creee — " + name;
}

String cmdMacroAdd(String params) {
  params.trim();
  int s1 = params.indexOf(' ');
  if (s1 < 0) return "ERREUR : MACRO ADD [nom] [dev] [cmd] [ms]";
  String name = params.substring(0, s1); params = params.substring(s1 + 1);
  int s2 = params.indexOf(' ');
  if (s2 < 0) return "ERREUR : Syntaxe";
  int devId = params.substring(0, s2).toInt(); params = params.substring(s2 + 1);
  int s3 = params.indexOf(' ');
  String cmd = s3 > 0 ? params.substring(0, s3) : params;
  int dly    = s3 > 0 ? params.substring(s3 + 1).toInt() : 0;
  for (int i = 0; i < macroCount; i++) {
    if (String(macros[i].name) == name) {
      if (macros[i].stepCount >= MAX_MACRO_STEPS) return "ERREUR : Maximum 10 etapes";
      MacroStep* s = &macros[i].steps[macros[i].stepCount];
      s->deviceId = devId;
      cmd.toCharArray(s->commandName, 32);
      s->delayMs = dly;
      macros[i].stepCount++;
      saveMacros();
      return "OK : Etape ajoutee a " + name;
    }
  }
  return "ERREUR : Macro introuvable — " + name;
}

String cmdMacroRun(String name) {
  name.trim();
  for (int i = 0; i < macroCount; i++) {
    if (String(macros[i].name) == name) {
      for (int j = 0; j < macros[i].stepCount; j++) {
        MacroStep* s = &macros[i].steps[j];
        if (s->deviceId >= 0 && s->deviceId < deviceCount) {
          for (int k = 0; k < devices[s->deviceId].commandCount; k++) {
            if (String(devices[s->deviceId].commands[k].name) == String(s->commandName)) {
              sendIRCommand(&devices[s->deviceId].commands[k]); break;
            }
          }
        }
        if (s->delayMs > 0) delay(s->delayMs);
      }
      return "OK : Macro terminee — " + name;
    }
  }
  return "ERREUR : Macro introuvable — " + name;
}

String cmdMacroDelete(String name) {
  name.trim();
  for (int i = 0; i < macroCount; i++) {
    if (String(macros[i].name) == name) {
      for (int j = i; j < macroCount - 1; j++) macros[j] = macros[j + 1];
      macroCount--; saveMacros();
      return "OK : Macro supprimee — " + name;
    }
  }
  return "ERREUR : Macro introuvable — " + name;
}


// ══════════════════════════════════════════════════════════════════════════════
//  GROUPES
// ══════════════════════════════════════════════════════════════════════════════

String cmdGroupCreate(String name) {
  name.trim();
  if (groupCount >= MAX_GROUPS) return "ERREUR : Maximum 5 groupes";
  name.toCharArray(groups[groupCount].name, 32);
  groups[groupCount].deviceCount = 0;
  groups[groupCount].isActive    = true;
  groupCount++;
  saveGroups();
  return "OK : Groupe cree — " + name;
}

String cmdGroupAdd(String params) {
  params.trim();
  int s = params.indexOf(' ');
  if (s < 0) return "ERREUR : GROUP ADD [nom] [dev_id]";
  String name = params.substring(0, s);
  int devId = params.substring(s + 1).toInt();
  for (int i = 0; i < groupCount; i++) {
    if (String(groups[i].name) == name) {
      if (groups[i].deviceCount >= MAX_GROUP_DEVICES) return "ERREUR : Maximum 5 appareils";
      groups[i].deviceIds[groups[i].deviceCount++] = devId;
      saveGroups();
      return "OK : Dev " + String(devId) + " ajoute a " + name;
    }
  }
  return "ERREUR : Groupe introuvable — " + name;
}

String cmdGroupSend(String params) {
  params.trim();
  int s = params.indexOf(' ');
  if (s < 0) return "ERREUR : GROUP SEND [nom] [commande]";
  String name = params.substring(0, s);
  String cmd  = params.substring(s + 1);
  for (int i = 0; i < groupCount; i++) {
    if (String(groups[i].name) == name) {
      for (int j = 0; j < groups[i].deviceCount; j++) {
        int d = groups[i].deviceIds[j];
        if (d >= 0 && d < deviceCount) {
          for (int k = 0; k < devices[d].commandCount; k++) {
            if (String(devices[d].commands[k].name) == cmd) { sendIRCommand(&devices[d].commands[k]); delay(200); break; }
          }
        }
      }
      return "OK : " + cmd + " envoye au groupe " + name;
    }
  }
  return "ERREUR : Groupe introuvable — " + name;
}

String cmdGroupDelete(String name) {
  name.trim();
  for (int i = 0; i < groupCount; i++) {
    if (String(groups[i].name) == name) {
      for (int j = i; j < groupCount - 1; j++) groups[j] = groups[j + 1];
      groupCount--; saveGroups();
      return "OK : Groupe supprime — " + name;
    }
  }
  return "ERREUR : Groupe introuvable — " + name;
}


// ══════════════════════════════════════════════════════════════════════════════
//  FAVORIS
// ══════════════════════════════════════════════════════════════════════════════

String cmdFavAdd(String params) {
  params.trim();
  if (favoriteCount >= MAX_FAVORITES) return "ERREUR : Maximum 10 favoris";
  int s1 = params.indexOf(' ');
  if (s1 < 0) return "ERREUR : FAV ADD [raccourci] [dev_id] [commande]";
  String sc = params.substring(0, s1); params = params.substring(s1 + 1);
  int s2 = params.indexOf(' ');
  if (s2 < 0) return "ERREUR : Syntaxe";
  int devId = params.substring(0, s2).toInt();
  String cmd = params.substring(s2 + 1);
  sc.toCharArray(favorites[favoriteCount].shortcut, 8);
  favorites[favoriteCount].deviceId = devId;
  cmd.toCharArray(favorites[favoriteCount].commandName, 32);
  favorites[favoriteCount].isActive = true;
  favoriteCount++;
  saveFavorites();
  return "OK : Favori ajoute — " + sc;
}

String cmdFavExec(String sc) {
  sc.trim();
  for (int i = 0; i < favoriteCount; i++) {
    if (String(favorites[i].shortcut) == sc) {
      int d = favorites[i].deviceId;
      if (d >= 0 && d < deviceCount) {
        for (int j = 0; j < devices[d].commandCount; j++) {
          if (String(devices[d].commands[j].name) == String(favorites[i].commandName)) {
            sendIRCommand(&devices[d].commands[j]);
            return "OK : Favori execute — " + sc;
          }
        }
      }
      return "ERREUR : Commande introuvable pour " + sc;
    }
  }
  return "ERREUR : Favori introuvable — " + sc;
}

String cmdFavDelete(String sc) {
  sc.trim();
  for (int i = 0; i < favoriteCount; i++) {
    if (String(favorites[i].shortcut) == sc) {
      for (int j = i; j < favoriteCount - 1; j++) favorites[j] = favorites[j + 1];
      favoriteCount--; saveFavorites();
      return "OK : Favori supprime — " + sc;
    }
  }
  return "ERREUR : Favori introuvable — " + sc;
}


// ══════════════════════════════════════════════════════════════════════════════
//  TIMERS
// ══════════════════════════════════════════════════════════════════════════════

String cmdTimerAdd(String params) {
  params.trim();
  if (timerCount >= MAX_TIMERS) return "ERREUR : Maximum 5 timers";
  int s1 = params.indexOf(' ');
  if (s1 < 0) return "ERREUR : TIMER [sec] [dev_id] [commande]";
  int sec = params.substring(0, s1).toInt(); params = params.substring(s1 + 1);
  int s2  = params.indexOf(' ');
  if (s2 < 0) return "ERREUR : Syntaxe";
  int devId = params.substring(0, s2).toInt();
  String cmd = params.substring(s2 + 1);
  timers[timerCount].targetTime = millis() + (unsigned long)sec * 1000UL;
  timers[timerCount].deviceId   = devId;
  cmd.toCharArray(timers[timerCount].commandName, 32);
  timers[timerCount].isActive   = true;
  timerCount++;
  return "OK : Timer " + String(sec) + "s -> " + cmd;
}

String cmdTimerDelete(int index) {
  if (index < 0 || index >= timerCount) return "ERREUR : Index invalide";
  for (int i = index; i < timerCount - 1; i++) timers[i] = timers[i + 1];
  timerCount--;
  return "OK : Timer supprime";
}

void checkTimers() {
  unsigned long now = millis();
  for (int i = 0; i < timerCount; i++) {
    if (timers[i].isActive && now >= timers[i].targetTime) {
      int d = timers[i].deviceId;
      String cmd = String(timers[i].commandName);
      Serial.println(">>> Timer : " + cmd + " -> Dev " + String(d));
      if (d >= 0 && d < deviceCount) {
        for (int j = 0; j < devices[d].commandCount; j++) {
          if (String(devices[d].commands[j].name) == cmd) { sendIRCommand(&devices[d].commands[j]); break; }
        }
      }
      timers[i].isActive = false;
      for (int j = i; j < timerCount - 1; j++) timers[j] = timers[j + 1];
      timerCount--;
      i--;
    }
  }
}


// ══════════════════════════════════════════════════════════════════════════════
//  ENVOI IR
// ══════════════════════════════════════════════════════════════════════════════
void sendIRCommand(IRCommand* cmd) {
  switch (cmd->protocol) {
    case NEC:     IrSender.sendNEC(cmd->address, cmd->command, 1);       break;
    case RC5:     IrSender.sendRC5(cmd->address, cmd->command, 1, true); break;
    case RC6:     IrSender.sendRC6(cmd->address, cmd->command, 1, true); break;
    case SAMSUNG: IrSender.sendSamsung(cmd->address, cmd->command, 1);   break;
    case SONY:    IrSender.sendSony(cmd->address, cmd->command, 1);      break;
    case LG:      IrSender.sendLG(cmd->address, cmd->command, 1);        break;
    default:      IrSender.sendNEC(cmd->address, cmd->command, 1);       break;
  }
}


// ══════════════════════════════════════════════════════════════════════════════
//  SAUVEGARDE FLASH
// ══════════════════════════════════════════════════════════════════════════════
void saveDevices() {
  preferences.putInt("deviceCount", deviceCount);
  for (int i = 0; i < deviceCount; i++) {
    String px = "dev" + String(i) + "_";
    preferences.putString((px + "brand").c_str(),  devices[i].brand);
    preferences.putString((px + "name").c_str(),   devices[i].deviceName);
    preferences.putInt((px + "cmdCnt").c_str(),    devices[i].commandCount);
    for (int j = 0; j < devices[i].commandCount; j++) {
      String cp = px + "cmd" + String(j) + "_";
      preferences.putString((cp + "name").c_str(),  devices[i].commands[j].name);
      preferences.putUChar((cp + "proto").c_str(),  (uint8_t)devices[i].commands[j].protocol);
      preferences.putUInt((cp + "addr").c_str(),    devices[i].commands[j].address);
      preferences.putUInt((cp + "cmd").c_str(),     devices[i].commands[j].command);
    }
  }
}
void saveMacros()    { preferences.putInt("macroCount",  macroCount);   }
void saveGroups()    { preferences.putInt("groupCount",  groupCount);   }
void saveFavorites() { preferences.putInt("favCount",    favoriteCount); }


// ══════════════════════════════════════════════════════════════════════════════
//  JSON STATUS
// ══════════════════════════════════════════════════════════════════════════════
String buildJsonStatus() {
  String j = "{\"selected\":" + String(currentDeviceIndex) + ",\"devices\":[";
  for (int i = 0; i < deviceCount; i++) {
    if (i) j += ",";
    j += "{\"id\":" + String(i) + ",\"brand\":\"" + String(devices[i].brand) + "\",\"name\":\"" + String(devices[i].deviceName) + "\",\"commands\":[";
    for (int k = 0; k < devices[i].commandCount; k++) {
      if (k) j += ",";
      j += "\"" + String(devices[i].commands[k].name) + "\"";
    }
    j += "]}";
  }
  j += "],\"macros\":[";
  for (int i = 0; i < macroCount; i++) {
    if (i) j += ",";
    j += "{\"name\":\"" + String(macros[i].name) + "\",\"steps\":[";
    for (int k = 0; k < macros[i].stepCount; k++) {
      if (k) j += ",";
      j += "{\"devId\":" + String(macros[i].steps[k].deviceId) + ",\"cmd\":\"" + String(macros[i].steps[k].commandName) + "\",\"delay\":" + String(macros[i].steps[k].delayMs) + "}";
    }
    j += "]}";
  }
  j += "],\"groups\":[";
  for (int i = 0; i < groupCount; i++) {
    if (i) j += ",";
    j += "{\"name\":\"" + String(groups[i].name) + "\",\"devices\":[";
    for (int k = 0; k < groups[i].deviceCount; k++) {
      if (k) j += ",";
      j += String(groups[i].deviceIds[k]);
    }
    j += "]}";
  }
  j += "],\"favs\":[";
  for (int i = 0; i < favoriteCount; i++) {
    if (i) j += ",";
    j += "{\"shortcut\":\"" + String(favorites[i].shortcut) + "\",\"devId\":" + String(favorites[i].deviceId) + ",\"cmd\":\"" + String(favorites[i].commandName) + "\"}";
  }
  j += "],\"timers\":[";
  unsigned long now = millis();
  for (int i = 0; i < timerCount; i++) {
    if (i) j += ",";
    long rem = max(0L, (long)((timers[i].targetTime - now) / 1000UL));
    j += "{\"devId\":" + String(timers[i].deviceId) + ",\"cmd\":\"" + String(timers[i].commandName) + "\",\"remaining\":" + String(rem) + "}";
  }
  j += "]}";
  return j;
}


// ══════════════════════════════════════════════════════════════════════════════
//  AFFICHAGE SERIAL MONITOR
// ══════════════════════════════════════════════════════════════════════════════
void printMenu() {
  Serial.println("\n=== MENU ===");
  Serial.println("ADD [Marque] [Modele]  |  LIST  |  SELECT [ID]  |  DELETE [ID]");
  Serial.println("LEARN  |  NAME [nom]  |  STOP  |  SHOW  |  SEND [commande]");
  Serial.println("MACRO CREATE/ADD/RUN/LIST/DELETE");
  Serial.println("GROUP CREATE/ADD/SEND/LIST/DELETE");
  Serial.println("FAV ADD [F1] [dev] [cmd]  |  FAV [F1]  |  FAV LIST  |  FAV DELETE");
  Serial.println("TIMER [sec] [dev] [cmd]  |  TIMER LIST  |  TIMER DELETE [id]");
  Serial.println("STATUS\n");
}

void printStatus() {
  Serial.println("\n=== STATUS ===");
  Serial.println("IP        : " + WiFi.localIP().toString());
  Serial.println("Appareils : " + String(deviceCount) + "/" + String(MAX_DEVICES));
  Serial.println("Macros    : " + String(macroCount)  + "/" + String(MAX_MACROS));
  Serial.println("Groupes   : " + String(groupCount)  + "/" + String(MAX_GROUPS));
  Serial.println("Favoris   : " + String(favoriteCount) + "/" + String(MAX_FAVORITES));
  Serial.println("Memoire   : " + String(ESP.getFreeHeap()) + " o libres");
  if (currentDeviceIndex >= 0)
    Serial.println("Selectionne: " + String(devices[currentDeviceIndex].brand) + " " + String(devices[currentDeviceIndex].deviceName));
  Serial.println();
}

void listDevices() {
  Serial.println("\n=== APPAREILS ===");
  if (!deviceCount) { Serial.println("Aucun\n"); return; }
  for (int i = 0; i < deviceCount; i++) {
    String sel = (i == currentDeviceIndex) ? " <--" : "";
    Serial.println("[" + String(i) + "] " + String(devices[i].brand) + " " + String(devices[i].deviceName) + " (" + String(devices[i].commandCount) + " cmds)" + sel);
  }
  Serial.println();
}

void showCurrentDeviceCommands() {
  if (currentDeviceIndex < 0) { Serial.println("ERREUR : SELECT un appareil\n"); return; }
  TVDevice* d = &devices[currentDeviceIndex];
  Serial.println("\n=== COMMANDES : " + String(d->brand) + " " + String(d->deviceName) + " ===");
  for (int i = 0; i < d->commandCount; i++)
    Serial.println("[" + String(i) + "] " + String(d->commands[i].name) + " (" + String(getProtocolString(d->commands[i].protocol)) + ")");
  Serial.println();
}

void listMacros() {
  Serial.println("\n=== MACROS ===");
  for (int i = 0; i < macroCount; i++)
    Serial.println("[" + String(i) + "] " + String(macros[i].name) + " (" + String(macros[i].stepCount) + " etapes)");
  if (!macroCount) Serial.println("Aucune");
  Serial.println();
}

void listGroups() {
  Serial.println("\n=== GROUPES ===");
  for (int i = 0; i < groupCount; i++) {
    String devs = "";
    for (int j = 0; j < groups[i].deviceCount; j++) { devs += String(groups[i].deviceIds[j]); if (j < groups[i].deviceCount - 1) devs += ","; }
    Serial.println("[" + String(i) + "] " + String(groups[i].name) + " -> [" + devs + "]");
  }
  if (!groupCount) Serial.println("Aucun");
  Serial.println();
}

void listFavorites() {
  Serial.println("\n=== FAVORIS ===");
  for (int i = 0; i < favoriteCount; i++)
    Serial.println(String(favorites[i].shortcut) + " -> Dev " + String(favorites[i].deviceId) + " / " + String(favorites[i].commandName));
  if (!favoriteCount) Serial.println("Aucun");
  Serial.println();
}

void listTimers() {
  Serial.println("\n=== TIMERS ===");
  unsigned long now = millis();
  for (int i = 0; i < timerCount; i++) {
    long rem = max(0L, (long)((timers[i].targetTime - now) / 1000UL));
    Serial.println("[" + String(i) + "] " + String(rem) + "s -> Dev " + String(timers[i].deviceId) + " / " + String(timers[i].commandName));
  }
  if (!timerCount) Serial.println("Aucun");
  Serial.println();
}