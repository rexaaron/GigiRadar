#pragma once
constexpr char otaPage[]=R"html(<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>GigiRadar · Firmware</title>
<style>
:root{color-scheme:dark;--green:#73efae;--dim:#a1b7c5;--border:#294350}
*{box-sizing:border-box}body{margin:0;background:#08121b;color:#eff8ff;font:16px/1.5 system-ui,sans-serif}
main{width:min(100% - 32px,560px);margin:7vh auto}header,.row{display:flex;align-items:center;gap:12px}
header{font-weight:650;color:var(--green)}h1{font-size:30px;letter-spacing:-1px;margin:14px 0}
h2{font-size:19px;margin:0 0 12px}p,small,footer{color:var(--dim);font-size:14px}small{display:block;margin:6px 0}
form,section{padding:21px;border-radius:20px;background:#10212e;border:1px solid #203845;margin-bottom:16px}
label{display:block;margin:15px 0 5px}input,select,button{font:inherit;border:1px solid var(--border);border-radius:11px;
padding:11px 12px;color:inherit;background:#091721;width:100%;min-width:0}button{font-weight:600;cursor:pointer;background:#213847}
button.primary{color:#08241b;background:var(--green);border-color:transparent}button:disabled{opacity:.5;cursor:default}
button:enabled:hover{filter:brightness(1.13)}input[type=checkbox]{accent-color:var(--green);width:22px;height:22px;margin:0}
form button,.row.actions{margin-top:16px}.actions button{margin:0}#code{letter-spacing:.25em;font:600 23px monospace;text-align:center}
#message{color:var(--green);margin:0 0 16px;overflow-wrap:anywhere}#message.error{color:#ffbe83}
#build{margin:0 0 8px}#pair{max-width:430px}#auto{flex:none}progress{width:100%;accent-color:var(--green)}
[hidden]{display:none!important}footer{margin:20px 4px}
</style>
<main>
<header><svg width="32" height="32" viewBox="0 0 32 32" stroke="currentColor" fill="none" stroke-width="1.7">
<circle cx="16" cy="16" r="14"/><circle cx="16" cy="16" r="8" opacity=".5"/><path d="M16 16L26 6M2 16h28M16 2v28" opacity=".6"/><circle cx="21" cy="11" r="2" fill="currentColor"/></svg>GigiRadar</header>
<h1>Firmware updates</h1>
<p id="build"></p><div id="message" role="status"></div>
<form id="pair">
<h2>Pair with your display</h2>
<p>On the radar, open <b>Settings → Updates</b>. Enter the eight digits shown on screen.</p>
<label for="code">Pairing code</label>
<input id="code" inputmode="numeric" pattern="[0-9]{8}" maxlength="8" required autocomplete="off" placeholder="00000000">
<button class="primary">Pair device</button>
</form>
<div id="controls" hidden>
<section>
<h2>Upload from this device</h2>
<p>Choose a signed GigiRadar .ota file. The radar will restart after verification.</p>
<input aria-label="Firmware package" type="file" id="file" accept=".ota">
<progress id="progress" max="100" hidden></progress>
<div class="row actions"><button id="upload" class="primary">Upload and install</button></div>
</section>
<form id="config">
<h2>Update settings</h2>
<label for="source">Download source</label>
<select id="source"><option value="manual">Uploads only</option><option value="url">Direct URL</option><option value="github">GitHub Releases</option></select>
<div id="remote">
<label id="label" for="address"></label>
<input id="address" maxlength="384" spellcheck="false" autocapitalize="off" autocomplete="off">
<small id="hint"></small>
<label for="minutes">Check every (minutes)</label>
<input id="minutes" type="number" inputmode="numeric" min="0" max="10080" step="1" value="0" required>
<small>Enter 1–10080 minutes, or 0 for manual checks.</small>
<label class="row"><input type="checkbox" id="auto"> Install new builds automatically</label>
<small>Automatic installation restarts your radar when a newer signed build is found.</small>
</div>
<button class="primary">Save settings</button>
<div id="commands" class="row actions"><button type="button" id="check">Check now</button><button type="button" id="install">Install latest</button></div>
</form>
</div>
<footer>Use only on a trusted local network. Pairing expires after ten minutes or a restart. Keep power connected while updating.</footer>
</main>
<script>
const $=id=>document.getElementById(id);
let code='',timer,saved,working=false;
function message(t,error=false){$('message').textContent=t;$('message').className=error?'error':''}
function lock(value){working=value;document.querySelectorAll('button').forEach(b=>b.disabled=value)}
function form(){
 const source=$('source').value, manual=source==='manual', minutes=manual?0:Number($('minutes').value);
 return {source,address:manual?'':$('address').value.trim(),minutes,automatic:!!minutes&&$('auto').checked};
}
function options(){
 const f=form(),gh=f.source==='github',manual=f.source==='manual';
 $('remote').hidden=manual;$('address').required=!manual;$('minutes').disabled=manual;
 $('label').textContent=gh?'Public repository':'Package URL';
 $('address').placeholder=gh?'owner/repository':'https://example.org/gigiradar-freenove.ota';
 $('hint').textContent=gh?'Uses gigiradar-freenove.ota from the latest public release.':'Use HTTPS, or HTTP to a private LAN IP. Leave credentials out of the URL.';
 $('auto').disabled=!f.minutes;if(!f.minutes)$('auto').checked=false;
 $('commands').hidden=manual||JSON.stringify(saved)!==JSON.stringify(f);
}
function unpair(){
 clearTimeout(timer);code='';$('pair').hidden=false;$('controls').hidden=true;$('build').textContent='';
 $('config').reset();$('file').value='';saved=null;
}
function display(s,load){
 $('pair').hidden=true;$('controls').hidden=false;
 $('build').textContent='Build '+s.build+'  ·  '+s.slot+(s.failed?'  ·  Last rollback from '+s.failed:'');
 message(s.status+(s.candidate?' · build '+s.candidate:'')+(s.busy&&s.progress?' · '+s.progress+'%':''));
 if(load){
   for(const k of ['source','address','minutes'])$(k).value=s[k];
   $('auto').checked=s.automatic;saved=form();options();
 }
 if(s.reboot){unpair();message('Restarting. Wait 20 seconds, then pair again to verify the build.');return}
 if(s.busy){lock(true);timer=setTimeout(()=>run('/status'),1500)}
 else lock(false);
}
async function run(path,body,load=false){
 clearTimeout(timer);timer=null;lock(true);
 try{
   const r=await fetch(path,{method:'POST',headers:{'X-Gigi-Code':code,'Content-Type':'application/json'},body});
   if(!r.ok){if(r.status===403)unpair();throw Error(await r.text())}
   display(await r.json(),load);
 }catch(e){message(e.message,true)}
 finally{if(!timer||$('controls').hidden||!working)lock(false)}
}
$('pair').onsubmit=e=>{e.preventDefault();code=$('code').value;$('code').value='';run('/status',undefined,true)};
$('config').oninput=options;
$('source').onchange=()=>{$('address').value=$('source').value===saved.source?saved.address:'';options()};
$('config').onsubmit=e=>{e.preventDefault();run('/settings',JSON.stringify(form()),true)};
$('check').onclick=()=>run('/check');
$('install').onclick=()=>{if(confirm('Install the latest signed build and restart?'))run('/install')};
$('upload').onclick=()=>{
 const file=$('file').files[0];
 if(!file||!file.name.endsWith('.ota')||file.size<129||file.size>6553728)return message('Choose a signed .ota package.',true);
 if(!confirm('Install '+file.name+' and restart?'))return;
 const x=new XMLHttpRequest(),bar=$('progress');lock(true);bar.hidden=false;bar.value=0;message('Uploading…');
 x.open('POST','/upload');x.setRequestHeader('X-Gigi-Code',code);x.setRequestHeader('Content-Type','application/octet-stream');
 x.upload.onprogress=e=>{if(e.lengthComputable)bar.value=e.loaded*100/e.total};
 x.onload=()=>{if(x.status===200)display(JSON.parse(x.responseText),false);else{if(x.status===403)unpair();message(x.responseText,true)}};
 x.onerror=()=>message('Connection interrupted. Check the display and pair again.',true);
 x.onloadend=()=>{bar.hidden=true;lock(false)};x.send(file);
};
</script></html>)html";
