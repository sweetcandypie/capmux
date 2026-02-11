<!DOCTYPE html>
<html lang="th">
<head>
<meta charset="utf-8">
<title>Teachable Machine + MQTT — Web Diagnostics</title>
<meta name="viewport" content="width=device-width, initial-scale=1" />

<script src="https://cdn.jsdelivr.net/npm/@tensorflow/tfjs@4.21.0/dist/tf.min.js"></script>
<script src="https://cdn.jsdelivr.net/npm/@teachablemachine/image@0.8.4/dist/teachablemachine-image.min.js"></script>

<!-- ✅ อัปเดตเป็น Paho MQTT 1.1.0 -->
<script src="https://unpkg.com/paho-mqtt@1.1.0/paho-mqtt-min.js"></script>

<style>
:root {--ok:#16a34a;--warn:#eab308;--err:#dc2626;--muted:#6b7280;--bg:#0b1020;--panel:#11172a;--panel-2:#0f1526;--text:#e5e7eb;}
html,body{height:100%;margin:0;font-family:ui-sans-serif,system-ui;background:radial-gradient(1000px 600px at 10% -20%,#1b2550,var(--bg));color:var(--text);display:flex;flex-direction:column;align-items:center;}
header{width:100%;max-width:1100px;padding:24px 16px 8px;}
h1{margin:0 0 8px;font-size:22px;font-weight:700;}
.sub{color:#9ca3af;font-size:13px;}
.grid{width:100%;max-width:1100px;display:grid;gap:12px;grid-template-columns:360px 1fr;padding:8px 16px 24px;box-sizing:border-box;}
@media(max-width:960px){.grid{grid-template-columns:1fr;}}
.card{background:linear-gradient(180deg,var(--panel),var(--panel-2));border-radius:16px;box-shadow:0 6px 30px rgba(0,0,0,.28);border:1px solid rgba(255,255,255,.06);}
.card h3{margin:0;padding:14px 16px;font-size:15px;border-bottom:1px solid rgba(255,255,255,.06);color:#cbd5e1;font-weight:600;}
.card .content{padding:14px 16px 16px;}
.row{display:flex;align-items:center;gap:10px;margin:8px 0;font-size:14px;}
.dot{width:10px;height:10px;border-radius:50%;background:var(--muted);}
.dot.ok{background:var(--ok);}
.dot.warn{background:var(--warn);}
.dot.err{background:var(--err);}
.btns{display:flex;flex-wrap:wrap;gap:8px;}
button{appearance:none;border:1px solid rgba(255,255,255,.12);background:#111827;color:#fff;padding:9px 14px;font-size:14px;border-radius:10px;cursor:pointer;}
button:hover{filter:brightness(1.05);}
.kv{display:grid;grid-template-columns:120px 1fr;gap:8px 12px;font-size:13px;color:#cbd5e1;}
.kv code{color:#e5e7eb;}
.log{height:200px;background:#0b1224;border-radius:12px;padding:8px;overflow:auto;font-family:monospace;font-size:12px;border:1px solid rgba(255,255,255,.06);}
#webcam-container canvas{width:100%;max-width:640px;border-radius:12px;}
.labels{font-size:13px;display:grid;gap:6px;}
.labels .bar{background:rgba(255,255,255,.06);border-radius:8px;overflow:hidden;position:relative;}
.labels .bar>span{display:block;height:22px;padding:0 8px;line-height:22px;}
.labels .bar::after{content:"";position:absolute;inset:0;width:var(--w,0%);background:linear-gradient(90deg,#2563eb,#4f46e5);opacity:.35;}
</style>
</head>

<body>

<header>
<h1>Teachable Machine + MQTT — Diagnostics</h1>
<div class="sub">GitHub Pages Ready</div>
</header>

<div class="grid">

<section class="card">
<h3>สถานะระบบ</h3>
<div class="content">
<div class="row"><span id="dot-mqtt" class="dot"></span> MQTT: <span id="mqtt-state">disconnected</span></div>
<div class="row"><span id="dot-model" class="dot"></span> Model: <span id="model-state">idle</span></div>
<div class="row"><span id="dot-cam" class="dot"></span> Camera: <span id="cam-state">idle</span></div>
</div>
</section>

<section class="card">
<h3>ควบคุม</h3>
<div class="content">
<button onclick="startAll('environment')">Start Back Camera</button>
<button onclick="startAll('user')">Start Front Camera</button>
<button onclick="stopAll()">Stop</button>
<button onclick="safePublish('TEST:'+Date.now())">Test Publish</button>
<div id="log" class="log"></div>
</div>
</section>

<section class="card" style="grid-column:1/-1;">
<h3>กล้อง & การทำนาย</h3>
<div class="content">
<div id="webcam-container"></div>
<div id="label-container" class="labels"></div>
</div>
</section>

</div>

<script>
const TM_URL="https://teachablemachine.withgoogle.com/models/uQFEg8LX0/";
const MQTT_HOST="broker.hivemq.com";
const MQTT_PORT=8884;
const MQTT_PATH="/mqtt";
const MQTT_TOPIC="Opzaa1";
const CONF_THRESHOLD=0.90;
const PUBLISH_DEBOUNCE_MS=5500;

const $=s=>document.querySelector(s);
const log=(...a)=>{const d=document.createElement("div");d.textContent=a.join(" ");$("#log").appendChild(d);$("#log").scrollTop=$("#log").scrollHeight;}

let mqttClient=null,clientId=null;
let model,webcam,labelContainer,maxPredictions;
let lastSentAt=0,running=false;

function connectMQTT(){
return new Promise((resolve,reject)=>{
clientId="web_"+Math.floor(Math.random()*10000);
mqttClient=new Paho.MQTT.Client(MQTT_HOST,Number(MQTT_PORT),MQTT_PATH,clientId);

mqttClient.onConnectionLost=()=>{$("#mqtt-state").textContent="lost";};
mqttClient.onMessageArrived=msg=>log("RX:",msg.payloadString);

mqttClient.connect({
useSSL:true,
timeout:20,
keepAliveInterval:60,
cleanSession:true,
reconnect:true,   // ✅ เพิ่ม reconnect
mqttVersion:4,
onSuccess:()=>{$("#mqtt-state").textContent="connected";resolve();},
onFailure:e=>{log("MQTT Error",e.errorMessage);reject();}
});
});
}

function safePublish(payload){
if(!mqttClient||!mqttClient.isConnected()){
log("Publish skipped (MQTT not connected)");
return false;
}
const msg=new Paho.MQTT.Message(payload);
msg.destinationName=MQTT_TOPIC;
mqttClient.send(msg);
log("TX:",payload);
return true;
}

async function loadModel(){
$("#model-state").textContent="loading";
model=await tmImage.load(TM_URL+"model.json",TM_URL+"metadata.json");
maxPredictions=model.getTotalClasses();
$("#model-state").textContent="ready";
}

async function startCamera(facingMode){
webcam=new tmImage.Webcam(320,320,false);
await webcam.setup({facingMode});
await webcam.play();
$("#webcam-container").innerHTML="";
$("#webcam-container").appendChild(webcam.canvas);
}

function buildLabels(){
labelContainer=$("#label-container");
labelContainer.innerHTML="";
for(let i=0;i<maxPredictions;i++){
const row=document.createElement("div");
row.className="bar";
const span=document.createElement("span");
row.appendChild(span);
labelContainer.appendChild(row);
}
}

async function loop(){
if(!running)return;
webcam.update();
await predict();
requestAnimationFrame(loop);
}

async function predict(){
const preds=await model.predict(webcam.canvas);
for(let i=0;i<maxPredictions;i++){
const p=preds[i];
const row=labelContainer.children[i];
const perc=Math.round(p.probability*100);
row.style.setProperty("--w",perc+"%");
row.firstChild.textContent=`${p.className}: ${p.probability.toFixed(2)}`;
}
let best=preds.reduce((a,b)=>a.probability>b.probability?a:b);
if(best.probability>=CONF_THRESHOLD&&Date.now()-lastSentAt>=PUBLISH_DEBOUNCE_MS){
lastSentAt=Date.now();
safePublish(best.className);
}
}

async function startAll(facing){
await connectMQTT();
await loadModel();
await startCamera(facing);
buildLabels();
running=true;
loop();
}

function stopAll(){
running=false;
if(webcam)webcam.stop();
if(mqttClient&&mqttClient.isConnected())mqttClient.disconnect();
$("#mqtt-state").textContent="disconnected";
}
</script>

</body>
</html>
