const $ = id => document.getElementById(id);
const pins = ['A0','A1','A2','A3','D4','D7','D5','D6'];
const WEB_UI_VERSION = '0.1.54';
const APP_DOWNLOAD_URL='https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/downloads/Hermesh.apk';
const APP_UPDATE_URL='https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/downloads/latest.json';
const APP_FIRST_UPDATE_VERSION='0.1.23';
const androidAppVersion=navigator.userAgent.match(/\bHermeshAndroid\/(\d+(?:\.\d+)+)\b/)?.[1];
// De volgorde op het scherm volgt de pinnummers, de slots blijven ongewijzigd.
const outputSlots = [4,6,7,5];
const esc = value => String(value ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const shutterTurtleIcon='<svg class="shutter-turtle-icon" viewBox="0 0 34 24" aria-hidden="true" focusable="false"><path fill="currentColor" d="M5 16a10 10 0 0 1 20 0H5Zm4 0h4v5H9zm10 0h4v5h-4zM5 14l-4 3 4 1z"/><circle cx="28" cy="13" r="3" fill="currentColor"/></svg>';
const bit = (mask, i) => !!(mask & (1 << i));
let refreshing = false, acting = false, failures = 0, noticeTimer, nodesFresh = false;
let gatewayFeedbackTimer;
const appearanceDefaults={theme:'dark',accent:'blue',density:'comfortable',corners:'soft',cardStyle:'filled',background:'solid',transparency:0,buttonTransparency:0,showShutters:true,showCamera:true,dashboardColumns:2,favoriteColumns:2};
const appearanceKey='hermeshDeviceAppearanceV1';
const backgroundImageKey='hermeshDeviceBackgroundImageV1';
const dashboardKey='hermeshDeviceDashboardV1';
const navOrderKey='hermeshDeviceNavOrderV1';
const installationKey='hermeshInstallationId';
const dailySeenKey='hermeshDailyReportSeen';
let dailySelected=0, dailyRequest=0;
let gatewaySettings={gatewayName:'Hermesh',tempUnit:'C',...appearanceDefaults};
let deviceAppearance=readPreference(appearanceKey);
let settings={...gatewaySettings,...deviceAppearance}, lastNodes=[];
let historyNode=null, historyHours=1, historyRequest=0, historyData=null;
const historySelections={temperature:null,humidity:null};
let dashboardLayout=[], dashboardReady=false, dashboardEditing=false, dashboardDirty=false;
let dashboardDrag=null, dashboardLoading=false, legacyDashboard=null;
let climateFavoriteBusy=false;
let favoriteOrder=[];
const pairSearch={starting:false,canceling:false,active:false,endAt:0,timer:0,revision:0};
let dashboardGroups=[];
const groupPending=new Map();
let automationData=null, automationEditing=false, automationLoad=0, automationSignature='', managementPage='';
let thermostatData=null, thermostatEditing=false;
let thermostatEditorLoad=0;
const thermostatBusy=new Set();
const thermostatDrags=new Map(), thermostatPreviews=new Map();
const thermostatStepTimers=new Map();
const thermostatStepDelay=500;
const pulseWindows=new Map();
const outputCommands=new Map();
let commandRefreshTimer=0;
const outputKey=(node,index)=>node+':'+index;
function watchCommands(nodes) {
  const now=Date.now();
  for(const [key,command] of outputCommands) {
    if(command.status!=='pending') {
      if(now-command.finished>6000) outputCommands.delete(key);
      continue;
    }
    const n=nodes.find(item=>Number(item.nodeId)===command.node);
    const seq=n?.outputSequence?.[command.index];
    const mask=1<<command.index;
    if(seq===command.sequence && n?.outputConfirmedMask&mask) command.status='confirmed';
    else if(seq===command.sequence && n?.outputFailedMask&mask) command.status='failed';
    else if(seq!=null && seq!==command.sequence) command.status='failed';
    else if(now-command.started>12000) command.status='failed';
    if(command.status!=='pending') {
      command.finished=now;
      gatewayFeedback(command.status==='confirmed'?'Schakeling bevestigd':'Geen bevestiging van node',command.status==='failed');
    }
  }
  if([...outputCommands.values()].some(c=>c.status==='pending')) {
    if(!commandRefreshTimer) commandRefreshTimer=setTimeout(()=>{commandRefreshTimer=0;refresh();},900);
  } else if(commandRefreshTimer) { clearTimeout(commandRefreshTimer); commandRefreshTimer=0; }
  for(const [id,group] of groupPending) {
    let confirmed=0,failed=false;
    for(const member of group.members) {
      const n=nodes.find(item=>Number(item.nodeId)===member.node);
      const seq=n?.outputSequence?.[member.index];
      const mask=1<<member.index;
      if(seq!=null && seq!==member.previous) {
        if(bit(n.outputFailedMask,member.index)) failed=true;
        else if(bit(n.outputConfirmedMask,member.index)) confirmed++;
      }
    }
    if(confirmed===group.members.length || failed || now-group.started>30000) {
      groupPending.delete(id);
      gatewayFeedback(confirmed===group.members.length?'Groep bevestigd':'Groep niet volledig bevestigd',confirmed!==group.members.length);
    }
  }
  if(groupPending.size && !commandRefreshTimer) commandRefreshTimer=setTimeout(()=>{commandRefreshTimer=0;refresh();},900);
}
let inlineSelectId=0;
let isAdmin=false, latestSystemInfo=null, latestUpdateStatus=null;
let shuttersConfigLoaded=false, shuttersLoading=false, shuttersData=null;
let cameraStarted=false,cameraLoading=false,cameraLive=false,cameraStreamTimer=0;
const shutterFavoriteKey='hermeshShutterFavoritesV1';
const shutterOrderKey='hermeshShutterOrderV1';
const shutterWidthsKey='hermeshShutterWidthsV1';
const shutterSpeedKey='hermeshShutterSlowV1';
// Alleen de stylingkeuzelijsten blijven als zwevende menu's werken.
function placeMenuPanel(anchor, panel, preferredWidth, heightLimit) {
  const r=anchor.getBoundingClientRect();
  const margin=10, gap=5, topLimit=Math.max(margin,document.querySelector('body > header')?.getBoundingClientRect().bottom || 0)+gap;
  const bottomLimit=window.innerHeight-margin;
  const width=Math.min(preferredWidth,Math.max(1,window.innerWidth-2*margin));
  const left=Math.max(margin,Math.min(r.left,window.innerWidth-margin-width));
  panel.style.width=width+'px';
  panel.style.left=left+'px';

  const wanted=Math.min(panel.scrollHeight,heightLimit);
  const below=Math.max(0,bottomLimit-r.bottom-gap);
  const above=Math.max(0,r.top-gap-topLimit);
  const up=below<wanted && above>below;
  const room=up?above:below;
  const height=Math.min(wanted,room);
  panel.style.maxHeight=Math.max(1,height)+'px';
  panel.style.top=(up?r.top-gap-height:r.bottom+gap)+'px';
  panel.dataset.positioned='1';
}
let menuPositionFrame=0;
function positionOpenMenus() {
  menuPositionFrame=0;
  for(const box of document.querySelectorAll('.inline-select.is-open')) {
    const anchor=box.querySelector('.inline-select-trigger');
    placeMenuPanel(anchor,box.querySelector('.inline-select-options'),Math.max(170,anchor.getBoundingClientRect().width),250);
  }
}
function scheduleMenuPositions() {
  if(!menuPositionFrame) menuPositionFrame=requestAnimationFrame(positionOpenMenus);
}
window.addEventListener('resize',scheduleMenuPositions);
window.addEventListener('scroll',scheduleMenuPositions,true);
function closeInlineSelects(except=null) {
  for(const box of document.querySelectorAll('.inline-select.is-open')) {
    if(box===except) continue;
    box.classList.remove('is-open');
    box.querySelector('.inline-select-trigger').setAttribute('aria-expanded','false');
    box.querySelector('.inline-select-options').hidden=true;
  }
}
function syncInlineSelect(select) {
  if(select.multiple || select.size>1) return;
  let box=select._inlineSelect;
  if(!box || !box.isConnected) {
    box=document.createElement('span'); box.className='inline-select';
    const id='inline-select-'+(++inlineSelectId);
    box.innerHTML=`<button type="button" class="inline-select-trigger" aria-expanded="false" aria-controls="${id}"><span class="inline-select-value"></span><span class="inline-select-chevron" aria-hidden="true">⌄</span></button><span class="inline-select-options" id="${id}" hidden></span>`;
    select.classList.add('inline-native-select'); select.tabIndex=-1; select.setAttribute('aria-hidden','true');
    select.insertAdjacentElement('afterend',box); select._inlineSelect=box;
  }
  const trigger=box.querySelector('.inline-select-trigger'), options=box.querySelector('.inline-select-options');
  const label=select.getAttribute('aria-label') || Array.from(select.labels||[])[0] &&
    Array.from(select.labels[0].childNodes).filter(n=>n.nodeType===3).map(n=>n.textContent).join('').trim() || 'Keuze';
  const signature=JSON.stringify(Array.from(select.options,o=>[o.text,o.disabled]));
  if(options._signature!==signature) {
    options.replaceChildren(); options._signature=signature;
    Array.from(select.options,(o,i)=>{
      const b=document.createElement('button'); b.type='button'; b.className='inline-select-option';
      b.dataset.optionIndex=String(i); b.textContent=o.text; options.append(b);
    });
  }
  const selected=select.selectedOptions[0];
  const value=selected?.text || 'Kies een optie';
  const valueEl=trigger.querySelector('.inline-select-value');
  if(valueEl.textContent!==value) valueEl.textContent=value;
  trigger.setAttribute('aria-label',label+': '+value); trigger.disabled=select.disabled;
  for(const b of options.children) {
    const o=select.options[Number(b.dataset.optionIndex)];
    b.disabled=select.disabled || o.disabled;
    b.setAttribute('aria-pressed',String(o.selected));
  }
  if(select.disabled && box.classList.contains('is-open')) closeInlineSelects();
}
function syncInlineSelects() { for(const select of document.querySelectorAll('select')) syncInlineSelect(select); }
document.addEventListener('click',e=>{
  const box=e.target.closest('.inline-select');
  if(!box) { closeInlineSelects(); return; }
  const select=box.previousElementSibling;
  if(!select || select.tagName!=='SELECT') return;
  const option=e.target.closest('.inline-select-option');
  if(option) {
    e.preventDefault(); if(option.disabled) return;
    const changed=select.selectedIndex!==Number(option.dataset.optionIndex);
    select.selectedIndex=Number(option.dataset.optionIndex); syncInlineSelect(select);
    closeInlineSelects(); box.querySelector('.inline-select-trigger').focus();
    if(changed) {
      select.dispatchEvent(new Event('input',{bubbles:true}));
      select.dispatchEvent(new Event('change',{bubbles:true}));
    }
  } else if(e.target.closest('.inline-select-trigger')) {
    e.preventDefault(); syncInlineSelect(select);
    const open=!box.classList.contains('is-open'); closeInlineSelects(box);
    box.classList.toggle('is-open',open);
    box.querySelector('.inline-select-trigger').setAttribute('aria-expanded',String(open));
    box.querySelector('.inline-select-options').hidden=!open;
    if(open) positionOpenMenus();
    else delete box.querySelector('.inline-select-options').dataset.positioned;
  }
});
document.addEventListener('keydown',e=>{
  if(e.key==='Escape') {
    const box=e.target.closest('.inline-select.is-open');
    if(box) { e.preventDefault(); closeInlineSelects(); box.querySelector('.inline-select-trigger').focus(); }
  }
});
document.addEventListener('focusin',e=>{
  if(!e.target.closest('.inline-select.is-open')) closeInlineSelects();
});
document.addEventListener('invalid',e=>{
  if(e.target.matches('select.inline-native-select')) {
    e.preventDefault(); const box=e.target._inlineSelect;
    closeInlineSelects(box); box.classList.add('is-open');
    box.querySelector('.inline-select-trigger').setAttribute('aria-expanded','true');
    box.querySelector('.inline-select-options').hidden=false; positionOpenMenus(); box.querySelector('.inline-select-trigger').focus({preventScroll:true});
  }
},true);
new MutationObserver(records=>{
  if(records.some(r=>r.target.nodeType===1 && r.target.closest('select') ||
    Array.from(r.addedNodes).some(n=>n.nodeType===1 && (n.matches('select') || n.querySelector('select'))))) syncInlineSelects();
}).observe(document.documentElement,{subtree:true,childList:true,attributes:true,attributeFilter:['disabled','selected']});
syncInlineSelects();
const favoriteId=(node,slot)=>'io-'+node+'-'+slot;
const shutterFavoriteId=url=>'shutter-'+encodeURIComponent(url);
const isIoFavorite=id=>/^io-\d+-[0-7]$/.test(id);
const isGroupFavorite=id=>/^group-\d+$/.test(id);
const isShutterFavorite=id=>typeof id==='string' && id.startsWith('shutter-') && id.length>8;
const isDashboardCard=id=>id==='favorites' || /^(climate-\d+|thermostat-[1-4])$/.test(id);
const ioIsFavorite=(node,slot)=>favoriteOrder.includes(favoriteId(node,slot));
function readPreference(key) {
  try { return JSON.parse(localStorage.getItem(key)); } catch(_) { return null; }
}
function writePreference(key,value) {
  try { localStorage.setItem(key,JSON.stringify(value)); return true; } catch(_) { return false; }
}
function clearInstallationPreferences() {
  try {
    for(const key of [appearanceKey,backgroundImageKey,dashboardKey,navOrderKey,installationKey,dailySeenKey,shutterFavoriteKey,shutterOrderKey,shutterWidthsKey,shutterSpeedKey,
      'hermeshMobileCardWidthsV1','hermeshClimateHours','hermeshThermostatHours']) localStorage.removeItem(key);
  } catch(_) {}
}
try {
  const saved=Number(localStorage.getItem('hermeshClimateHours'));
  if([1,4,12,24].includes(saved)) historyHours=saved;
} catch(_) {}
function setAppearance(s) {
  const d=document.documentElement.dataset;
  d.theme=s.theme; d.accent=s.accent; d.density=s.density; d.corners=s.corners; d.cardStyle=s.cardStyle;
  d.background=s.background||'solid';
  const transparency=Math.max(0,Math.min(90,Number(s.transparency)||0));
  const buttonTransparency=Math.max(0,Math.min(80,Number(s.buttonTransparency)||0));
  document.documentElement.style.setProperty('--hm-card-opacity',(100-transparency)+'%');
  document.documentElement.style.setProperty('--hm-button-opacity',(100-buttonTransparency)+'%');
  document.documentElement.style.setProperty('--hm-dashboard-columns',String([2,3,4].includes(Number(s.dashboardColumns))?Number(s.dashboardColumns):2));
  d.favoriteColumns=String([2,3,4].includes(Number(s.favoriteColumns))?Number(s.favoriteColumns):2);
  document.documentElement.style.setProperty('--hm-favorite-columns',d.favoriteColumns);
  document.documentElement.style.setProperty('--hm-background-image',s.background==='photo'?(localStorage.getItem(backgroundImageKey)||'none'):'none');
  $('transparency-value').textContent=transparency+'%';
  $('button-transparency-value').textContent=buttonTransparency+'%';
  $('setting-transparency').setAttribute('aria-valuetext',transparency+' procent');
  $('setting-button-transparency').setAttribute('aria-valuetext',buttonTransparency+' procent');
  $('setting-photo-remove').disabled=!localStorage.getItem(backgroundImageKey);
}
function appearanceValues() {
  return {theme:$('setting-theme').value,accent:$('setting-accent').value,density:$('setting-density').value,
    corners:$('setting-corners').value,cardStyle:$('setting-cards').value,
    background:$('setting-background').value,transparency:Number($('setting-transparency').value),
    buttonTransparency:Number($('setting-button-transparency').value),
    showShutters:$('setting-show-shutters').checked,showCamera:$('setting-show-camera').checked,
    dashboardColumns:Number(deviceAppearance?.dashboardColumns ?? settings.dashboardColumns ?? 2),
    favoriteColumns:Number(deviceAppearance?.favoriteColumns ?? settings.favoriteColumns ?? 2)};
}
function displayPreferences(values) {
  return {
    ...Object.fromEntries(Object.keys(appearanceDefaults).map(key=>[key,values[key]??appearanceDefaults[key]])),
    tempUnit:values.tempUnit==='F'?'F':'C'
  };
}
function applyDisplaySettings() {
  settings={...gatewaySettings,...displayPreferences(deviceAppearance || gatewaySettings)};
  $('gateway-home').textContent=settings.gatewayName;
  setAppearance(settings);
  updateNavVisibility();
  syncInlineSelects();
  renderDashboard(lastNodes);
  if(thermostatData) renderThermostatList();
  if(historyData) drawHistory();
}
function syncAppearanceFields(values) {
  $('setting-theme').value=values.theme;
  $('setting-unit').value=values.tempUnit;
  $('setting-accent').value=values.accent;
  $('setting-density').value=values.density;
  $('setting-corners').value=values.corners;
  $('setting-cards').value=values.cardStyle;
  $('setting-background').value=values.background;
  $('setting-transparency').value=values.transparency;
  $('setting-button-transparency').value=values.buttonTransparency??0;
  $('setting-show-shutters').checked=values.showShutters!==false;
  $('setting-show-camera').checked=values.showCamera!==false;
}
function applyGatewaySettings(s,syncName=false) {
  if(s.installationId) {
    const previous=readPreference(installationKey);
    if(previous && previous!==s.installationId) {
      clearInstallationPreferences();
      writePreference(installationKey,s.installationId);
      location.reload();
      return;
    }
    writePreference(installationKey,s.installationId);
  }
  gatewaySettings={...gatewaySettings,...s};
  $('install-reset-panel').hidden=!isAdmin || !gatewaySettings.installationId;
  if(syncName) $('setting-name').value=gatewaySettings.gatewayName;
  if(!deviceAppearance) {
    deviceAppearance=displayPreferences(gatewaySettings);
    writePreference(appearanceKey,deviceAppearance);
    syncAppearanceFields(deviceAppearance);
  }
  applyDisplaySettings();
}
function saveDeviceAppearance() {
  deviceAppearance={...appearanceValues(),tempUnit:$('setting-unit').value};
  const saved=writePreference(appearanceKey,deviceAppearance);
  applyDisplaySettings();
  $('appearance-save-status').textContent=saved?'Opgeslagen op dit toestel.':'Dit toestel kan het uiterlijk niet opslaan.';
}
function saveBackgroundImage(dataUrl) {
  if(!/^data:image\/jpeg;base64,[A-Za-z0-9+/=]+$/.test(dataUrl) || dataUrl.length>1800000) {
    $('photo-status').textContent='Foto kon niet worden verwerkt.'; return;
  }
  try {
    localStorage.setItem(backgroundImageKey,`url("${dataUrl}")`);
    $('setting-background').value='photo';
    saveDeviceAppearance();
    $('photo-status').textContent='Foto opgeslagen op dit toestel.';
  } catch(_) { $('photo-status').textContent='Te weinig opslagruimte voor deze foto.'; }
}
window.hermeshSetBackgroundImage=saveBackgroundImage;
async function resizeBackgroundImage(file) {
  if(!file || !file.type.startsWith('image/')) return;
  const image=new Image(),url=URL.createObjectURL(file);
  try {
    await new Promise((resolve,reject)=>{image.onload=resolve;image.onerror=reject;image.src=url;});
    const scale=Math.min(1,1600/Math.max(image.naturalWidth,image.naturalHeight));
    const canvas=document.createElement('canvas');
    canvas.width=Math.max(1,Math.round(image.naturalWidth*scale));
    canvas.height=Math.max(1,Math.round(image.naturalHeight*scale));
    canvas.getContext('2d').drawImage(image,0,0,canvas.width,canvas.height);
    saveBackgroundImage(canvas.toDataURL('image/jpeg',0.75));
  } catch(_) { $('photo-status').textContent='Foto openen mislukt.'; }
  finally { URL.revokeObjectURL(url); }
}
$('setting-photo-choose').addEventListener('click',event=>{
  if(androidAppVersion && Number(androidAppVersion.split('.').pop())>=24) return;
  event.preventDefault();
  if(androidAppVersion) $('photo-status').textContent='Werk de Hermesh-app bij via Systeem en logs → Updates om je galerij te openen.';
  else $('setting-photo-file').click();
});
$('setting-photo-file').addEventListener('change',event=>{resizeBackgroundImage(event.target.files[0]);event.target.value='';});
$('setting-photo-remove').addEventListener('click',()=>{
  localStorage.removeItem(backgroundImageKey);
  $('setting-background').value='solid'; saveDeviceAppearance();
  $('photo-status').textContent='Foto verwijderd.';
});
async function loadSettings() {
  try { applyGatewaySettings(await request('/api/settings'), !$('gateway-settings').dataset.dirty); }
  catch(error) { notice('Instellingen konden niet worden geladen.',true); }
}
function setNodesFresh(fresh) {
  nodesFresh = fresh;
  $('data-status').hidden = fresh;
  for (const id of ['node-list','pending']) $(id).inert = !fresh;
  for(const el of document.querySelectorAll('.dashboard-io')) el.inert=!fresh;
}

async function request(path, values, timeoutMs=18000) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeoutMs);
  try {
    const options = {cache:'no-store', signal:controller.signal};
    if (values) {
      options.method = 'POST';
      options.headers = {'Content-Type':'application/x-www-form-urlencoded','X-Hermesh-Request':'1'};
      options.body = new URLSearchParams(values);
    }
    const response = await fetch(path, options);
    if (response.status === 401 && path === '/api/status') {
      location.replace('/login');
      throw new Error('Aanmelding verlopen');
    }
    if (!response.ok) {
      let detail='';
    if(path.startsWith('/api/automation') || path.startsWith('/api/thermostat') || path.startsWith('/api/install/reset/') || path.startsWith('/api/update/') || path.startsWith('/api/connexoon/') || path.startsWith('/api/camera/')) {
        try { detail=(await response.json()).error || ''; } catch(_) {}
      }
      throw new Error(detail || 'HTTP ' + response.status);
    }
    return await response.json();
  } finally { clearTimeout(timer); }
}
let accessRetryTimer=0,accessRetryDelay=3000;
async function loadBrowserAccess() {
  try {
    const data=await request('/api/access');
    clearTimeout(accessRetryTimer);accessRetryTimer=0;accessRetryDelay=3000;
    isAdmin=true;
    $('manage-access-note').hidden=true;
    $('shutters-config-panel').hidden=false;
    $('camera-settings-open').hidden=false;
    if(location.hash==='#shutters') loadShuttersConfig();
    $('access-panel').hidden=false;
    $('advanced-recovery').hidden=false;
    $('remote-update-panel').hidden=false;
    $('updates-access-note').hidden=true;
    $('install-reset-panel').hidden=!gatewaySettings.installationId;
    $('access-list').replaceChildren();
    $('access-count').textContent=String(data.devices.length);
    for(const device of data.devices) {
      const row=document.createElement('div'); row.className='item';
      const label=document.createElement('span'); label.textContent=device.name+(device.id===0?' · hoofdbeheerder':''); row.append(label);
      if(device.id!==0) {
        const button=document.createElement('button'); button.type='button';button.textContent='Intrekken';
        button.addEventListener('click',async()=>{
          if(!confirm('Toegang voor '+device.name+' intrekken?'))return;
          try {await request('/api/access/revoke',{id:device.id});await loadBrowserAccess();}
          catch(_) {notice('Toegang intrekken mislukt.',true);}
        }); row.append(button);
      }
      $('access-list').append(row);
    }
  } catch(error) {
    if(error.message==='HTTP 401' || error.message==='HTTP 403') {
      clearTimeout(accessRetryTimer);accessRetryTimer=0;accessRetryDelay=3000;
      isAdmin=false; $('shutters-config-panel').hidden=true; $('camera-settings-open').hidden=true;
      $('access-panel').hidden=true; $('advanced-recovery').hidden=true; $('remote-update-panel').hidden=true;
      $('updates-access-note').textContent='Dit toestel heeft geen beheerderstoegang. Meld je aan als hoofdbeheerder.';
      $('updates-access-note').hidden=false;$('install-reset-panel').hidden=true;
      $('manage-access-note').textContent='Dit toestel heeft momenteel geen hoofdbeheerderstoegang. Controleer de aanmelding.';
      $('manage-access-note').hidden=false;
      return;
    }
    if(!isAdmin) {
      $('updates-access-note').textContent='Beheertoegang controleren…';
      $('updates-access-note').hidden=false;
      $('manage-access-note').textContent='Beheertoegang controleren…';
      $('manage-access-note').hidden=false;
    }
    if(!accessRetryTimer) {
      accessRetryTimer=setTimeout(()=>{accessRetryTimer=0;loadBrowserAccess();},accessRetryDelay);
      accessRetryDelay=Math.min(accessRetryDelay*2,30000);
    }
  }
}
let activeInviteCode=null, inviteStatusBusy=false, inviteExpiresAt=0;
function closeAccessInvite(message) {
  activeInviteCode=null;
  inviteExpiresAt=0;
  $('access-invite').hidden=true;
  $('access-qr').replaceChildren();
  $('access-invite-link').value='';
  if(message) notice(message);
}
async function checkAccessInvite() {
  const code=activeInviteCode;
  if(!code || inviteStatusBusy || document.hidden || location.hash!=='#manage') return;
  if(Date.now()>=inviteExpiresAt) { closeAccessInvite('Uitnodiging verlopen.'); return; }
  inviteStatusBusy=true;
  try {
    const state=await request('/api/access/invite/status',{code},5000);
    if(activeInviteCode===code && state.pending===false) {
      closeAccessInvite('Uitnodiging gebruikt of verlopen.');
      await loadBrowserAccess();
    }
  } catch(_) { /* Controleer opnieuw zodra de gateway reageert. */ }
  finally { inviteStatusBusy=false; }
}
$('access-create').addEventListener('click',async()=>{
  const name=$('access-name').value.trim(); if(!name)return;
  try {
    await loadQrLibrary();
    const result=await request('/api/access/invite',{name});
    const link=location.origin+'/join#invite='+encodeURIComponent(result.code);
    const qr=qrcode(0,'M');
    qr.addData('hermesh://invite?code='+encodeURIComponent(result.code)+'&gateway='+encodeURIComponent(location.origin),'Byte');
    qr.make();
    $('access-qr').innerHTML=qr.createSvgTag(5,4);
    $('access-invite-link').value=link;
    $('access-token').textContent='Eenmalige uitnodiging voor '+name+' · geldig gedurende 15 minuten';
    $('access-invite').hidden=false;
    activeInviteCode=result.code;
    inviteExpiresAt=Date.now()+Number(result.expiresIn||900)*1000;
    $('access-name').value=''; await loadBrowserAccess();
  } catch(_) {notice('Uitnodiging aanmaken mislukt.',true);}
});
setInterval(checkAccessInvite,3000);
window.addEventListener('hashchange',checkAccessInvite);
document.addEventListener('visibilitychange',checkAccessInvite);
let qrLibraryLoad;
function loadQrLibrary() {
  if(typeof qrcode==='function') return Promise.resolve();
  if(!qrLibraryLoad) qrLibraryLoad=new Promise((resolve,reject)=>{
    const script=document.createElement('script');
    script.src='/qrcode.js?v=2.0.4';
    script.onload=()=>typeof qrcode==='function'?resolve():reject(new Error('QR-codebibliotheek ontbreekt'));
    script.onerror=()=>reject(new Error('QR-codebibliotheek kon niet worden geladen'));
    document.head.append(script);
  }).catch(error=>{qrLibraryLoad=null;throw error;});
  return qrLibraryLoad;
}
let copyToastTimer=0;
function showCopyToast(message) {
  const toast=$('copy-toast');
  clearTimeout(copyToastTimer);
  toast.textContent=message;toast.hidden=false;
  copyToastTimer=setTimeout(()=>{toast.hidden=true;},2600);
}
async function copyLink(value,message) {
  let copied=false;
  try {await navigator.clipboard.writeText(value);copied=true;}
  catch(_) {
    const field=document.createElement('textarea');
    field.value=value;field.style.position='fixed';field.style.opacity='0';
    document.body.append(field);field.select();
    try {copied=document.execCommand('copy');} catch(_) {}
    field.remove();
  }
  if(copied) showCopyToast(message);
  else notice('Link kopiëren is niet gelukt.',true);
}
$('access-copy-link').addEventListener('click',()=>copyLink($('access-invite-link').value,'Uitnodigingslink gekopieerd'));
$('app-download-copy').addEventListener('click',()=>copyLink(APP_DOWNLOAD_URL,'Downloadlink gekopieerd'));
const appQrDialog=$('app-download-qr-dialog');
$('app-download-qr-toggle').addEventListener('click',async()=>{
  try {
    await loadQrLibrary();
    const qr=qrcode(0,'M');qr.addData(APP_DOWNLOAD_URL,'Byte');qr.make();
    $('app-download-qr').innerHTML=qr.createSvgTag(5,4);
    appQrDialog.showModal();
  } catch(_) {notice('QR-code maken mislukt.',true);}
});
appQrDialog.addEventListener('click',()=>appQrDialog.close());
appQrDialog.addEventListener('close',()=>$('app-download-qr-toggle').focus());
const appUpdateDownload=$('app-update-download');
if(androidAppVersion) {
  if(Number(androidAppVersion.split('.').pop())>=22) appUpdateDownload.href='hermesh://download-app';
  else appUpdateDownload.addEventListener('click',event=>{
    event.preventDefault();copyLink(APP_DOWNLOAD_URL,'Downloadlink gekopieerd · open hem in je browser');
  });
}
let checkingAppUpdate=false;
function versionParts(value) {return String(value||'').split('.').map(part=>Number(part)||0);}
function newerVersion(candidate,current) {
  const a=versionParts(candidate),b=versionParts(current);
  for(let i=0;i<Math.max(a.length,b.length);i++) {
    if((a[i]||0)!==(b[i]||0)) return (a[i]||0)>(b[i]||0);
  }
  return false;
}
async function checkAppUpdate() {
  if(checkingAppUpdate) return;
  checkingAppUpdate=true;
  const button=$('app-update-check'),status=$('app-update-status'),banner=$('app-update-banner');
  button.disabled=true;status.textContent='Appversie controleren…';
  try {
    const response=await fetch(APP_UPDATE_URL,{cache:'no-store'});
    if(!response.ok) throw new Error('HTTP '+response.status);
    const info=await response.json();
    if(!/^\d+\.\d+\.\d+$/.test(info.versionName)) throw new Error('Ongeldige versiegegevens');
    if(androidAppVersion && newerVersion(info.versionName,androidAppVersion)) {
      status.textContent=`Versie ${info.versionName} beschikbaar · geïnstalleerd: ${androidAppVersion}`;
      banner.textContent=`Hermesh-app ${info.versionName} beschikbaar →`;
      banner.hidden=false;
      appUpdateDownload.hidden=false;
    } else {
      banner.hidden=true;
      appUpdateDownload.hidden=true;
      status.textContent=androidAppVersion?`Je gebruikt de nieuwste appversie (${androidAppVersion}).`:`Nieuwste APK: ${info.versionName}`;
    }
  } catch(_) {
    if(androidAppVersion && newerVersion(APP_FIRST_UPDATE_VERSION,androidAppVersion)) {
      banner.textContent=`Hermesh-app ${APP_FIRST_UPDATE_VERSION} beschikbaar →`;
      banner.hidden=false;
      appUpdateDownload.hidden=false;
      status.textContent=`Versie ${APP_FIRST_UPDATE_VERSION} beschikbaar. Download de APK om de automatische versiecontrole te activeren.`;
    } else {appUpdateDownload.hidden=true;status.textContent='Appversie controleren lukt nu niet. Probeer het later opnieuw.';}
  }
  finally {button.disabled=false;checkingAppUpdate=false;}
}
$('app-update-check').addEventListener('click',checkAppUpdate);
if(androidAppVersion) setTimeout(checkAppUpdate,2000);
const logoutDialog=document.createElement('dialog');
logoutDialog.className='card-options-dialog';document.body.append(logoutDialog);
let logoutTimer=0,logoutUnlock=0,logoutSending=false;
logoutDialog.addEventListener('close',()=>{clearInterval(logoutTimer);logoutSending=false;});
$('logout').addEventListener('click',()=>{
  if(logoutDialog.open) return;
  logoutDialog.innerHTML=`<h2>Afmelden?</h2><p>Je kunt daarna opnieuw aanmelden met de toegangscode voor dit toestel.</p>
    <div class="card-options-actions"><button type="button" data-logout-cancel>Annuleren</button>
    <button type="button" data-logout-confirm disabled>Afmelden (5)</button></div><small data-logout-status role="status"></small>`;
  logoutDialog.showModal();
  logoutUnlock=performance.now()+5000;
  const countdown=()=>{
    const left=Math.max(0,Math.ceil((logoutUnlock-performance.now())/1000));
    const confirm=logoutDialog.querySelector('[data-logout-confirm]');
    if(!confirm) return;
    confirm.textContent=left?`Afmelden (${left})`:'Afmelden';
    confirm.disabled=left>0 || logoutSending;
    if(!left) clearInterval(logoutTimer);
  };
  logoutTimer=setInterval(countdown,150);countdown();
});
logoutDialog.addEventListener('click',async event=>{
  if(event.target===logoutDialog || event.target.closest('[data-logout-cancel]')) {if(!logoutSending) logoutDialog.close();return;}
  const button=event.target.closest('[data-logout-confirm]');
  if(!button || button.disabled || logoutSending || performance.now()<logoutUnlock) return;
  logoutSending=true;button.disabled=true;
  try {await request('/api/logout',{});location.replace('/login');}
  catch(error) {logoutSending=false;button.disabled=false;logoutDialog.querySelector('[data-logout-status]').textContent='Afmelden mislukt · '+error.message;}
});
function setOtaStatus(message,kind='') {
  const status=$('ota-status');
  status.textContent=message;
  if(kind) status.dataset.kind=kind; else delete status.dataset.kind;
}
$('ota-upload').addEventListener('click',()=>{
  const file=$('ota-file').files?.[0];
  if(!isAdmin) { setOtaStatus('Beheerderstoegang vereist.','error'); return; }
  if(!file) { setOtaStatus('Selecteer eerst het ESP32-firmwarebestand (.bin).','error'); return; }
  if(!file.name.toLowerCase().endsWith('.bin')) { setOtaStatus('Kies een .bin-firmwarebestand.','error'); return; }
  const slotBytes=Number(latestSystemInfo?.app?.targetBytes)||0;
  if(slotBytes && file.size>slotBytes) {
    setOtaStatus(`Bestand is ${formatBytes(file.size)}; OTA-slot is ${formatBytes(slotBytes)}.`, 'error'); return;
  }
  const button=$('ota-upload'), progress=$('ota-progress');
  button.disabled=true; progress.hidden=false; progress.value=0;
  setOtaStatus('Firmware uploaden…');
  const body=new FormData(); body.append('firmware',file,file.name);
  const xhr=new XMLHttpRequest(); xhr.open('POST','/api/ota'); xhr.timeout=300000;
  xhr.setRequestHeader('X-Hermesh-Request','1');
  xhr.upload.onprogress=e=>{
    if(!e.lengthComputable)return;
    progress.value=Math.round(e.loaded/e.total*100);
    setOtaStatus(`Uploaden… ${progress.value}% (${formatBytes(e.loaded)} / ${formatBytes(e.total)})`);
  };
  xhr.onload=()=>{
    button.disabled=false;
    if(xhr.status>=200&&xhr.status<300) {
      progress.value=100;
      setOtaStatus('Firmware gecontroleerd. De gateway start opnieuw op; vernieuw deze pagina na ongeveer 10 seconden.','success');
    } else {
      progress.hidden=true;
      setOtaStatus(xhr.responseText||`Firmware-upload mislukt (HTTP ${xhr.status}).`,'error');
    }
  };
  xhr.onerror=()=>{button.disabled=false;progress.hidden=true;setOtaStatus('Verbinding weggevallen tijdens upload. Controleer of de gateway nog bereikbaar is.','error');};
  xhr.ontimeout=()=>{button.disabled=false;progress.hidden=true;setOtaStatus('Upload duurde te lang. Controleer de gateway en probeer opnieuw.','error');};
  xhr.send(body);
});
function notice(message, error=false) {
  const box = $('notice');
  box.textContent = message;
  box.className = error ? 'error' : 'success';
  box.hidden = false;
  clearTimeout(noticeTimer);
  noticeTimer = setTimeout(() => { box.hidden = true; }, 6000);
}
const pairSearchButton=$('pair-search'), pairCancelButton=$('pair-cancel'), pairSearchStatus=$('pair-search-status');
const pairSearchLabel=pairSearchButton.textContent, pairSearchHint=pairSearchStatus.textContent;
let pendingCount=0;
function renderPendingPanel() {
  $('pending-panel').hidden=!(pairSearch.starting || pairSearch.active || pendingCount>0);
}
function renderPairSearchState() {
  renderPendingPanel();
  pairCancelButton.hidden=!pairSearch.active;
  pairCancelButton.disabled=pairSearch.canceling;
  clearTimeout(pairSearch.timer);
  const ms=pairSearch.endAt-Date.now();
  const seconds=Math.max(0,Math.ceil(ms/1000));
  pairSearchButton.disabled=pairSearch.starting || !!pairSearch.endAt;
  const hint=pairSearch.starting || seconds
    ? 'Houd de koppelknop op de node 8 seconden ingedrukt.' : pairSearchHint;
  if(pairSearchStatus.textContent!==hint) pairSearchStatus.textContent=hint;
  if(pairSearch.starting) {
    pairSearchButton.textContent='Starten… 60 s';
  } else if(seconds) {
    pairSearchButton.textContent=`Zoeken… ${seconds} s`;
    // Bereken elke overgang vanaf de eindtijd, ook na een pauze van de app.
    pairSearch.timer=setTimeout(renderPairSearchState,ms-(seconds-1)*1000);
  } else if(pairSearch.endAt) {
    pairSearchButton.textContent='Klaar · 0 s';
    pairSearch.timer=setTimeout(()=>{
      pairSearch.endAt=0;
      renderPairSearchState();
    },1000);
    if(pairSearch.active) refresh();
  } else {
    pairSearchButton.textContent=pairSearchLabel;
  }
}
function syncPairSearch(status,requestedAt) {
  if(status.pairSearchActive) {
    const remaining=Math.min(60,Number(status.pairSearchRemainingSeconds)||0);
    const endAt=Date.now()+remaining*1000;
    // De gateway rondt omhoog. Verleng alleen bij een nieuwe zoekactie op een ander toestel.
    const newSearch=requestedAt+(remaining-1)*1000>pairSearch.endAt;
    if(!pairSearch.active || endAt<pairSearch.endAt || newSearch) {
      pairSearch.active=true;
      pairSearch.endAt=endAt;
      renderPairSearchState();
    }
  } else if(pairSearch.active) {
    pairSearch.active=false;
    if(pairSearch.endAt>Date.now()) {
      pairSearch.endAt=Date.now();
      renderPairSearchState();
    }
    gatewayFeedback(status.pairSearchFound?'Node gevonden':'Geen node gevonden');
  } else if(!pairSearch.endAt) {
    pairSearchButton.disabled=false;
  }
}
function gatewayFeedback(message,error=false) {
  const box=$('gateway-feedback');
  box.textContent=message;
  box.dataset.kind=error?'error':'success';
  clearTimeout(gatewayFeedbackTimer);
  gatewayFeedbackTimer=setTimeout(()=>{
    box.textContent='';
    delete box.dataset.kind;
  },6000);
}
function updatePulseWindow(node,index,start) {
  const key=node+':'+index, previous=pulseWindows.get(key);
  if(previous) clearTimeout(previous);
  pulseWindows.delete(key);
  if(start) {
    const n=lastNodes.find(item=>Number(item.nodeId)===Number(node));
    const duration=Math.max(100,Math.min(60000,Number(n?.pulseMs?.[index])||1000));
    const timer=setTimeout(()=>{
      pulseWindows.delete(key);
      renderDashboard(lastNodes); renderNodes(lastNodes);
      refresh();
      setTimeout(()=>refresh(),1500);
    },duration);
    pulseWindows.set(key,timer);
  }
  renderDashboard(lastNodes); renderNodes(lastNodes);
}
async function loadCamera() {
  if(location.hash!=='#camera' || cameraLoading || document.hidden) return;
  cameraLoading=true;
  try {
    const state=await request('/api/camera/view',{},6000);
    $('camera-name').textContent=state.name||'Camera';
    $('camera-connection').textContent=!state.configured?'Nog geen camera gekoppeld':
      state.type==='mjpeg'?(cameraLive?'Livebeeld':'Videostream verbinden…'):
      state.error?state.error:state.loading?'Camerabeeld ophalen…':state.ready?'Camera bereikbaar':'Wachten op camerabeeld…';
    if(state.type==='mjpeg' && state.configured) {
      if(!cameraLive && state.streamKey) {
        cameraLive=true;
        cameraImage.hidden=false;$('camera-placeholder').hidden=true;
        cameraImage.src='/api/camera/live?key='+encodeURIComponent(state.streamKey);
        cameraStreamTimer=setTimeout(()=>{stopCameraStream();loadCamera();},55000);
      }
    } else {
      stopCameraStream();
      if(state.ready) cameraImage.src='/api/camera/snapshot?ts='+Date.now();
      else if(!state.configured) {cameraImage.hidden=true;$('camera-placeholder').hidden=false;}
    }
  } catch(error) {$('camera-connection').textContent='Camera tijdelijk niet bereikbaar';}
  finally {cameraLoading=false;}
}
const cameraImage=$('camera-image');
function stopCameraStream() {
  if(!cameraLive) return;
  cameraLive=false;clearTimeout(cameraStreamTimer);cameraStreamTimer=0;
  cameraImage.removeAttribute('src');cameraImage.hidden=true;$('camera-placeholder').hidden=false;
}
cameraImage.addEventListener('load',()=>{cameraImage.hidden=false;$('camera-placeholder').hidden=true;});
cameraImage.addEventListener('error',()=>{
  if(cameraLive) {
    stopCameraStream();
    $('camera-connection').textContent='Videostream onderbroken; opnieuw verbinden…';
    setTimeout(()=>{if(location.hash==='#camera' && !document.hidden)loadCamera();},1800);
  } else {cameraImage.hidden=true;$('camera-placeholder').hidden=false;}
});
async function loadCameraConfig() {
  const state=await request('/api/camera/config',undefined,7000);
  $('camera-config-name').value=state.name||'';
  $('camera-config-type').value=['jpeg','mjpeg'].includes(state.type)?state.type:'reolink';
  $('camera-config-ip').value=state.ip||'';
  $('camera-config-url').value=state.url||'';
  $('camera-config-user').value=state.user||'';
  $('camera-config-password').value='';
  $('camera-config-remove').hidden=!state.configured;
  updateCameraFields();
}
function updateCameraFields() {
  const type=$('camera-config-type').value,generic=type!=='reolink';
  $('camera-config-ip').closest('label').hidden=generic;
  $('camera-config-url').closest('label').hidden=!generic;
  $('camera-config-ip').required=!generic;
  $('camera-config-url').required=generic;
  $('camera-config-ip').disabled=generic;
  $('camera-config-url').disabled=!generic;
  $('camera-config-user').required=!generic;
  $('camera-config-password').placeholder=generic?'Optioneel; leeg laat bestaand behouden':'Leeg laten om te behouden';
  $('camera-config-help').textContent=type==='mjpeg'?
    'Gebruik een lokale HTTP-MJPEG-videostream, bijvoorbeeld http://192.168.1.50:8080/video. Het beeld loopt door zolang deze pagina open is.':generic?
    'Gebruik een lokaal HTTP-adres voor één JPEG-beeld tot 160 kB, bijvoorbeeld http://192.168.1.50:8080/shot.jpg.':
    'Reolink: vul de lokale cameragegevens in.';
}
$('camera-config-type').addEventListener('change',()=>{
  $('camera-config-user').value='';
  $('camera-config-password').value='';
  updateCameraFields();
});
$('camera-settings-open').addEventListener('click',async()=>{
  const dialog=$('camera-settings-dialog');
  $('camera-config-status').textContent='';
  try {await loadCameraConfig();dialog.showModal();}
  catch(error) {notice('Camerainstellingen konden niet worden geladen.',true);}
});
$('camera-settings-close').addEventListener('click',()=>$('camera-settings-dialog').close());
$('camera-settings-dialog').addEventListener('click',event=>{
  if(event.target===$('camera-settings-dialog')) event.target.close();
});
$('camera-config-form').addEventListener('submit',async event=>{
  event.preventDefault();
  const status=$('camera-config-status');status.textContent='Opslaan…';
  try {
    await request('/api/camera/config',{
      type:$('camera-config-type').value,name:$('camera-config-name').value.trim(),
      ip:$('camera-config-ip').value.trim(),url:$('camera-config-url').value.trim(),
      user:$('camera-config-user').value.trim(),password:$('camera-config-password').value
    },9000);
    $('camera-config-password').value='';
    status.textContent='Camera opgeslagen';
    stopCameraStream();await loadCameraConfig();loadCamera();
  } catch(error) {status.textContent='Opslaan mislukt · '+error.message;}
});
$('camera-config-remove').addEventListener('click',async()=>{
  if(!confirm('Camera uit Hermesh verwijderen?')) return;
  const status=$('camera-config-status');status.textContent='Verwijderen…';
  try {
    await request('/api/camera/remove',{},9000);
    stopCameraStream();
    await loadCameraConfig();
    $('camera-image').hidden=true;$('camera-placeholder').hidden=false;
    status.textContent='Camera verwijderd';loadCamera();
  } catch(error) {status.textContent='Verwijderen mislukt · '+error.message;}
});
function route() {
  const nodes = location.hash === '#nodes';
  const shuttersPage = location.hash === '#shutters';
  const cameraPage = location.hash === '#camera';
  const settingsPage = location.hash === '#settings';
  const systemPage = location.hash === '#system';
  const managePage = location.hash === '#manage';
  const versionsPage = location.hash === '#versions';
  const updatesPage = location.hash === '#updates';
  const automationPage = location.hash === '#automation';
  const groupsPage = location.hash === '#groups';
  const management = automationPage?'automation':groupsPage?'groups':'';
  const climate=location.hash.match(/^#climate\/(\d{1,10})$/);
  $('home-view').hidden = nodes || shuttersPage || cameraPage || settingsPage || systemPage || managePage || versionsPage || updatesPage || !!management || !!climate;
  $('nodes-view').hidden = !nodes;
  $('shutters-view').hidden = !shuttersPage;
  $('camera-view').hidden = !cameraPage;
  if(!shuttersPage && $('shutters-settings-dialog').open) $('shutters-settings-dialog').close();
  if(!cameraPage && $('camera-settings-dialog').open) $('camera-settings-dialog').close();
  $('settings-view').hidden = !settingsPage;
  $('system-view').hidden = !systemPage;
  $('manage-view').hidden = !managePage;
  $('versions-view').hidden = !versionsPage;
  $('updates-view').hidden = !updatesPage;
  $('climate-view').hidden = !climate;
  $('automation-view').hidden = !management;
  for(const panel of document.querySelectorAll('[data-management-page]')) panel.hidden=panel.dataset.managementPage!==management;
  if(management!==managementPage) {
    if(automationEditing) closeAutoEditor();
    if(thermostatEditing) closeThermostatEditor();
    $('automation-message').textContent=''; managementPage=management;
  }
  if(management) loadAutomation();
  const next=climate?Number(climate[1]):null;
  if(next!==historyNode) {
    historyNode=next; historyData=null; historyRequest++;
    historySelections.temperature=null; historySelections.humidity=null;
    if(next!==null) { updateHistoryRange(); loadClimateHistory(); }
  }
  if(shuttersPage) { loadShutters(); if(isAdmin) loadShuttersConfig(); }
  if(cameraPage && cameraStarted) loadCamera();
  else if(!cameraPage) stopCameraStream();
  if(systemPage) { refresh(); loadDailyReport(); }
  if(versionsPage || updatesPage) refresh();
}
window.addEventListener('hashchange', route);
route();
const dashboardNav=document.querySelector('.dashboard-nav');
let navPress=null,navSuppressUntil=0;
function navItems() { return Array.from(dashboardNav.querySelectorAll('a[data-nav]')); }
function updateNavVisibility() {
  for(const item of navItems()) {
    if(item.dataset.nav==='shutters') item.hidden=settings.showShutters===false;
    if(item.dataset.nav==='camera') item.hidden=settings.showCamera===false;
  }
  dashboardNav.style.setProperty('--nav-count',navItems().filter(item=>!item.hidden).length);
}
function restoreNavOrder() {
  const saved=readPreference(navOrderKey);
  if(Array.isArray(saved)) {
    const items=new Map(navItems().map(item=>[item.dataset.nav,item]));
    const ordered=[...saved.filter(id=>items.has(id)),...items.keys()].filter((id,index,list)=>list.indexOf(id)===index);
    for(const id of ordered) dashboardNav.append(items.get(id));
  }
  updateNavVisibility();
}
function beginNavPress(item,id,x,y) {
  if(navPress || navItems().filter(item=>!item.hidden).length<2) return;
  const press={item,id,x,y,active:false,moving:false,order:navItems().map(a=>a.dataset.nav)};
  navPress=press;
  press.timer=setTimeout(()=>{
    if(navPress!==press) return;
    press.active=true;item.classList.add('press-active');
    if(typeof id==='number') try { dashboardNav.setPointerCapture(id); } catch(_) {}
    if(navigator.vibrate) navigator.vibrate(15);
  },400);
}
function moveNavPress(id,x,y,event) {
  const p=navPress;
  if(!p || p.id!==id) return;
  const distance=Math.hypot(x-p.x,y-p.y);
  if(!p.active) {if(distance>10) finishNavPress(id,true);return;}
  if(event?.cancelable) event.preventDefault();
  if(distance<=8 && !p.moving) return;
  p.moving=true;p.item.classList.add('dragging');
  const before=navItems().filter(item=>item!==p.item&&!item.hidden).find(item=>{
    const rect=item.getBoundingClientRect();
    return x<rect.left+rect.width/2;
  });
  if(p.item.nextElementSibling!==(before||null)) dashboardNav.insertBefore(p.item,before||null);
}
function finishNavPress(id,cancel=false) {
  const p=navPress;
  if(!p || p.id!==id) return;
  clearTimeout(p.timer);navPress=null;
  p.item.classList.remove('press-active','dragging');
  if(!p.active) return;
  navSuppressUntil=performance.now()+700;
  if(cancel && p.moving) {
    const items=new Map(navItems().map(item=>[item.dataset.nav,item]));
    for(const key of p.order) dashboardNav.append(items.get(key));
  } else if(p.moving && p.order.join(',')!==navItems().map(item=>item.dataset.nav).join(',')) {
    const saved=writePreference(navOrderKey,navItems().map(item=>item.dataset.nav));
    gatewayFeedback(saved?'Knoppenvolgorde opgeslagen op dit toestel':'Knoppenvolgorde niet opgeslagen',!saved);
  }
}
restoreNavOrder();
dashboardNav.addEventListener('click',event=>{
  if(event.detail!==0 && performance.now()<navSuppressUntil) {event.preventDefault();event.stopImmediatePropagation();}
},true);
dashboardNav.addEventListener('touchstart',event=>{
  if(event.touches.length!==1) return;
  const item=event.target.closest('a[data-nav]');
  if(!item) return;
  event.preventDefault();
  const touch=event.changedTouches[0];
  beginNavPress(item,'touch-'+touch.identifier,touch.clientX,touch.clientY);
},{passive:false});
document.addEventListener('touchmove',event=>{
  const touch=Array.from(event.changedTouches).find(t=>'touch-'+t.identifier===navPress?.id);
  if(touch) moveNavPress('touch-'+touch.identifier,touch.clientX,touch.clientY,event);
},{passive:false});
for(const type of ['touchend','touchcancel']) document.addEventListener(type,event=>{
  for(const touch of event.changedTouches) {
    const id='touch-'+touch.identifier, press=navPress;
    if(press?.id!==id) continue;
    if(event.cancelable) event.preventDefault();
    const tap=type==='touchend' && !press.active;
    finishNavPress(id,type==='touchcancel');
    if(tap) location.hash=press.item.getAttribute('href');
  }
},{passive:false});
dashboardNav.addEventListener('pointerdown',event=>{
  if(event.pointerType==='touch' || event.button!==0 || !event.isPrimary) return;
  const item=event.target.closest('a[data-nav]');
  if(!item) return;
  beginNavPress(item,event.pointerId,event.clientX,event.clientY);
});
document.addEventListener('pointermove',event=>{
  moveNavPress(event.pointerId,event.clientX,event.clientY,event);
});
document.addEventListener('pointerup',event=>{
  finishNavPress(event.pointerId);
});
document.addEventListener('pointercancel',event=>{
  finishNavPress(event.pointerId,true);
});
dashboardNav.addEventListener('contextmenu',event=>{if(navPress) event.preventDefault();});
window.addEventListener('blur',()=>{if(navPress) finishNavPress(navPress.id,true);});
function shutterFavorites() {
  const saved=readPreference(shutterFavoriteKey);
  const current=favoriteOrder.filter(isShutterFavorite).map(id=>{
    try { return decodeURIComponent(id.slice(8)); } catch(_) { return ''; }
  }).filter(Boolean);
  return [...new Set([...current,...(Array.isArray(saved)?saved:[])])];
}
function sortedShutters(devices) {
  const saved=readPreference(shutterOrderKey);
  if(!Array.isArray(saved)) return devices;
  const order=new Map(saved.map((url,index)=>[url,index]));
  return [...devices].sort((a,b)=>(order.get(a.url)??Infinity)-(order.get(b.url)??Infinity));
}
let shutterPress=null, shutterRockerDrag=null;
function shutterSlow(url) {
  return !!shuttersData?.devices?.find(item=>item.url===url)?.canSlow && !!(readPreference(shutterSpeedKey)||{})[url];
}
function toggleShutterSlow(url) {
  const shutter=shuttersData?.devices?.find(item=>item.url===url);
  if(!shutter?.canSlow) return;
  const settings=readPreference(shutterSpeedKey)||{};
  settings[url]=!settings[url];
  if(!writePreference(shutterSpeedKey,settings)) { gatewayFeedback('Snelheidskeuze niet opgeslagen',true); return; }
  renderShutters(shuttersData);
}
function renderShutters(data) {
  shuttersData=data;
  const configured=!!data.configured, ready=!!data.ready;
  const devices=Array.isArray(data.devices)?data.devices:[];
  $('shutters-connection').textContent=!configured?'Nog niet gekoppeld':data.error?
    'Verbinding herstellen · '+data.error:ready?'Lokaal verbonden met Connexoon':'Verbinding wordt opgebouwd…';
  $('shutters-count').textContent=ready?devices.length+' gevonden':'Nog geen actuele gegevens';
  const recentCommandError=data.lastCommandError && Number(data.lastCommandErrorAgeMs||0)<120000;
  $('shutters-detect-status').textContent=recentCommandError?'Laatste opdracht mislukt · '+data.lastCommandError:
    !configured?'Stel Connexoon in.':data.error||(!ready?'Bezig met uitlezen…':'');
  if(shutterPress || $('shutters-grid').querySelector('.shutter-range:active')) return;
  const favorites=shutterFavorites();
  const widths=readPreference(shutterWidthsKey)||{};
  $('shutters-grid').innerHTML=sortedShutters(devices).map(device=>{
    const url=esc(device.url), label=esc(device.label||'Rolluik');
    const closure=Number.isInteger(device.closure)&&device.closure>=0&&device.closure<=100?device.closure:null;
    const active=ready;
    const favorite=favorites.includes(device.url);
    const slow=!!device.canSlow && shutterSlow(device.url);
    const span=[1,2].includes(widths[device.url])?` data-span="${widths[device.url]}"`:'';
    return `<article class="shutter-card" data-shutter-url="${url}"${span}>
      <div class="shutter-card-head"><div class="shutter-identity"><h3>${label}</h3>${device.available?'':'<small>Somfy meldt offline</small>'}</div>
      <div class="shutter-card-meta"><span class="shutter-position">${closure===null?'–':closure+'%'}</span>
      <button type="button" class="shutter-star ${favorite?'selected':''}" data-shutter-favorite="${url}" aria-pressed="${favorite}" aria-label="${favorite?'Verwijder uit favorieten':'Maak favoriet'}" ${dashboardReady?'':'disabled'}>${favorite?'★':'☆'}</button></div></div>
      ${device.canPosition?`<div class="shutter-slider-wrap"><input class="shutter-range" type="range" min="0" max="100" value="${closure??0}" data-shutter-position="${url}" aria-label="Sluitpercentage ${label}" ${active&&closure!==null?'':'disabled'}></div>`:''}
      <div class="shutter-actions${device.canSlow?' has-slow':''}" role="group" aria-label="Bediening ${label}">
        <button type="button" data-shutter-action="open" data-url="${url}" aria-label="Open ${label}" ${active&&device.canOpen?'':'disabled'}>↑ <span class="action-label">Open</span></button>
        <button type="button" data-shutter-action="stop" data-url="${url}" aria-label="Stop ${label}" ${active&&device.canStop?'':'disabled'}>■ <span class="action-label">Stop</span></button>
        ${device.canSlow?`<button type="button" class="shutter-slow${slow?' selected':''}" data-shutter-slow="${url}" aria-pressed="${slow}" aria-label="Stille modus ${slow?'uit':'aan'} voor ${label}" title="Langzame, stille beweging voor volgende opdrachten" ${active?'':'disabled'}>${shutterTurtleIcon} <span class="action-label">Stil</span></button>`:''}
        <button type="button" data-shutter-action="close" data-url="${url}" aria-label="Sluit ${label}" ${active&&device.canClose?'':'disabled'}>↓ <span class="action-label">Sluit</span></button>
      </div></article>`;
  }).join('') || '<p>Geen rolluiken gevonden. Open ⋮ om opnieuw te zoeken.</p>';
  renderDashboard(lastNodes);
}
async function loadShuttersConfig() {
  if(!isAdmin || shuttersConfigLoaded) return;
  try {
    const config=await request('/api/connexoon/config');
    $('shutters-ip').value=config.ip||'';
    $('shutters-pin').value=config.pin||'';
    $('shutters-token').value='';
    shuttersConfigLoaded=true;
  } catch(error) { $('shutters-config-status').textContent='Instellingen niet geladen · '+error.message; }
}
async function loadShutters() {
  if(shuttersLoading || (location.hash!=='#shutters' && !shutterFavorites().length)) return;
  shuttersLoading=true;
  try { renderShutters(await request('/api/connexoon/devices')); }
  catch(error) { $('shutters-detect-status').textContent='Rolluiken ophalen mislukt · '+error.message; }
  finally { shuttersLoading=false; }
}
$('shutters-settings-open').addEventListener('click',()=>{
  if(isAdmin) loadShuttersConfig();
  $('shutters-settings-dialog').showModal();
});
$('shutters-settings-close').addEventListener('click',()=>$('shutters-settings-dialog').close());
$('shutters-settings-dialog').addEventListener('click',event=>{
  if(event.target===$('shutters-settings-dialog')) event.target.close();
});
$('shutters-config-form').addEventListener('submit',async event=>{
  event.preventDefault();
  const button=event.currentTarget.querySelector('button'); button.disabled=true;
  $('shutters-config-status').textContent='Verbinding opslaan…';
  try {
    await request('/api/connexoon/config',{ip:$('shutters-ip').value.trim(),pin:$('shutters-pin').value.trim(),token:$('shutters-token').value.trim()});
    $('shutters-token').value='';
    $('shutters-config-status').textContent='Opgeslagen. Hermesh leest de rolluiken uit.';
    await loadShutters();
    setTimeout(loadShutters,2500);
  } catch(error) { $('shutters-config-status').textContent='Opslaan mislukt · '+error.message; }
  finally { button.disabled=false; }
});
$('shutters-detect').addEventListener('click',async()=>{
  const button=$('shutters-detect');button.disabled=true;
  $('shutters-detect-status').textContent='Rolluiken zoeken…';
  try {await request('/api/connexoon/detect',{});setTimeout(loadShutters,1500);setTimeout(loadShutters,4000);}
  catch(error){$('shutters-detect-status').textContent='Zoeken mislukt · '+error.message;}
  finally {button.disabled=false;}
});
$('shutters-grid').addEventListener('click',async event=>{
  const speed=event.target.closest('[data-shutter-slow]');
  if(speed) { if(!speed.disabled) toggleShutterSlow(speed.dataset.shutterSlow); return; }
  const star=event.target.closest('[data-shutter-favorite]');
  if(star) {
    const url=star.dataset.shutterFavorite;
    const id=shutterFavoriteId(url);
    const favorites=shutterFavorites();
    const next=favorites.includes(url)?favorites.filter(item=>item!==url):[...favorites,url];
    const previous=favoriteOrder;
    favoriteOrder=next.includes(url)?[...new Set([...favoriteOrder,id])]:favoriteOrder.filter(key=>key!==id);
    if(!storeDashboard()) { favoriteOrder=previous; notice('Favoriet niet opgeslagen.',true); return; }
    writePreference(shutterFavoriteKey,next);
    if(shuttersData) renderShutters(shuttersData);
    return;
  }
  const button=event.target.closest('[data-shutter-action]');
  if(button) sendShutterCommand(button);
});
async function sendShutterCommand(button,action=button.dataset.shutterAction) {
  if(button.disabled) return;
  button.disabled=true;
  try {
    const slow=action!=='stop' && shutterSlow(button.dataset.url);
    await request('/api/connexoon/command',{url:button.dataset.url,action,slow:slow?'1':''});
    gatewayFeedback('Rolluikopdracht verzonden');
    setTimeout(loadShutters,1800);setTimeout(loadShutters,5000);
  } catch(error) { gatewayFeedback('Rolluikopdracht mislukt · '+error.message,true); }
  finally { button.disabled=false; }
}
$('dashboard').addEventListener('click',event=>{
  const speed=event.target.closest('[data-shutter-slow]');
  if(speed) { if(!speed.disabled) toggleShutterSlow(speed.dataset.shutterSlow); return; }
  const button=event.target.closest('[data-shutter-action]');
  if(button) sendShutterCommand(button);
});
function rockerDirection(button,delta) {
  if(delta<=-16 && button.dataset.canOpen==='true') return 'open';
  if(delta>=16 && button.dataset.canClose==='true') return 'close';
  return '';
}
function finishShutterRocker(event,cancel=false) {
  const drag=shutterRockerDrag;
  if(!drag || drag.id!==event.pointerId) return;
  shutterRockerDrag=null;
  drag.button.removeAttribute('data-dragging');
  drag.button.removeAttribute('data-direction');
  drag.button.style.removeProperty('--rocker-shift');
  if(!cancel && drag.action) sendShutterCommand(drag.button,drag.action);
}
const favoriteDashboard=$('dashboard');
favoriteDashboard.addEventListener('pointerdown',event=>{
  const button=event.target.closest('[data-shutter-rocker]');
  if(!button || button.disabled || event.button!==0 || !event.isPrimary) return;
  shutterRockerDrag={button,id:event.pointerId,startY:event.clientY,action:''};
  button.dataset.dragging='';
  button.setPointerCapture(event.pointerId);
  event.preventDefault();
});
favoriteDashboard.addEventListener('pointermove',event=>{
  const drag=shutterRockerDrag;
  if(!drag || drag.id!==event.pointerId) return;
  const delta=event.clientY-drag.startY;
  drag.button.style.setProperty('--rocker-shift',`${Math.max(-21,Math.min(21,delta))}px`);
  drag.action=rockerDirection(drag.button,delta);
  if(drag.action) drag.button.dataset.direction=drag.action;
  else drag.button.removeAttribute('data-direction');
});
favoriteDashboard.addEventListener('pointerup',event=>finishShutterRocker(event));
favoriteDashboard.addEventListener('pointercancel',event=>finishShutterRocker(event,true));
window.addEventListener('blur',()=>{
  if(shutterRockerDrag) finishShutterRocker({pointerId:shutterRockerDrag.id},true);
});
favoriteDashboard.addEventListener('keydown',event=>{
  const button=event.target.closest('[data-shutter-rocker]');
  if(!button || button.disabled || !['ArrowUp','ArrowDown'].includes(event.key)) return;
  event.preventDefault();
  const action=event.key==='ArrowUp'?'open':'close';
  if(button.dataset[action==='open'?'canOpen':'canClose']==='true') sendShutterCommand(button,action);
});
$('shutters-grid').addEventListener('change',async event=>{
  const slider=event.target.closest('[data-shutter-position]');
  if(!slider || slider.disabled) return;
  const gesture=sliderGestures.get(slider);
  sliderGestures.delete(slider);
  if(gesture && !gesture.intent) {slider.value=gesture.initial;return;}
  slider.disabled=true;
  try {
    await request('/api/connexoon/command',{url:slider.dataset.shutterPosition,action:'position',position:slider.value,slow:shutterSlow(slider.dataset.shutterPosition)?'1':''});
    $('shutters-detect-status').textContent='Nieuwe positie in wachtrij bij de Connexoon.';
    setTimeout(loadShutters,1800);setTimeout(loadShutters,5000);
  } catch(error) { $('shutters-detect-status').textContent='Positie instellen mislukt · '+error.message; }
  finally { slider.disabled=false; }
});
const shutterGrid=$('shutters-grid');
const sliderGestures=new WeakMap();
const shutterLayoutDialog=document.createElement('dialog');
shutterLayoutDialog.className='card-options-dialog';document.body.append(shutterLayoutDialog);
function openShutterOptions(url) {
  const shutter=shuttersData?.devices?.find(item=>item.url===url);
  if(!shutter) return;
  shutterLayoutDialog.dataset.url=url;
  shutterLayoutDialog.innerHTML=`<h2>${esc(shutter.label||'Rolluik')}</h2><p>Kaartbreedte op dit toestel</p>
    <div class="card-options-actions"><button type="button" data-shutter-span="1">Compact</button>
    <button type="button" data-shutter-span="2">Breed</button></div>
    <button type="button" data-shutter-options-close>Sluiten</button>`;
  shutterLayoutDialog.showModal();
}
shutterLayoutDialog.addEventListener('click',event=>{
  if(event.target===shutterLayoutDialog || event.target.closest('[data-shutter-options-close]')) {shutterLayoutDialog.close();return;}
  const button=event.target.closest('[data-shutter-span]');
  if(!button) return;
  const widths=readPreference(shutterWidthsKey)||{};
  widths[shutterLayoutDialog.dataset.url]=Number(button.dataset.shutterSpan);
  const saved=writePreference(shutterWidthsKey,widths);
  shutterLayoutDialog.close();
  gatewayFeedback(saved?'Kaartbreedte opgeslagen op dit toestel':'Kaartbreedte niet opgeslagen',!saved);
  if(saved && shuttersData) renderShutters(shuttersData);
});
shutterGrid.addEventListener('pointerdown',event=>{
  const slider=event.target.closest('[data-shutter-position]');
  if(slider && event.pointerType==='touch') sliderGestures.set(slider,{x:event.clientX,y:event.clientY,initial:slider.value,intent:false,cancelled:false});
});
shutterGrid.addEventListener('pointermove',event=>{
  const slider=event.target.closest('[data-shutter-position]');
  const gesture=slider&&sliderGestures.get(slider);
  if(!gesture || event.pointerType!=='touch') return;
  const dx=Math.abs(event.clientX-gesture.x),dy=Math.abs(event.clientY-gesture.y);
  if(dy>dx+8) gesture.cancelled=true;
  if(!gesture.cancelled && dx>14 && dx>dy+8) gesture.intent=true;
});
let suppressShutterClickUntil=0;
const shutterCards=()=>Array.from(shutterGrid.querySelectorAll('.shutter-card'));
function beginShutterPress(card,id,x,y) {
  if(shutterPress || shutterCards().length<2) return;
  const press={card,id,x,y,active:false,moving:false,timer:0,order:shutterCards().map(item=>item.dataset.shutterUrl)};
  shutterPress=press;
  press.timer=setTimeout(()=>{
    if(shutterPress!==press) return;
    press.active=true;card.classList.add('press-active');
    if(navigator.vibrate) navigator.vibrate(15);
  },500);
}
function moveShutterPress(id,x,y,event) {
  const press=shutterPress;
  if(!press || press.id!==id) return;
  if(!press.active) {
    if(Math.hypot(x-press.x,y-press.y)>10) finishShutterPress(id,true);
    return;
  }
  if(event?.cancelable) event.preventDefault();
  if(Math.hypot(x-press.x,y-press.y)>8) press.moving=true;
  if(!press.moving) return;
  press.card.classList.add('dragging');
  const target=document.elementFromPoint(x,y)?.closest('.shutter-card');
  if(!target || target===press.card || target.parentElement!==shutterGrid) return;
  const rect=target.getBoundingClientRect();
  const after=Math.abs(press.card.getBoundingClientRect().top-rect.top)<20?x>rect.left+rect.width/2:y>rect.top+rect.height/2;
  shutterGrid.insertBefore(press.card,after?target.nextElementSibling:target);
}
function finishShutterPress(id,cancel=false) {
  const press=shutterPress;
  if(!press || press.id!==id) return;
  clearTimeout(press.timer);shutterPress=null;
  press.card.classList.remove('press-active','dragging');
  if(!press.active) return;
  suppressShutterClickUntil=performance.now()+700;
  if(cancel && press.moving) {
    const cards=new Map(shutterCards().map(card=>[card.dataset.shutterUrl,card]));
    for(const url of press.order) if(cards.has(url)) shutterGrid.append(cards.get(url));
  } else if(press.moving) {
    const order=shutterCards().map(card=>card.dataset.shutterUrl);
    if(order.some((url,index)=>url!==press.order[index])) {
      gatewayFeedback(writePreference(shutterOrderKey,order)?'Rolluikindeling opgeslagen op dit toestel':'Rolluikindeling niet opgeslagen');
    }
  }
  if(shuttersData) renderShutters(shuttersData);
  if(!cancel && !press.moving) openShutterOptions(press.card.dataset.shutterUrl);
}
shutterGrid.addEventListener('click',event=>{
  if(event.detail!==0 && performance.now()<suppressShutterClickUntil) {
    event.preventDefault();event.stopImmediatePropagation();
  }
},true);
shutterGrid.addEventListener('touchstart',event=>{
  if(event.touches.length!==1 || event.target.closest('button,input,a')) return;
  const card=event.target.closest('.shutter-card');
  if(card) { const touch=event.changedTouches[0];beginShutterPress(card,touch.identifier,touch.clientX,touch.clientY); }
},{passive:true});
document.addEventListener('touchmove',event=>{
  if(!shutterPress) return;
  for(const touch of event.changedTouches) moveShutterPress(touch.identifier,touch.clientX,touch.clientY,event);
},{passive:false});
document.addEventListener('touchend',event=>{
  for(const touch of event.changedTouches) finishShutterPress(touch.identifier);
});
document.addEventListener('touchcancel',event=>{
  for(const touch of event.changedTouches) finishShutterPress(touch.identifier,true);
});
shutterGrid.addEventListener('pointerdown',event=>{
  if(event.pointerType==='touch' || event.button!==0 || event.target.closest('button,input,a')) return;
  const card=event.target.closest('.shutter-card');
  if(card) beginShutterPress(card,'mouse-'+event.pointerId,event.clientX,event.clientY);
});
document.addEventListener('pointermove',event=>{
  if(event.pointerType!=='touch') moveShutterPress('mouse-'+event.pointerId,event.clientX,event.clientY,event);
});
document.addEventListener('pointerup',event=>{
  if(event.pointerType!=='touch') finishShutterPress('mouse-'+event.pointerId);
});
document.addEventListener('pointercancel',event=>{
  if(event.pointerType!=='touch') finishShutterPress('mouse-'+event.pointerId,true);
});
shutterGrid.addEventListener('contextmenu',event=>{if(event.target.closest('.shutter-card')) event.preventDefault();});
window.addEventListener('blur',()=>{if(shutterPress) finishShutterPress(shutterPress.id,true);});
setInterval(loadShutters,30000);
function clock() {
  const now = new Date();
  $('clock').textContent = now.toLocaleTimeString('nl-NL');
  $('date').textContent = now.toLocaleDateString('nl-NL',{weekday:'long',day:'numeric',month:'long',year:'numeric'});
}
clock(); setInterval(clock, 1000);
function name(n, slot) { return esc(n.names[slot] || pins[slot]); }
function star(n, slot) {
  const selected=ioIsFavorite(n.nodeId,slot);
  return `<button type="button" class="star ${selected?'selected':''}" data-favorite="${slot}" data-id="${n.nodeId}" aria-label="${selected?'Verwijder uit favorieten':'Maak favoriet'}" aria-pressed="${selected}" ${dashboardReady?'':'disabled'}>${selected?'★':'☆'}</button>`;
}
function configState(n, slot) {
  return bit(n.configPendingMask,slot) ? '<small class="waiting">Wacht op bevestiging</small>' : '';
}
function i2cDiagnostic(n) {
  if(!n.i2cEnabled) return '';
  if(n.i2cFlags==null) return 'Geen busdiagnose van deze nodefirmware';
  if(n.i2cFlags&4) return 'SDA is laag bij de start van de scan';
  if(n.i2cFlags&8) return 'SCL is laag bij de start van de scan';
  if(n.i2cFlags&2) return 'I²C time-out, controleer de bus';
  if(n.i2cFlags&16) return 'Scan bezig';
  return n.i2cFlags&1 ? 'Scan afgerond' : 'Wacht op scan';
}
function ioPresentation(n,slot) {
  const enabled = bit(n.ioEnabledMask,slot);
  let value, controls = '';
  if (slot < 4) {
    value = !enabled ? 'Uitgeschakeld' : n.analog[slot] === 65535 ? '—' : n.analog[slot];
  } else {
    const index = slot-4, known = bit(n.outputKnownMask,index);
    value = !enabled ? 'Uitgeschakeld' : known ? (bit(n.outputStateMask,index)?'AAN':'UIT') : 'Onbekend';
    const pulse=bit(n.momentaryMask,index);
    const owner=thermostatData?.items.find(t=>t.outputNode===n.nodeId && t.output===index);
    const pending=bit(n.outputPendingMask,index);
    const command=outputCommands.get(outputKey(n.nodeId,index));
    const requested=pulse && pulseWindows.has(n.nodeId+':'+index);
    const active=requested || (known && bit(n.outputStateMask,index));
    const disabled=!n.online || !enabled || n.revoked || pending || command?.status==='pending' || owner ? 'disabled' : '';
    const seconds=((n.pulseMs||[])[index]||1000)/1000;
    if(pulse) value=requested?'Puls aangevraagd':value+' · puls '+seconds+' s';
    if(command?.status==='pending' || pending) value+=' · Schakelt…';
    else if(command?.status==='confirmed') value+=' · Bevestigd';
    else if(command?.status==='failed') value+=' · Niet bevestigd';
    if(owner) value+=' · Thermostaat '+owner.name;
    const label=(n.names[slot]||pins[slot])+(pulse?' · tijdelijke puls':'');
    const title=pulse?(active?'Puls stoppen':'Puls starten'):(active?'Uitzetten':'Aanzetten');
    controls=`<button type="button" class="output-switch" role="switch" aria-checked="${!!active}" aria-label="${esc(label)}" title="${title}" data-output="${active?0:1}" data-index="${index}" data-id="${n.nodeId}" data-pulse="${pulse?1:0}" ${disabled}><span class="switch-track" aria-hidden="true"></span></button>`;
  }
  return {value,controls};
}
function ioRow(n,slot,favoriteView=false) {
  const {value,controls}=ioPresentation(n,slot);
  return `<div class="io-row ${slot>=4?'output-row':''}"><div class="io-info"><b>${name(n,slot)}</b>${favoriteView?'':` <small>(${pins[slot]})</small>`}<span>${value}</span>${configState(n,slot)}</div>${controls?`<div class="controls">${controls}</div>`:''}</div>`;
}
function renderIoSummary(item,n,slot) {
  const {value,controls}=ioPresentation(n,slot);
  item.querySelector('.io-live-name').textContent=n.names[slot] || pins[slot];
  item.querySelector('.io-live-value').textContent=value;
  item.querySelector('.io-live-pending').textContent=bit(n.configPendingMask,slot)?'Wacht op bevestiging':'';
  setHTML(item.querySelector('.io-live-controls'),controls);
}
function updateIoEditor(row,n) {
  const group=row.closest('.io-config-row');
  if(!group) return;
  const slot=Number(row.dataset.slot);
  const label=row.querySelector('.io-name').value.trim() || pins[slot];
  row.querySelector('.io-name-text').textContent=label;
  if(n) {
    const favorite=row.querySelector('.star'), selected=ioIsFavorite(n.nodeId,slot);
    favorite.classList.toggle('selected',selected);
    favorite.disabled=!dashboardReady;
    favorite.textContent=selected?'★':'☆';
    favorite.setAttribute('aria-pressed',String(selected));
    favorite.setAttribute('aria-label',selected?'Verwijder uit favorieten':'Maak favoriet');
  }
}
function setHTML(el, html) {
  if (el._rendered !== html) { el.innerHTML = html; el._rendered = html; }
}
function makeCard(n) {
  const card = document.createElement('article');
  card.className = 'node-card';
  card.dataset.node = n.nodeId;
  card.innerHTML = `<details class="node-details"><summary class="node-summary"></summary>
    <div class="live">
      <div class="node-head"></div>
      <div class="config node-settings" aria-label="Node-instellingen">
    <div class="config-io meta-row" data-autosave="name" data-id="${n.nodeId}"><label>Node naam <input class="node-name" maxlength="24"></label><small class="save-status" role="status"></small></div>
    <p>Wijzigingen worden automatisch opgeslagen.</p></div>
      <div class="node-columns">
        <details class="live-io-section"><summary>Inputs</summary><div class="live-inputs"></div></details>
        <details class="live-io-section"><summary>Outputs</summary><div class="live-outputs"></div></details>
      </div>
      <details class="i2c-box"><summary>I²C apparaten</summary>
    <div class="i2c-controls"></div>
    <div class="i2c-sensors"></div>
    <div class="config-io aht-config" data-autosave="aht" data-id="${n.nodeId}" hidden>
      <div class="climate-favorite-field"><span>AHT10-klimaatkaart</span>${climateFavoriteButton(n.nodeId)}</div>
      <label>Meetinterval
        <select class="aht-interval">
          <option value="15">15 seconden</option><option value="30">30 seconden</option>
          <option value="60">1 minuut</option><option value="300">5 minuten</option>
          <option value="900">15 minuten</option><option value="1800">30 minuten</option><option value="3600">60 minuten</option>
        </select>
      </label>
      <small class="aht-sync"></small><small class="save-status" role="status"></small>
    </div>
    <div class="i2c-status"></div></details>
    </div></details>`;
  const nodeDetails=card.querySelector('.node-details');
  nodeDetails.addEventListener('toggle',()=>{
    if(nodeDetails.open) for(const section of nodeDetails.querySelectorAll('details[open]')) section.open=false;
  });
  for (const i of [0,1,2,3,...outputSlots]) {
    const title=i<4?'Input '+(i+1):'Output '+(outputSlots.indexOf(i)+1);
    const row = document.createElement('div');
    row.className = 'config-io io-fields'; row.dataset.slot = i; row.dataset.autosave='io'; row.dataset.id=n.nodeId;
    row.innerHTML = `<div class="io-name-field">
      <button type="button" class="io-edit-name" aria-label="Naam wijzigen voor ${title}"><span class="io-name-text"></span><span aria-hidden="true">✎</span></button>
      <input class="io-name" maxlength="12" aria-label="Naam ${title}" hidden></div>
      <div class="io-favorite">${star(n,i)}<span>Favoriet</span></div>
      <label class="enabled-field"><input type="checkbox" class="enabled"> Ingeschakeld</label>
      <span class="config-state"></span><small class="save-status" role="status"></small>`;
    const group=document.createElement('details'); group.className='io-config-row'; group.dataset.panelSlot=i;
    group.innerHTML=`<summary class="io-item-summary"><strong>${title}</strong><span class="io-live-info"><b class="io-live-name"></b><small class="io-live-value"></small><small class="io-live-pending"></small></span><span class="io-live-controls controls"></span></summary><div class="io-config-body"><small>Configuratie · wijzigingen worden automatisch opgeslagen</small></div>`;
    const body=group.querySelector('.io-config-body'); body.append(row);
    if(i>=4) {
      const mode=document.createElement('div'); mode.className='config-io mode-row'; mode.dataset.index=i-4; mode.dataset.autosave='mode'; mode.dataset.id=n.nodeId;
      mode.innerHTML=`<label>Schakeltype <select class="mode" aria-label="Schakeltype ${pins[i]}"><option value="latching">Latching</option><option value="momentary">Momentary</option></select></label>
        <label class="duration-label">Schakeltijd (ms) <input class="duration" aria-label="Schakeltijd ${title} in milliseconden" type="number" min="100" max="60000" step="100"></label>
        <small class="mode-hint"></small><small class="save-status" role="status"></small>`;
      body.append(mode);
    }
    card.querySelector(i<4?'.live-inputs':'.live-outputs').append(group);
  }
  return card;
}
function i2cSensorType(address) {
  return Number(address)===0x38?'AHT10':'I²C 0x'+Number(address).toString(16).toUpperCase().padStart(2,'0');
}
function sensorTitle(n,address=0x38) {
  if(!n) return 'Onbekende sensor';
  return n.sensorNames?.[String(address)] || i2cSensorType(address)+' · '+(n.name||'Node '+n.nodeId);
}
function sensorChoiceLabel(n) {
  return sensorTitle(n)+(n.sensorNames?.['56']?' · '+(n.name||'Node '+n.nodeId):'');
}
function renderSensorEditors(card,n) {
  const list=card.querySelector('.i2c-sensors');
  const addresses=[...new Set((n.i2cAddresses||[]).map(Number).filter(a=>Number.isInteger(a)&&a>=0x08&&a<=0x77))];
  list.hidden=!n.i2cEnabled || !addresses.length;
  for(const row of list.querySelectorAll('.i2c-sensor-row'))
    if(!addresses.includes(Number(row.dataset.address))) row.remove();
  for(const address of addresses) {
    let row=[...list.querySelectorAll('.i2c-sensor-row')].find(item=>Number(item.dataset.address)===address);
    if(!row) {
      row=document.createElement('div');row.className='config-io i2c-sensor-row';
      row.dataset.autosave='sensor';row.dataset.id=n.nodeId;row.dataset.address=String(address);
      const type=i2cSensorType(address);
      row.innerHTML=`<label><strong>${type}</strong><input type="text" class="sensor-name" maxlength="24" placeholder="Naam van sensor" aria-label="Naam ${type}"></label><small class="save-status" role="status"></small>`;
      list.append(row);
    }
    const input=row.querySelector('.sensor-name');
    if(!row.dataset.dirty && document.activeElement!==input)
      input.value=n.sensorNames?.[String(address)]||'';
  }
}
function renderNodes(nodes) {
  const list = $('node-list');
  const ids = new Set(nodes.map(n => String(n.nodeId)));
  for (const card of Array.from(list.querySelectorAll('[data-node]'))) {
    if (!ids.has(card.dataset.node)) card.remove();
  }
  if (!nodes.length) { list.textContent = 'Nog geen nodes geregistreerd.'; return; }
  if (!list.querySelector('[data-node]')) list.textContent = '';
  for (const n of nodes) {
    let card = Array.from(list.querySelectorAll('[data-node]')).find(el => el.dataset.node === String(n.nodeId));
    if (!card) { card = makeCard(n); list.append(card); }
    setHTML(card.querySelector('.node-summary'), `<strong>${esc(n.name||'Node '+n.nodeId)}</strong> · <span class="status-dot ${n.online?'online':'offline'}"></span> ${n.online?'Online':'Offline'} · adres ${n.address}`);
    const nodeName=card.querySelector('.node-name');
    if(!nodeName.dataset.dirty && document.activeElement!==nodeName) nodeName.value=n.name||'';
    const aht=card.querySelector('.aht-config'), interval=aht.querySelector('.aht-interval');
    aht.hidden=!(n.i2cEnabled && ((n.i2cAddresses||[]).includes(0x38) || n.temperatureC!=null));
    updateClimateFavoriteButton(aht.querySelector('[data-climate-favorite]'),n.nodeId);
    interval.disabled=!n.supportsAhtInterval;
    if(!aht.dataset.dirty && document.activeElement!==interval) {
      const seconds=Number(n.ahtInterval)||15;
      if(!Array.from(interval.options).some(o=>Number(o.value)===seconds)) {
        const option=new Option(seconds+' seconden',String(seconds)); interval.add(option);
      }
      interval.value=String(seconds);
    }
    aht.querySelector('.aht-sync').textContent=!n.supportsAhtInterval?'Nieuwere gateway- en nodefirmware vereist':
      bit(n.configFailedMask,9)?'Node heeft de instelling nog niet bevestigd':
      bit(n.configPendingMask,9)?'Wacht op bevestiging van de node':'Interval per node';
    for(const row of card.querySelectorAll('.mode-row')) {
      const i=Number(row.dataset.index);
      if(!row.dataset.dirty && !row.contains(document.activeElement)) {
        row.querySelector('.mode').value=bit(n.momentaryMask,i)?'momentary':'latching';
        row.querySelector('.duration').value=n.pulseMs[i];
      }
      row.querySelector('option[value="momentary"]').disabled=!n.supportsPulse;
      row.querySelector('.duration-label').hidden=row.querySelector('.mode').value!=='momentary';
      row.querySelector('.mode-hint').textContent=n.supportsPulse?'':'Nodefirmware ondersteunt nog geen pulsen';
    }
    renderSensorEditors(card,n);
    const addresses = (n.i2cAddresses || []).map(a => '0x'+Number(a).toString(16).toUpperCase().padStart(2,'0')).join(', ');
    const status = n.revoked ? 'Ontkoppeling bezig' : n.online ? 'Online' : 'Offline';
    setHTML(card.querySelector('.live .node-head'), `<div><strong>Node ${n.nodeId} · adres ${n.address}</strong><div><span class="status-dot ${n.online&&!n.revoked?'online':'offline'}"></span> ${status} · RSSI ${n.rssi} dBm · laatste pakket ${n.ageMs==null?'onbekend':Math.floor(n.ageMs/1000)+' s geleden'}</div></div><button class="danger" data-remove="${n.nodeId}">${n.revoked?'Definitief verwijderen':'Node verwijderen'}</button>`);
    for(const item of card.querySelectorAll('.io-config-row'))
      renderIoSummary(item,n,Number(item.dataset.panelSlot));
    const scanBusy=n.i2cScanState===1 || n.i2cScanState===2;
    const scanMessage=({1:'Scan aangevraagd',2:'Scan bezig, wacht op node',3:'Scan mislukt of niet bevestigd',4:'Handmatige scan afgerond'})[n.i2cScanState]||'';
    setHTML(card.querySelector('.i2c-controls'), `<b>I²C</b> <span>${n.i2cEnabled?'Ingeschakeld':'Uitgeschakeld'}</span> <button data-i2c="${n.i2cEnabled?0:1}" data-id="${n.nodeId}" ${!n.online||n.revoked||bit(n.configPendingMask,8)?'disabled':''}>${n.i2cEnabled?'Uitschakelen':'Inschakelen'}</button>${configState(n,8)}`);
    setHTML(card.querySelector('.i2c-status'), `<div>Gevonden adressen · ${n.i2cEnabled?(addresses||'Geen apparaten gevonden'):'—'}</div><small>${i2cDiagnostic(n)}</small>
      ${n.i2cEnabled?`<div class="i2c-scan"><button type="button" data-i2c-scan="${n.nodeId}" ${!n.online||n.revoked||!n.supportsI2cScan||scanBusy||bit(n.configPendingMask,8)?'disabled':''}>Opnieuw zoeken</button>
      <small>${!n.supportsI2cScan?'Nodefirmware ondersteunt handmatig zoeken nog niet.':scanMessage||'Zoekt automatisch bij inschakelen en periodiek.'}</small></div>`:''}`);
    for (const row of card.querySelectorAll('[data-slot]')) {
      const slot = Number(row.dataset.slot);
      if (!row.dataset.dirty && !row.dataset.editing) {
        row.querySelector('.enabled').checked = bit(n.ioEnabledMask,slot);
        row.querySelector('.io-name').value = n.names[slot] || pins[slot];
      }
      updateIoEditor(row,n);
      row.querySelector('.config-state').innerHTML = configState(n,slot);
    }
  }
  syncInlineSelects();
}
function climateIsFavorite(id) { return dashboardLayout.some(c=>c.id==='climate-'+id); }
function climateFavoriteButton(id) {
  return `<button type="button" class="star" data-climate-favorite="${Number(id)}" aria-label="Maak klimaatkaart favoriet" aria-pressed="false">☆</button>`;
}
function updateClimateFavoriteButton(button,id) {
  const selected=climateIsFavorite(id);
  button.classList.toggle('selected',selected); button.textContent=selected?'★':'☆';
  button.setAttribute('aria-pressed',String(selected));
  button.setAttribute('aria-label',selected?'Verwijder klimaatkaart uit favorieten':'Maak klimaatkaart favoriet');
  button.disabled=!dashboardReady || climateFavoriteBusy || dashboardDirty;
}
function climateCard(n) {
  const title=esc(sensorTitle(n));
  const heading=`<div class="climate-card-heading"><h2>Klimaat · ${title}</h2>${climateFavoriteButton(n.nodeId)}</div>`;
  if(n.temperatureC==null || n.humidity==null)
    return `${heading}<a class="climate-link dashboard-climate" href="#climate/${Number(n.nodeId)}">AHT10 · geen recente meting<span class="chart-link-label">Geschiedenis →</span></a>`;
  const t=settings.tempUnit==='F'?n.temperatureC*9/5+32:n.temperatureC;
  return `${heading}<a class="climate-link dashboard-climate" href="#climate/${Number(n.nodeId)}"><small>AHT10</small>
    <div class="climate-values"><div><small class="wide-label">Temperatuur</small><small class="compact-label">Temp.</small><b>${t.toLocaleString('nl-NL',{minimumFractionDigits:1,maximumFractionDigits:1})} °${settings.tempUnit}</b></div>
    <div><small class="wide-label">Luchtvochtigheid</small><small class="compact-label">Vocht</small><b>${n.humidity.toLocaleString('nl-NL',{minimumFractionDigits:1,maximumFractionDigits:1})} %</b></div></div><span class="chart-link-label">Geschiedenis →</span></a>`;
}
function dashboardItems(nodes) {
  const items=new Map();
  for(const t of thermostatData?.items||[]) items.set('thermostat-'+t.id,thermostatCard(t,nodes));
  for(const n of nodes) {
    const detected=(n.i2cAddresses||[]).includes(0x38);
    if(climateIsFavorite(n.nodeId) && (detected || (n.temperatureC!=null && n.humidity!=null))) items.set('climate-'+n.nodeId,climateCard(n));
  }
  const favorites=favoriteEntries(nodes);
  if(favorites.size) items.set('favorites',favoriteContent(favorites));
  return items;
}
function favoriteEntries(nodes) {
  const entries=new Map();
  const favorites=new Set(favoriteOrder);
  for(const n of nodes) for(let i=0;i<8;i++) if(favorites.has(favoriteId(n.nodeId,i))) entries.set(favoriteId(n.nodeId,i),{n,slot:i});
  for(const g of dashboardGroups) if(favorites.has('group-'+g.id)) entries.set('group-'+g.id,{g});
  for(const shutter of shuttersData?.devices||[]) {
    const id=shutterFavoriteId(shutter.url);
    if(favorites.has(id)) entries.set(id,{shutter});
  }
  return entries;
}
function shutterFavoriteContent(shutter) {
  const closure=Number.isInteger(shutter.closure)&&shutter.closure>=0&&shutter.closure<=100?shutter.closure:null;
  const active=!!shuttersData?.ready;
  const url=esc(shutter.url);
  const slow=!!shutter.canSlow && shutterSlow(shutter.url);
  return `<div class="io-row shutter-favorite-row" role="group" aria-label="Bediening ${esc(shutter.label||'Rolluik')}">
    <div class="io-info"><b>${esc(shutter.label||'Rolluik')}</b><span>${closure===null?'Stand onbekend':closure+'% gesloten'}</span>
      <div class="shutter-favorite-actions"><button type="button" class="shutter-stop" data-shutter-action="stop" data-url="${url}" aria-label="Stop ${esc(shutter.label||'Rolluik')}" ${active&&shutter.canStop?'':'disabled'}>■</button>
      ${shutter.canSlow?`<button type="button" class="shutter-slow${slow?' selected':''}" data-shutter-slow="${url}" aria-pressed="${slow}" aria-label="Stille modus ${slow?'uit':'aan'} voor ${esc(shutter.label||'Rolluik')}" title="Langzame, stille beweging voor volgende opdrachten" ${active?'':'disabled'}>${shutterTurtleIcon}</button>`:''}</div>
    </div>
    <button type="button" class="shutter-rocker" data-shutter-rocker data-url="${url}" data-can-open="${!!shutter.canOpen}" data-can-close="${!!shutter.canClose}"
      aria-label="${esc(shutter.label||'Rolluik')}: sleep omhoog om te openen of omlaag om te sluiten; laat los om te sturen" ${active&&(shutter.canOpen||shutter.canClose)?'':'disabled'}>
      <span class="rocker-track" aria-hidden="true"></span><span class="rocker-up" aria-hidden="true">↑</span><span class="rocker-thumb" aria-hidden="true"></span><span class="rocker-down" aria-hidden="true">↓</span>
    </button></div>`;
}
function groupFavoriteContent(g) {
  const outputs=g.members.filter(m=>m.slot>=4);
  const managed=outputs.some(m=>thermostatData?.items.some(t=>t.outputNode===m.node && t.output===m.slot-4));
  const states=outputs.map(m=>{
    const n=autoNode(m.node), index=m.slot-4;
    return !n || !n.online || n.revoked || !bit(n.ioEnabledMask,m.slot) || !bit(n.outputKnownMask,index) ? null : bit(n.outputStateMask,index);
  });
  const pending=groupPending.has(g.id), unavailable=states.some(s=>s===null);
  const allOn=states.length>0 && states.every(s=>s===true);
  const allOff=states.length>0 && states.every(s=>s===false);
  const value='Groep · '+(managed?'beheerd door thermostaat':pending?'schakelt…':!outputs.length?'geen outputs':unavailable?'status onbekend':allOn?'AAN':allOff?'UIT':'gemengd');
  const control=outputs.length?`<div class="controls"><button type="button" class="output-switch" role="switch"
    aria-label="${esc(g.name)} · groep" aria-checked="${allOn}" title="${allOn?'Groep uitzetten':'Groep aanzetten'}"
    data-group-output="${g.id}" data-state="${allOn?0:1}" ${pending||unavailable||managed?'disabled':''}>
    <span class="switch-track" aria-hidden="true"></span></button></div>`:'';
  return `<div class="io-row output-row"><div class="io-info"><b>${esc(g.name)}</b><span>${value}</span></div>${control}</div>`;
}
function favoriteContent(entries) {
  const rows=favoriteOrder.filter(id=>entries.has(id)).map(id=>{
    const {n,slot,g,shutter}=entries.get(id);
    return `<div class="${shutter?'shutter-favorite-entry':'dashboard-io'} favorite-row" data-favorite="${esc(id)}">${shutter?shutterFavoriteContent(shutter):g?groupFavoriteContent(g):ioRow(n,slot,true)}</div>`;
  });
  return `<h2>Favorieten</h2><div class="favorite-list">${rows.join('')}</div>`;
}
function renderDashboard(nodes) {
  if(dashboardEditing || dashboardPress || favoritePress || dashboardMenuCard || shutterRockerDrag) return;
  const grid=$('dashboard'), items=dashboardItems(nodes);
  const cards=new Map(Array.from(grid.querySelectorAll('.dashboard-card')).map(c=>[c.dataset.card,c]));
  for(const [id,card] of cards) if(!items.has(id)) { card.remove(); cards.delete(id); }
  const known=new Set(dashboardLayout.map(c=>c.id));
  for(const id of items.keys()) if(!known.has(id)) dashboardLayout.push({id,span:1});
  let cursor=grid.firstElementChild;
  for(const {id,span} of dashboardLayout) {
    if(!items.has(id)) continue;
    let card=cards.get(id);
    if(!card) {
      card=document.createElement('article'); card.className='panel dashboard-card'; card.dataset.card=id;
      card.innerHTML='<div class="dashboard-content"></div>'; cards.set(id,card);
    }
    card.dataset.span=span;
    const dial=card.querySelector('.thermostat-dial');
    if(dial && (thermostatDrags.has(Number(dial.dataset.id)) || dial===document.activeElement)) {
      const t=thermostatData?.items.find(x=>x.id===Number(dial.dataset.id));
      if(t) updateThermostatDial(dial,t,nodes,t.woodActive?displayTemperature(t.woodTarget10/10):
        thermostatPreviews.get(t.id)??displayTemperature(t.target10/10));
    } else setHTML(card.querySelector('.dashboard-content'),items.get(id));
    const climateFavorite=card.querySelector('[data-climate-favorite]');
    if(climateFavorite) updateClimateFavoriteButton(climateFavorite,climateFavorite.dataset.climateFavorite);
    for(const io of card.querySelectorAll('.dashboard-io')) io.inert=!nodesFresh;
    if(card!==cursor) grid.insertBefore(card,cursor);
    cursor=card.nextElementSibling;
  }
  ensureCardMenus();
  $('dashboard-hint').hidden=items.size>0;
  updateHistoryTitle();
}
function renderSystem(nodes) {
  $('system-online').textContent=nodes.filter(n=>n.online&&!n.revoked).length+' / '+nodes.length;
  const rows=nodes.map(n=>`<div class="system-node"><span class="status-dot ${n.online&&!n.revoked?'online':'offline'}"></span>
    <b>${esc(n.name||'Node '+n.nodeId)}</b><small>${n.online?'Online':'Offline'} · RSSI ${n.rssi} dBm · ${n.ageMs==null?'geen pakket':Math.floor(n.ageMs/1000)+' s geleden'}</small></div>`);
  setHTML($('system-nodes'),rows.join('')||'<p>Geen gekoppelde nodes.</p>');
}
function formatBytes(value) {
  const bytes=Math.max(0,Number(value)||0);
  if(bytes<1024)return bytes+' B';
  const units=['KB','MB','GB'];let amount=bytes/1024,index=0;
  while(amount>=1024&&index<units.length-1){amount/=1024;index++;}
  return amount.toLocaleString('nl-NL',{maximumFractionDigits:2})+' '+units[index];
}
const releaseNotes={
  gateway:{
    '0.1.40':['Lokale MJPEG-camera’s kunnen via HTTPS als live video worden doorgegeven zonder de radio- en webverwerking te blokkeren.'],
    '0.1.38':['Radio Rally is als lokaal racespel toegevoegd aan het verborgen spelmenu van de webinterface en app.'],
    '0.1.37':['Handmatige firmware- en webuploads staan onder Geavanceerd herstel. De webuploadpagina gebruikt de Hermesh-opmaak.'],
    '0.1.36':['De nieuwe webinterface plaatst de 2/3/4-indelingskeuze in het menu van de dashboardkaarten.'],
    '0.1.35':['De gateway levert de webinterface met nieuwe indelingskeuzes, een vlak schildpadicoon en een extra spel via de ondertekende OTA-update.'],
    '0.1.34':['De webinterface tekent temperatuur en luchtvochtigheid als vloeiende lijnen, ook bij minder frequente metingen.'],
    '0.1.33':['Klimaatgeschiedenis gebruikt een begrensde hoeveelheid geheugen, zodat langere periodes betrouwbaar laden.'],
    '0.1.32':['Namen van gevonden I²C-sensoren worden per node op de gateway bewaard en via de node-API beschikbaar gemaakt.'],
    '0.1.31':['Een io-rolluik blijft bedienbaar wanneer Somfy het ten onrechte tijdelijk als offline meldt; de Connexoon beslist of de opdracht uitvoerbaar is.'],
    '0.1.39':['De camera kan naast Reolink ook een lokale HTTP JPEG-snapshot ophalen, bijvoorbeeld van een telefoon met IP Webcam.'],
    '0.1.30':['Grote TLS-buffers worden in PSRAM geplaatst, zodat app- en Connexoon-verbindingen elkaar minder snel blokkeren.'],
    '0.1.29':['HTTPS-sessies geven eerder geheugen vrij voor Connexoon-opdrachten.','Na een schakelopdracht wordt de rolluikstatus later opgehaald; een tijdelijke uitleesfout krijgt sneller een nieuwe poging.'],
    '0.1.28':['Een tijdelijke HTTPS-verbindingsfout met de Connexoon krijgt één veilige retry.','Seriële diagnostiek toont of Somfy een rolluikopdracht heeft geaccepteerd.'],
    '0.1.27':['De stille Somfy-opdrachten worden ook herkend wanneer Connexoon één parameter meldt.','Een seriële diagnose kan de beschikbare stille Somfy-opdrachten veilig tonen.'],
    '0.1.26':['Geschikte io-rolluiken kunnen via Connexoon op stille snelheid bewegen.'],
    '0.1.25':['De beheerpagina kan zien wanneer een uitnodiging is gebruikt of verlopen, zodat de QR-code verdwijnt.'],
    '0.1.24':['Een gescande uitnodiging toont een koppelstatus in plaats van het handmatige codescherm.'],
    '0.1.23':['HTTPS geeft afgeronde verbindingen eerder vrij, zodat webbestanden bij het openen meer ruimte krijgen.'],
    '0.1.22':['Reolink-camera kan lokaal worden gekoppeld; beelden worden alleen op de camerapagina opgehaald.','Temperatuurgeschiedenis gebruikt de werkelijke meettijd van een ontvangen sample.'],
    '0.1.21':['Zoeken naar nodes kan direct worden geannuleerd.'],
    '0.1.20':['Connexoon leest het volledige apparatenoverzicht minder vaak uit.','Het inlogscherm kan de Hermesh-app openen om een uitnodiging te scannen.'],
    '0.1.19':['Grote Somfy-apparatenoverzichten worden in PSRAM verwerkt, met aparte meldingen voor te grote antwoorden en geheugentekort.'],
    '0.1.18':['Webbestanden blijven laadbaar als de browsersessie verloopt; de toegang tot gegevens blijft beveiligd.'],
    '0.1.17':['Versieaanduiding afgestemd op Hermesh Web 0.1.20.'],
    '0.1.16':['Rechtstreekse lokale Connexoon-koppeling met TLS-verificatie.','Rolluiken worden op de achtergrond uitgelezen en alleen ondersteunde opdrachten zijn beschikbaar.'],
    '0.1.15':['Beheertoegang kan via de fysieke USB-poort worden hersteld zonder de nodegegevens te wissen.'],
    '0.1.14':['Veilige controle op beschikbare gatewayupdates en optionele automatische installatie.','De TLS-identiteit wordt uit privéopslag geladen in plaats van uit openbare firmware.'],
    '0.1.13':['Versieoverzicht voor gateway, webinterface en Android-app bijgewerkt.'],
    '0.1.12':['Schakelopdrachten krijgen een eigen volgnummer.','De gateway onderscheidt wachten, bevestigd en geen bevestiging na de retries.'],
    '0.1.11':['Automatische omschakelingen van de houtkachelstand worden lokaal bewaard voor meldingen.']
  },
  web:{
    '0.1.54':['Camera-instellingen hebben een live MJPEG-optie; de videostream stopt zodra de camerapagina wordt verlaten.'],
    '0.1.53':['Camerainstellingen bieden een keuze tussen Reolink en overige IP-camera’s met een JPEG-beeld URL.'],
    '0.1.52':['Radio Rally: ontwijk verkeer op drie rijstroken, stuur met aanraking of pijltjestoetsen en verbeter je lokale record.'],
    '0.1.51':['Handmatige firmware- en webuploads zijn samengebracht onder Geavanceerd herstel.','De uploadknoppen hebben dezelfde Hermesh-opmaak.'],
    '0.1.50':['De indeling met 2, 3 of 4 kaarten staat nu in het ⋯-menu van de betreffende dashboardkaart.','Het kaartmenu toont de actieve keuzes duidelijker en groepeert de volgordeknoppen.'],
    '0.1.49':['Kies 2, 3 of 4 compacte dashboardkaarten en favorieten naast elkaar.','De stille rolluikknop gebruikt een vlak pictogram in de kleur van Stop.','Het verborgen spelmenu bevat nu ook Cijferjacht.'],
    '0.1.48':['Temperatuur en luchtvochtigheid blijven vloeiende lijnen bij minder frequente metingen; echte meetonderbrekingen zijn als gestippelde lijn zichtbaar.'],
    '0.1.47':['Grafieken voor 4, 12 en 24 uur gebruiken representatieve meetpunten uit de hele periode.','De webinterface kan vanuit Updates via wifi worden bijgewerkt.'],
    '0.1.46':['Gevonden I²C-sensoren kunnen een eigen naam krijgen. De naam verschijnt bij de klimaatkaart, geschiedenis, automatisering en thermostaatselectie.','De I²C-kaart heeft dezelfde transparantie als de input- en outputkaarten; naam en meetinterval zijn uitgelijnd en de favoriete klimaatkaart is compacter.'],
    '0.1.45':['Rolluikknoppen blijven beschikbaar wanneer Somfy tijdelijk offline meldt; de melding blijft zichtbaar bij het rolluik.'],
    '0.1.44':['Het versieoverzicht beschrijft de TLS-geheugenverbetering in de gateway.'],
    '0.1.43':['Een tijdelijk mislukte Connexoon-verversing toont dat de gateway opnieuw verbinding maakt.'],
    '0.1.42':['Een eerdere Connexoon-opdrachtfout blijft niet onbeperkt in de rolluikinstellingen staan.'],
    '0.1.41':['Bij Signaaljacht blijft de pagina achter het spel op zijn plaats.'],
    '0.1.40':['Geschikte io-rolluiken hebben een knop voor stille beweging naast Stop. De keuze geldt ook voor de favorietenkaart.'],
    '0.1.39':['De gatewaystatus staat onder de naam, met tijd en datum eronder.','De dashboardkeuzes voor Rolluiken en Camera hebben rechts uitgelijnde vinkjes.'],
    '0.1.38':['Een knop voor de eigen achtergrondfoto is direct zichtbaar in Weergave.','Een oudere app toont een duidelijke aanwijzing om galerijtoegang te krijgen.'],
    '0.1.37':['Beheertoegang wordt na een tijdelijke verbindingsfout opnieuw gecontroleerd.','Beheer toont duidelijk wanneer dit toestel geen hoofdbeheerder is.'],
    '0.1.36':['De fotoachtergrond opent de galerij rechtstreeks vanuit de Android-app.'],
    '0.1.35':['Weergave bevat nieuwe achtergrond- en transparantieopties, plus dashboardknoppen per toestel.','De I²C-kaart sluit aan op de input- en outputkaarten.','De gatewaynaam staat bij Systeem en logs.'],
    '0.1.34':['App-updates staan bij Systeem en logs → Updates.','App delen heeft twee gelijke knoppen, een bevestiging bij kopiëren en een QR-kaart die sluit bij aanraken.','Afmelden en installatie verwijderen staan samen in één beheerkaart.'],
    '0.1.33':['De APK-downloadlink is ook als scanbare QR-code te tonen.'],
    '0.1.32':['Beheer kan de nieuwste appversie controleren. Een nieuwere APK verschijnt ook als melding op het dashboard.'],
    '0.1.31':['Beheer heeft een directe APK-download en een knop om de downloadlink te kopiëren.','De Beheer-pagina heeft compactere toestelregels en gelijkgetrokken marges.'],
    '0.1.30':['Rolluikfavorieten hebben de Stop-knop linksonder en de schakelaar rechts, met meer ruimte voor de naam.','Lang indrukken en slepen van de vijf dashboardknoppen werkt op telefoons; een korte tik opent de pagina.'],
    '0.1.29':['Temperatuur en luchtvochtigheid tonen bij aanraken de exacte meting en tijd.','De vijf dashboardknoppen zijn op telefoons betrouwbaarder te verplaatsen door lang indrukken en slepen.','Rolluikfavorieten hebben een schakelaar die vanuit het midden omhoog of omlaag beweegt en een aparte stopknop.'],
    '0.1.28':['Een gebruikte uitnodigings-QR verdwijnt automatisch uit Beheer.','Uiterlijkopties blijven op een 360-pixel scherm in twee kolommen staan.','Afmelden heeft een rode rand.'],
    '0.1.27':['Uitnodigings-QR-codes bevatten het gatewayadres zodat de app sneller kan koppelen.'],
    '0.1.26':['Een gemist stylesheet wordt automatisch opnieuw geladen.','Temperatuur en luchtvochtigheid worden als vloeiende lijnen getekend; onderbrekingen blijven zichtbaar.'],
    '0.1.25':['Dashboard start met minder gelijktijdige HTTPS-verzoeken.','Vijf navigatieknoppen kunnen per toestel met lang indrukken worden verplaatst.','Een Reolink-camera heeft een eigen pagina met instellingen en beeld.'],
    '0.1.24':['Favorietenkaart gebruikt hetzelfde transparante kaartmenu als de andere kaarten.','De gatewaystatus krijgt bij het openen voorrang en reageert sneller op een trage verbinding.','Koppelverzoeken staan in de zoekkaart en het zoeken kan worden geannuleerd.'],
    '0.1.23':['Rolluikkaarten zijn compacter, kunnen per toestel worden versleept en werken ook als favoriet op het dashboard.','De Connexoon-instellingen staan achter de driepuntsknop.','Nodegegevens worden met minder gelijktijdige verzoeken ververst.','Afmelden vraagt een bevestiging met vijf seconden wachttijd.'],
    '0.1.22':['Versieoverzicht aangevuld met de Connexoon-geheugenverbetering.'],
    '0.1.21':['De pagina kan na een verlopen aanmelding de opmaak laden en naar het inlogscherm gaan.'],
    '0.1.20':['Homepage heeft compacte navigatieknoppen.','Gatewaystatus en de melding over tijdelijk ontbrekende nodegegevens staan samen zonder overlap.','De aparte instelling voor houtkachelmeldingen is uit het scherm gehaald.'],
    '0.1.19':['Rolluikpagina kan de Connexoon rechtstreeks koppelen en gevonden rolluiken bedienen.','Verbindingsgegevens zijn alleen voor de beheerder zichtbaar; het token wordt na opslaan niet teruggestuurd.'],
    '0.1.18':['De wijzigingen van een versie verschijnen direct onder de aangeklikte versiekaart.','Systeem en logs heeft aparte pagina’s voor versies en updates.','Beheer heeft toegang per browser, afmelden en installatie wissen.','Houtkachelmeldingen staan bij Thermostaten.'],
    '0.1.17':['Updatebeschikbaarheid en voortgang bij Systeem en logs.','Een melding verschijnt wanneer nieuwere gatewayfirmware klaarstaat.','Nieuwe node-IO’s beginnen uitgeschakeld; nodeonderdelen openen ingeklapt.'],
    '0.1.16':['Tik op een Hermesh-versie om de wijzigingen van die versie te bekijken.','Eerdere vastgelegde versies zijn in hetzelfde overzicht te kiezen.'],
    '0.1.15':['Schakelopdrachten tonen Schakelt…, Bevestigd of Niet bevestigd op basis van het nodeantwoord.'],
    '0.1.14':['Systeem en logs toont versie- en opslaggegevens en de instelling voor houtkachelmeldingen.']
  },
  android:{
    '0.1.28':['De kaartenwidget heeft een instelbare indeling met 2, 3 of 4 kaarten per rij.'],
    '0.1.27':['De kaartenwidget toont de ingestelde naam van een AHT10-sensor.'],
    '0.1.26':['De kaartenwidget ondersteunt maximaal 24 kaarten met bladermogelijkheid, versleepbare selectie en de appstijl.'],
    '0.1.25':['De kaartenwidget ondersteunt uitgangen, rolluiken, klimaat en analoge ingangen.'],
    '0.1.24':['App-updates starten direct als download op het toestel.','Een foto uit de galerij kan als achtergrond worden gekozen.'],
    '0.1.23':['De app kan het openbare versiebestand ophalen voor een melding over een nieuwe APK.'],
    '0.1.22':['De APK-download vanuit Beheer opent de systeembrowser op Android.'],
    '0.1.21':['De QR-scanner draait mee met een rechtop gehouden telefoon.','Na scannen controleert de app direct het gatewayadres uit de QR-code.'],
    '0.1.20':['De ontbrekende AndroidX-bibliotheek voor de QR-camera is aan de APK toegevoegd.'],
    '0.1.19':['De QR-scanner opent zonder de Android-vlag die terugkeer met scanresultaat blokkeerde.','De app vraagt eerst cameratoegang en toont een melding als openen mislukt.','Bij het openen van de scanner pauzeert de app zonder onnodige WebView-cookieopslag.'],
    '0.1.18':['Uitnodigingen kunnen rechtstreeks met de camera in de Hermesh-app worden gescand.'],
    '0.1.17':['De achtergrond van het opstartplaatje, de lege ruimte eromheen en de systeembalken hebben nu dezelfde donkere kleur.'],
    '0.1.16':['De radiogolven in het opstartscherm bewegen op halve snelheid.','De drie lichtpunten lichten op wanneer een ring ze passeert.'],
    '0.1.15':['Een 2×2 widget voor maximaal vier favoriete schakelaars.','De widget toont bevestiging van de node en ondersteunt pulsuitgangen.'],
    '0.1.14':['Het opstartlogo heeft een zachte gloed en bewegende radiogolven.'],
    '0.1.13':['Lokale houtkachelmeldingen met controle ongeveer elke 15 minuten.']
  }
};
const releaseTitles={gateway:'Gatewayfirmware',web:'Webinterface',android:'Android-app'};
let openReleaseComponent='',selectedReleaseVersion='';
function versionButton(component,version,label) {
  if(!version) return `<strong>${esc(label)}</strong>`;
  return `<button type="button" class="version-link" data-version-component="${component}" data-version="${esc(version)}" aria-controls="version-notes-${component}" aria-expanded="${openReleaseComponent===component}">${esc(label)} <span aria-hidden="true">▾</span></button>${versionNotesPanel(component,version)}`;
}
function versionNotesPanel(component,installedVersion) {
  if(openReleaseComponent!==component) return '';
  const known=Object.keys(releaseNotes[component]||{}).sort((a,b)=>b.localeCompare(a,undefined,{numeric:true}));
  const versions=[...new Set([installedVersion,...known])];
  const notes=releaseNotes[component]?.[selectedReleaseVersion];
  return `<section id="version-notes-${component}" class="version-notes" aria-label="Wijzigingen ${esc(releaseTitles[component])}">
    <div class="version-notes-header"><h3>Wijzigingen</h3><button type="button" data-version-close aria-label="Wijzigingen sluiten">Sluiten</button></div>
    <label for="version-notes-select-${component}">Versie</label>
    <select id="version-notes-select-${component}" data-version-select>${versions.map(item=>`<option value="${esc(item)}"${item===selectedReleaseVersion?' selected':''}>${esc(item)}${item===installedVersion?' · geïnstalleerd':''}</option>`).join('')}</select>
    <ul data-version-list>${notes?.length?notes.map(note=>`<li>${esc(note)}</li>`).join(''):'<li>Voor deze versie is geen wijzigingslijst vastgelegd.</li>'}</ul>
  </section>`;
}
function renderReleaseNotes() {
  const notes=releaseNotes[openReleaseComponent]?.[selectedReleaseVersion];
  const list=$('system-info').querySelector('[data-version-list]');
  if(list) setHTML(list,notes?.length?notes.map(note=>`<li>${esc(note)}</li>`).join(''):'<li>Voor deze versie is geen wijzigingslijst vastgelegd.</li>');
}
function closeReleaseNotes() {
  openReleaseComponent=''; selectedReleaseVersion='';
  if(latestSystemInfo) renderSystemInfo(latestSystemInfo,true);
}
function showReleaseNotes(component,version) {
  if(!releaseNotes[component]) return;
  if(openReleaseComponent===component) { closeReleaseNotes(); return; }
  openReleaseComponent=component; selectedReleaseVersion=version;
  if(latestSystemInfo) renderSystemInfo(latestSystemInfo,true);
}
$('system-info').addEventListener('click',event=>{
  if(event.target.closest('[data-version-close]')) { closeReleaseNotes(); return; }
  const button=event.target.closest('[data-version-component]');
  if(button) showReleaseNotes(button.dataset.versionComponent,button.dataset.version);
});
$('system-info').addEventListener('change',event=>{
  if(!event.target.matches('[data-version-select]')) return;
  selectedReleaseVersion=event.target.value; renderReleaseNotes();
});
function renderSystemInfo(info,force=false) {
  latestSystemInfo=info;
  // Keep the open version picker in place while periodic system polling runs.
  if(!force && openReleaseComponent && $('system-info').querySelector('[data-version-list]')) return;
  if(!info) { $('system-info').innerHTML='<p>Systeemgegevens niet beschikbaar.</p>'; return; }
  const app=info.app||{}, fs=info.filesystem||{}, chip=info.chip||{}, nvs=info.nvs||{};
  const progress=(used,total)=>Number(total)>0?`<progress max="${Number(total)}" value="${Math.min(Number(used)||0,Number(total))}"></progress>`:'';
  const items=[
    `<div class="system-info-item"><small>Gatewayfirmware</small>${versionButton('gateway',info.firmwareVersion,'Hermesh '+(info.firmwareVersion||'onbekend'))}<small>Build ${esc(info.build||'onbekend')}</small></div>`,
    `<div class="system-info-item"><small>Webinterface</small>${versionButton('web',WEB_UI_VERSION,'Hermesh Web '+WEB_UI_VERSION)}<small>${info.webVersion===WEB_UI_VERSION?'Gateway en webbestanden gelijk':`Gatewayfirmware meldt Web ${esc(info.webVersion||'onbekend')}`}</small></div>`,
    `<div class="system-info-item"><small>ESP32-software</small><strong>${esc(chip.model||'onbekend')} · revisie ${esc(chip.revision??'—')}</strong><small>Arduino-ESP32 ${esc(chip.arduinoCore||'onbekend')} · ESP-IDF ${esc(chip.sdk||'onbekend')}</small></div>`,
    `<div class="system-info-item"><small>Flash totaal</small><strong>${formatBytes(chip.flashBytes)}</strong><small>Fysieke flashchip</small></div>`,
    `<div class="system-info-item"><small>Actieve firmwarepartitie</small><strong>${esc(app.activeLabel||'onbekend')} · ${formatBytes(app.usedBytes)} / ${formatBytes(app.activeSlotBytes)}</strong><small>${formatBytes(Math.max(0,(Number(app.activeSlotBytes)||0)-(Number(app.usedBytes)||0)))} vrij · offset ${formatBytes(app.activeOffset)}</small>${progress(app.usedBytes,app.activeSlotBytes)}</div>`,
    `<div class="system-info-item"><small>OTA-doelpartitie</small><strong>${esc(app.targetLabel||'onbekend')} · ${formatBytes(app.targetBytes)}</strong><small>Ruimte voor volgende firmware-upload</small></div>`,
    `<div class="system-info-item"><small>${esc(fs.name||'Bestandssysteem')}</small><strong>${formatBytes(fs.usedBytes)} / ${formatBytes(fs.totalBytes)}</strong><small>${formatBytes(Math.max(0,(Number(fs.totalBytes)||0)-(Number(fs.usedBytes)||0)))} vrij</small>${progress(fs.usedBytes,fs.totalBytes)}</div>`,
    `<div class="system-info-item"><small>NVS instellingenopslag</small><strong>${nvs.available?`${Number(nvs.usedEntries)||0} / ${Number(nvs.totalEntries)||0} entries gebruikt`:'Niet beschikbaar'}</strong><small>Partitie ${formatBytes(nvs.partitionBytes)} · ${Number(nvs.freeEntries)||0} vrije entries</small></div>`
  ];
  if(androidAppVersion || navigator.userAgent.includes('HermeshDailyNotifications')) {
    items.splice(2,0,`<div class="system-info-item"><small>Android-app</small>${versionButton('android',androidAppVersion,androidAppVersion?'Hermesh '+androidAppVersion:'Versie niet doorgegeven')}<small>Geïnstalleerde APK op dit toestel</small></div>`);
  }
  setHTML($('system-info'),items.join(''));
}
function renderUpdateStatus(info) {
  latestUpdateStatus=info;
  if(!info) return;
  const banner=$('update-banner');
  banner.hidden=!info.available || info.phase==='restarting';
  if(info.available) banner.textContent=`Gatewayupdate ${info.availableVersion} beschikbaar →`;
  const labels={idle:'Wachten op controle',checking:'Updates controleren…',current:'Gatewayfirmware is actueel',
    available:`Versie ${info.availableVersion} is beschikbaar`,downloading:`Firmware downloaden… ${info.progress||0}%`,
    restarting:'Firmware gecontroleerd; gateway start opnieuw',error:`Updatecontrole mislukt: ${info.error||'onbekende fout'}`};
  let message=labels[info.phase]||'Updatestatus onbekend';
  if(info.available && info.autoInstall && !info.autoReady && !info.busy)
    message+=' · automatisch wachten op online nodes met alle uitgangen uit';
  if(info.lastChecked && info.phase!=='checking' && info.phase!=='downloading')
    message+=` · gecontroleerd ${new Date(info.lastChecked*1000).toLocaleString('nl-NL')}`;
  $('remote-update-state').textContent=message;
  const progress=$('remote-update-progress');
  progress.hidden=info.phase!=='downloading';progress.value=Number(info.progress)||0;
  $('remote-update-check').disabled=!!info.busy || info.phase==='restarting';
  $('remote-update-install').hidden=!info.available;
  $('remote-update-install').disabled=!!info.busy || info.phase==='restarting';
  const auto=$('remote-update-auto');
  if(!auto.dataset.saving)auto.checked=!!info.autoInstall;
}
$('remote-update-check').addEventListener('click',async()=>{
  try {await request('/api/update/check',{});renderUpdateStatus({...latestUpdateStatus,phase:'checking',busy:true});}
  catch(error) {notice('Updatecontrole: '+error.message,true);}
});
$('remote-update-install').addEventListener('click',async()=>{
  try {await request('/api/update/install',{});renderUpdateStatus({...latestUpdateStatus,phase:'checking',busy:true});}
  catch(error) {notice('Update installeren: '+error.message,true);}
});
$('remote-update-auto').addEventListener('change',async event=>{
  const input=event.currentTarget,previous=!!latestUpdateStatus?.autoInstall;
  input.dataset.saving='1';input.disabled=true;
  try {await request('/api/update/auto',{enabled:input.checked?'1':'0'});if(latestUpdateStatus)latestUpdateStatus.autoInstall=input.checked;}
  catch(error) {input.checked=previous;notice('Automatische updates: '+error.message,true);}
  finally {delete input.dataset.saving;input.disabled=false;}
});
const reportDate=new Intl.DateTimeFormat('nl-NL',{dateStyle:'medium',timeStyle:'short',timeZone:'Europe/Amsterdam'});
const formatReportDate=stamp=>reportDate.format(new Date(stamp*1000));
async function loadDailyReport() {
  if(!gatewaySettings.installationId) return;
  const sequence=++dailyRequest;
  try {
    const data=await request('/api/reports/daily'+(dailySelected?'?end='+dailySelected:''));
    if(sequence!==dailyRequest) return;
    const dates=(data.available||[]).filter(Number.isInteger).sort((a,b)=>b-a);
    if(dailySelected && !dates.includes(dailySelected)) {
      dailySelected=0;
      return loadDailyReport();
    }
    $('daily-report-picker').hidden=!dates.length;
    setHTML($('daily-report-date'),dates.map(stamp=>`<option value="${stamp}">${esc(formatReportDate(stamp))}</option>`).join(''));
    $('daily-report-date').value=String(dailySelected||data.latest);
    const el=$('daily-report'), report=data.report;
    if(!report) {
      setHTML(el,'<p>Het eerste rapport verschijnt om 05:00 zodra de gateway meetgegevens heeft.</p>');
      return;
    }
    const percent=Math.max(0,Math.min(100,Math.round(Number(report.coveredSeconds)/864)));
    const rows=(report.nodes||[]).map(n=>`<li><strong>${esc(n.name||'Node '+n.id)}</strong>
      <span>LoRa: ${Number(n.linkDown)} uitgevallen · ${Number(n.linkUp)} hersteld</span>
      <span>AHT10: ${Number(n.sensorDown)} uitgevallen · ${Number(n.sensorUp)} hersteld</span>
      ${n.linkUnavailable?'<small>Node niet bereikbaar bij het opstellen.</small>':
        n.sensorUnavailable?'<small>Sensor niet beschikbaar bij het opstellen.</small>':''}</li>`).join('');
    setHTML(el,`<p>${esc(formatReportDate(report.start))} tot ${esc(formatReportDate(report.end))}</p>
      <p>Meetdekking: <strong>${percent}%</strong>. Uitval kan ontbreken wanneer de gateway niet kon meten.</p>
      <p>Gatewaywifi: <strong>${Number(report.wifiDown)}</strong> uitgevallen · ${Number(report.wifiUp)} hersteld</p>
      ${rows?`<ul class="daily-report-nodes">${rows}</ul>`:'<p>Geen gekoppelde nodes in deze periode.</p>'}`);
  } catch(_) {
    if(sequence===dailyRequest) $('daily-report').textContent='Rapport niet bereikbaar.';
  }
}
$('daily-report-date').addEventListener('change',()=>{
  dailySelected=Number($('daily-report-date').value);
  loadDailyReport();
});
async function checkDailyReport() {
  if(!gatewaySettings.installationId || document.hidden) return;
  try {
    const data=await request('/api/reports/daily?summary=1');
    if(data.latest && data.latest>Number(readPreference(dailySeenKey)||0)) {
      if(writePreference(dailySeenKey,data.latest)) gatewayFeedback('Nieuw 24-uursrapport staat klaar bij Systeem en logs');
    }
    if(location.hash==='#system' && !dailySelected) loadDailyReport();
  } catch(_) {}
}
setInterval(checkDailyReport,60000);
$('daily-notification-option').hidden=!navigator.userAgent.includes('HermeshDailyNotifications');

const resetDialog=document.createElement('dialog');
resetDialog.className='card-options-dialog';
document.body.append(resetDialog);
let resetTimer=0, resetSending=false;
resetDialog.addEventListener('close',()=>clearInterval(resetTimer));
resetDialog.addEventListener('cancel',e=>{ if(resetSending) e.preventDefault(); });
$('install-reset-open').addEventListener('click',()=>{
  if(!isAdmin || resetDialog.open) return;
  resetDialog.innerHTML=`<h2>Hele installatie verwijderen?</h2>
    <p>De gateway wordt teruggezet naar de eerste installatie. Deze actie is definitief.</p>
    <button type="button" data-reset-cancel>Annuleren</button>
    <button type="button" class="danger-button" data-reset-prepare>Verder</button>
    <p data-reset-status role="status"></p>`;
  resetDialog.showModal();
});
resetDialog.addEventListener('click',async e=>{
  const button=e.target.closest('button');
  if(!button || resetSending) return;
  if(button.hasAttribute('data-reset-cancel')) { resetDialog.close(); return; }
  if(!button.hasAttribute('data-reset-prepare')) return;
  const status=resetDialog.querySelector('[data-reset-status]');
  button.disabled=true;
  try {
    const challenge=await request('/api/install/reset/prepare',{});
    if(!resetDialog.open || !button.isConnected) return;
    status.textContent='Bevestig hieronder om de installatie definitief te verwijderen.';
    button.textContent='Definitief verwijderen';
    const wait=Math.max(5,Number(challenge.waitSeconds)||5);
    const unlock=performance.now()+wait*1000;
    const countdown=()=>{
      const left=Math.max(0,Math.ceil((unlock-performance.now())/1000));
      button.textContent=left?`Definitief verwijderen (${left})`:'Definitief verwijderen';
      button.disabled=left>0;
      if(!left) clearInterval(resetTimer);
    };
    button.removeAttribute('data-reset-prepare');
    resetTimer=setInterval(countdown,150);
    countdown();
    button.addEventListener('click',async()=>{
      if(resetSending || performance.now()<unlock) return;
      resetSending=true;
      button.disabled=true;
      status.textContent='Reset wordt gestart…';
      try {
        await request('/api/install/reset/confirm',{token:challenge.token});
        clearInstallationPreferences();
        status.textContent='De gateway ontkoppelt bereikbare nodes en start opnieuw. Open daarna Nieuwe installatie instellen in de Hermesh-app.';
      } catch(error) {
        status.textContent=error.message+' Sluit dit venster en begin opnieuw.';
        resetSending=false;
      }
    });
  } catch(error) {
    status.textContent=error.message;
    button.disabled=false;
  }
});
function updateHistoryTitle() {
  const node=lastNodes.find(n=>Number(n.nodeId)===historyNode);
  $('history-title').textContent=node ? 'Klimaat · '+sensorTitle(node) : 'Klimaatgeschiedenis';
}
function updateHistoryRange() {
  for(const button of $('history-range').querySelectorAll('[data-hours]'))
    button.setAttribute('aria-pressed',String(Number(button.dataset.hours)===historyHours));
}
function drawChart(target, data, kind) {
  const el=$(target), points=data.points || [];
  if(!points.length) { historySelections[kind]=null; el.innerHTML='<p>Nog geen metingen in deze periode.</p>'; return; }
  const width=Math.max(300,Math.round(el.clientWidth||500)), height=220;
  const left=48, right=width-12, top=14, bottom=height-45;
  const end=data.now, start=end-historyHours*3600;
  const values=points.map(p=>kind==='humidity'?p[2]/10:(settings.tempUnit==='F'?p[1]/10*9/5+32:p[1]/10));
  let low=0, high=100;
  if(kind==='temperature') {
    low=Math.floor(Math.min(...values)-1);
    high=Math.ceil(Math.max(...values)+1);
  }
  const x=t=>left+(Math.max(start,Math.min(end,t))-start)/(end-start)*(right-left);
  const y=v=>bottom-(v-low)/(high-low)*(bottom-top);
  const fmt=v=>v.toLocaleString('nl-NL',{maximumFractionDigits:1});
  let grid='', line='', gaps='', dots='';
  for(let i=0;i<=4;i++) {
    const v=low+(high-low)*i/4, yy=y(v);
    grid+=`<line class="chart-grid" x1="${left}" y1="${yy}" x2="${right}" y2="${yy}"/><text class="chart-label" x="${left-7}" y="${yy+4}" text-anchor="end">${fmt(v)}</text>`;
  }
  const ticks=width<480?2:4;
  for(let i=0;i<=ticks;i++) {
    const t=start+(end-start)*i/ticks, date=new Date(t*1000), xx=x(t);
    const anchor=i===0?'start':i===ticks?'end':'middle';
    const time=date.toLocaleTimeString('nl-NL',{hour:'2-digit',minute:'2-digit'});
    const day=historyHours>=12?date.toLocaleDateString('nl-NL',{day:'2-digit',month:'2-digit'}):'';
    grid+=`<text class="chart-label" x="${xx}" y="${bottom+19}" text-anchor="${anchor}">${time}${day?`<tspan x="${xx}" dy="15">${day}</tspan>`:''}</text>`;
  }
  const runs=[];
  let run=[];
  const intervals=[];
  for(let i=1;i<points.length;i++) {
    const gap=points[i][0]-points[i-1][0];
    if(gap>0) intervals.push(gap);
  }
  intervals.sort((a,b)=>a-b);
  // Een enkele lange uitval mag niet als normaal meetritme meetellen.
  const typicalGap=intervals.length?Math.min(intervals[Math.floor(intervals.length/2)],900):0;
  const maxGap=Math.max(60,Math.max(Number(data.intervalSeconds)||0,Number(data.plotIntervalSeconds)||0,typicalGap)*3);
  for(let i=0;i<points.length;i++) {
    const t=points[i][0];
    if(run.length && t-run[run.length-1].t>maxGap) { runs.push(run); run=[]; }
    run.push({t,x:x(t),y:y(values[i])});
  }
  if(run.length) runs.push(run);
  const number=v=>v.toFixed(1);
  for(let segmentIndex=0;segmentIndex<runs.length;segmentIndex++) {
    const segment=runs[segmentIndex];
    if(segmentIndex) {
      const previousRun=runs[segmentIndex-1];
      const previous=previousRun[previousRun.length-1], next=segment[0];
      gaps+=`M${number(previous.x)} ${number(previous.y)} L${number(next.x)} ${number(next.y)} `;
    }
    if(segment.length===1) {
      if(points.length===1) dots+=`<circle class="chart-dot" cx="${number(segment[0].x)}" cy="${number(segment[0].y)}" r="3.5"/>`;
      continue;
    }
    line+=`M${number(segment[0].x)} ${number(segment[0].y)} `;
    for(let i=1;i<segment.length;i++) {
      const a=segment[i-1], b=segment[i], before=segment[Math.max(0,i-2)], after=segment[Math.min(segment.length-1,i+1)];
      const dx=b.x-a.x;
      if(dx<=0) continue;
      const slopeA=(b.y-before.y)/Math.max(b.x-before.x,0.01);
      const slopeB=(after.y-a.y)/Math.max(after.x-a.x,0.01);
      const lo=Math.min(a.y,b.y), hi=Math.max(a.y,b.y);
      const c1=Math.max(lo,Math.min(hi,a.y+slopeA*dx/3));
      const c2=Math.max(lo,Math.min(hi,b.y-slopeB*dx/3));
      line+=`C${number(a.x+dx/3)} ${number(c1)} ${number(b.x-dx/3)} ${number(c2)} ${number(b.x)} ${number(b.y)} `;
    }
  }
  const unit=kind==='humidity'?'%':'°'+settings.tempUnit;
  const label=kind==='humidity'?'Luchtvochtigheid':'Temperatuur';
  el.innerHTML=`<div class="chart-readout" role="status" hidden></div>
    <svg viewBox="0 0 ${width} ${height}" role="slider" tabindex="0" aria-label="${label}: meetpunt kiezen"
      aria-valuemin="0" aria-valuemax="${points.length-1}" aria-valuenow="0" aria-valuetext="Gebruik de pijltjestoetsen om een meting te kiezen"
      class="chart-${kind}">${grid}<path class="chart-line chart-gap-line" d="${gaps}"/><path class="chart-line" d="${line}"/>${dots}
      <line class="chart-cursor" y1="${top}" y2="${bottom}" hidden/><circle class="chart-cursor-dot" r="6" hidden/></svg>
    <small class="chart-hint">Tik of sleep over de grafiek voor waarde en tijdstip.</small>`;
  const svg=el.querySelector('svg'), cursor=el.querySelector('.chart-cursor');
  const marker=el.querySelector('.chart-cursor-dot'), readout=el.querySelector('.chart-readout');
  const samples=points.map((point,i)=>({time:point[0],value:values[i],x:x(point[0]),y:y(values[i])}));
  let selectedIndex=-1, dragging=null;
  const nearestIndex=time=>{
    let lo=0, hi=samples.length;
    while(lo<hi) {const mid=(lo+hi)>>1;if(samples[mid].time<time)lo=mid+1;else hi=mid;}
    if(lo===0) return 0;
    if(lo===samples.length) return lo-1;
    return time-samples[lo-1].time<=samples[lo].time-time?lo-1:lo;
  };
  const show=index=>{
    selectedIndex=Math.max(0,Math.min(samples.length-1,index));
    const sample=samples[selectedIndex];
    historySelections[kind]=sample.time;
    cursor.removeAttribute('hidden'); marker.removeAttribute('hidden'); readout.hidden=false;
    cursor.setAttribute('x1',sample.x); cursor.setAttribute('x2',sample.x);
    marker.setAttribute('cx',sample.x); marker.setAttribute('cy',sample.y);
    const value=sample.value.toLocaleString('nl-NL',{minimumFractionDigits:1,maximumFractionDigits:1})+' '+unit;
    const time=new Date(sample.time*1000).toLocaleString('nl-NL',{day:'numeric',month:'short',hour:'2-digit',minute:'2-digit',second:'2-digit'});
    readout.textContent=`${value} · ${time}`;
    readout.style.left=`${Math.max(80,Math.min(el.clientWidth-80,sample.x))}px`;
    svg.setAttribute('aria-valuenow',String(selectedIndex));
    svg.setAttribute('aria-valuetext',`${value}, ${time}`);
  };
  const chooseAt=clientX=>{
    const rect=svg.getBoundingClientRect();
    if(!rect.width) return;
    const svgX=(clientX-rect.left)*width/rect.width;
    const time=start+(svgX-left)/(right-left)*(end-start);
    show(nearestIndex(time));
  };
  svg.addEventListener('pointerdown',event=>{
    if(event.button!==0) return;
    dragging=event.pointerId; svg.setPointerCapture(event.pointerId);
    chooseAt(event.clientX);
  });
  svg.addEventListener('pointermove',event=>{
    if(event.pointerType==='mouse' || dragging===event.pointerId) chooseAt(event.clientX);
  });
  for(const type of ['pointerup','pointercancel']) svg.addEventListener(type,event=>{
    if(dragging===event.pointerId) dragging=null;
  });
  svg.addEventListener('keydown',event=>{
    if(!['ArrowLeft','ArrowRight','Home','End'].includes(event.key)) return;
    event.preventDefault();
    if(event.key==='Home') show(0);
    else if(event.key==='End') show(samples.length-1);
    else show((selectedIndex<0?0:selectedIndex)+(event.key==='ArrowRight'?1:-1));
  });
  if(historySelections[kind]!==null) show(nearestIndex(historySelections[kind]));
}
function drawHistory() {
  if(!historyData || historyNode===null) return;
  drawChart('temperature-chart',historyData,'temperature');
  drawChart('humidity-chart',historyData,'humidity');
}
function formatHistoryInterval(seconds) {
  const value=Number(seconds);
  if(!Number.isInteger(value)||value<1) return 'onbekend';
  if(value<60) return `${value} ${value===1?'seconde':'seconden'}`;
  if(value%3600===0) return `${value/3600} uur`;
  if(value%60===0) {
    const minutes=value/60;
    return `${minutes} ${minutes===1?'minuut':'minuten'}`;
  }
  const minutes=Math.floor(value/60), remainder=value%60;
  return `${minutes} min ${remainder} sec`;
}
async function loadClimateHistory() {
  if(historyNode===null) return;
  const id=historyNode, hours=historyHours, sequence=++historyRequest;
  updateHistoryTitle();
  $('history-status').textContent='Geschiedenis laden…';
  try {
    const data=await request('/api/climate/history?nodeId='+id+'&hours='+hours);
    if(sequence!==historyRequest || id!==historyNode) return;
    historyData=data; drawHistory();
    $('history-status').textContent=data.points.length
      ? `${data.points.length} meetpunten · ingesteld meetinterval ${formatHistoryInterval(data.intervalSeconds)} · bijgewerkt ${new Date(data.now*1000).toLocaleTimeString('nl-NL',{hour:'2-digit',minute:'2-digit'})}`
      : 'Nog geen opgeslagen metingen voor deze periode.';
  } catch(error) {
    if(sequence!==historyRequest || id!==historyNode) return;
    historyData=null;
    $('temperature-chart').innerHTML=''; $('humidity-chart').innerHTML='';
    $('history-status').textContent=error.message==='HTTP 503'?'Geschiedenis tijdelijk niet beschikbaar. Controleer de gatewaytijd.':'Geschiedenis kon niet worden geladen.';
  }
}
$('history-range').addEventListener('click',e=>{
  const button=e.target.closest('[data-hours]');
  if(!button) return;
  historyHours=Number(button.dataset.hours);
  try { localStorage.setItem('hermeshClimateHours',String(historyHours)); } catch(_) {}
  historySelections.temperature=null; historySelections.humidity=null;
  historyData=null;
  $('temperature-chart').innerHTML=''; $('humidity-chart').innerHTML='';
  updateHistoryRange(); loadClimateHistory();
});
let chartResizeTimer;
window.addEventListener('resize',()=>{clearTimeout(chartResizeTimer); chartResizeTimer=setTimeout(drawHistory,150);});
setInterval(()=>{if(historyNode!==null) loadClimateHistory();},60000);

function dashboardCards() { return Array.from($('dashboard').querySelectorAll('.dashboard-card')); }
async function loadDashboardLayout() {
  if(dashboardReady || dashboardLoading || legacyDashboard) return;
  const saved=readPreference(dashboardKey);
  if(Array.isArray(saved?.cards) && Array.isArray(saved?.favorites)) {
    dashboardLayout=saved.cards.filter(c=>c && typeof c.id==='string' && isDashboardCard(c.id) && [1,2].includes(c.span));
    favoriteOrder=[...new Set(saved.favorites.filter(id=>typeof id==='string' && (isIoFavorite(id) || isGroupFavorite(id) || isShutterFavorite(id))))];
    finishDashboardLoad();
    return;
  }
  dashboardLoading=true;
  try {
    const data=await request('/api/dashboard/layout');
    legacyDashboard=Array.isArray(data.cards)?data.cards.filter(c=>c && typeof c.id==='string' && [1,2].includes(c.span)):[];
    importLegacyDashboard();
  } catch(_) {
    $('dashboard-save-status').textContent='Dashboardindeling kon niet worden geladen.';
  } finally { dashboardLoading=false; }
}
function finishDashboardLoad() {
  dashboardReady=true;
  let migrated=false;
  const legacyShutters=readPreference(shutterFavoriteKey);
  for(const url of Array.isArray(legacyShutters)?legacyShutters:[]) {
    if(typeof url!=='string') continue;
    const id=shutterFavoriteId(url);
    if(!favoriteOrder.includes(id)) { favoriteOrder.push(id); migrated=true; }
  }
  if(migrated) storeDashboard();
  $('dashboard-save-status').textContent='';
  renderNodes(lastNodes);
  renderDashboard(lastNodes);
  if(favoriteOrder.some(isGroupFavorite)) loadFavoriteGroups();
  if(shuttersData) renderShutters(shuttersData);
  if(shutterFavorites().length) loadShutters();
}
function importLegacyDashboard() {
  if(!legacyDashboard || !nodesFresh || dashboardReady) return;
  const sharedFavorites=new Set();
  for(const node of lastNodes) for(let slot=0;slot<8;slot++) {
    if(bit(node.favoriteMask,slot)) sharedFavorites.add(favoriteId(node.nodeId,slot));
  }
  favoriteOrder=[...new Set([
    ...legacyDashboard.map(c=>c.id).filter(id=>sharedFavorites.has(id) || isGroupFavorite(id)),
    ...sharedFavorites
  ])];
  dashboardLayout=[];
  for(const card of legacyDashboard) {
    if(isIoFavorite(card.id) || isGroupFavorite(card.id)) {
      if(favoriteOrder.length && !dashboardLayout.some(c=>c.id==='favorites')) {
        dashboardLayout.push({id:'favorites',span:card.span});
      }
    } else if(isDashboardCard(card.id)) {
      dashboardLayout.push({id:card.id,span:card.span});
    }
  }
  if(legacyDashboard.some(c=>c.id==='status')) {
    for(const node of lastNodes) {
      const hasClimate=(node.i2cAddresses||[]).includes(0x38) || (node.temperatureC!=null && node.humidity!=null);
      if(hasClimate && !climateIsFavorite(node.nodeId)) dashboardLayout.push({id:'climate-'+node.nodeId,span:1});
    }
  }
  legacyDashboard=null;
  finishDashboardLoad();
  if(!storeDashboard()) $('dashboard-save-status').textContent='Dit toestel kan de dashboardindeling niet opslaan.';
}
function renderFavoriteOrder(el) {
  const entries=favoriteEntries(lastNodes);
  const ids=favoriteOrder.filter(id=>entries.has(id));
  el.innerHTML='<small>Volgorde favorieten</small>'+ids.map((id,i)=>{
    const {n,slot,g,shutter}=entries.get(id);
    return `<div class="favorite-order-row"><span>${shutter?esc(shutter.label||'Rolluik'):g?esc(g.name):name(n,slot)}</span>
      <button type="button" data-favorite-move="${id}" data-direction="-1" aria-label="Favoriet eerder" ${i===0?'disabled':''}>↑</button>
      <button type="button" data-favorite-move="${id}" data-direction="1" aria-label="Favoriet later" ${i===ids.length-1?'disabled':''}>↓</button></div>`;
  }).join('');
}
function captureDashboardLayout() {
  const visible=dashboardCards().map(c=>({id:c.dataset.card,span:Number(c.dataset.span)||1}));
  const ids=new Set(visible.map(c=>c.id));
  dashboardLayout=[...visible,...dashboardLayout.filter(c=>!ids.has(c.id))];
}
function storeDashboard() {
  return writePreference(dashboardKey,{cards:dashboardLayout,favorites:favoriteOrder});
}
function saveDashboardLayout() {
  captureDashboardLayout();
  dashboardDirty=!storeDashboard();
  gatewayFeedback(dashboardDirty?'Indeling niet opgeslagen · open kaartopties om opnieuw te proberen':'Indeling opgeslagen op dit toestel',dashboardDirty);
}
function toggleDashboardFavorite(id) {
  const previous=favoriteOrder;
  favoriteOrder=favoriteOrder.includes(id)?favoriteOrder.filter(key=>key!==id):[...favoriteOrder,id];
  if(!storeDashboard()) {
    favoriteOrder=previous;
    notice('Dit toestel kan de favoriet niet opslaan.',true);
    return false;
  }
  renderDashboard(lastNodes);
  return true;
}
// Kaartmenu en direct verplaatsen met lang indrukken.
let dashboardPress=null, favoritePress=null, dashboardMenuCard=null, suppressDashboardClickUntil=0;
const mobileWidthsKey='hermeshMobileCardWidthsV1';
function mobileWidths() {
  return readPreference(mobileWidthsKey) || {};
}
function applyMobileWidths() {
  const widths=mobileWidths();
  for(const card of dashboardCards()) card.dataset.mobileSpan=widths[card.dataset.card]===1?'1':'2';
}
function ensureCardMenus() {
  for(const card of dashboardCards()) {
    if(card.querySelector('.card-menu-trigger')) continue;
    const b=document.createElement('button');
    b.type='button'; b.className='card-menu-trigger'; b.textContent='⋯';
    b.setAttribute('aria-label','Kaartopties'); b.title='Kaartopties';
    card.append(b);
  }
  applyMobileWidths();
}
const cardDialog=document.createElement('dialog');
cardDialog.className='card-options-dialog';
cardDialog.innerHTML=`<div class="card-options-head"><div><small>Dashboardkaart</small><strong data-card-title>Kaartopties</strong></div>
  <button type="button" data-card-action="close" aria-label="Sluiten">×</button></div>
  <div class="card-option-group"><strong>Breedte van deze kaart</strong>
    <div class="card-option-choices card-width-choices" role="group" aria-label="Kaartbreedte">
      <button type="button" data-card-action="small">Compact</button>
      <button type="button" data-card-action="large">Breed</button>
    </div></div>
  <div class="card-option-group"><strong data-card-columns-title>Kaarten naast elkaar</strong>
    <div class="card-option-choices" role="group" aria-label="Aantal naast elkaar">
      <button type="button" data-card-columns="2">2</button>
      <button type="button" data-card-columns="3">3</button>
      <button type="button" data-card-columns="4">4</button>
    </div><small data-card-columns-hint></small></div>
  <details class="card-order-details"><summary>Volgorde aanpassen</summary>
    <p>Je kunt kaarten en favorieten ook lang indrukken en verslepen.</p>
    <div class="card-options-actions"><button type="button" data-card-action="up">↑ Eerder</button>
      <button type="button" data-card-action="down">↓ Later</button></div>
    <div class="card-favorite-order"></div></details>
  <button type="button" data-card-action="retry" hidden>Indeling opnieuw opslaan</button>`;
document.body.append(cardDialog);
function openCardOptions(card) {
  if(!dashboardReady || !card || cardDialog.open) return;
  dashboardMenuCard=card;
  const cards=dashboardCards(), i=cards.indexOf(card);
  const isFavorites=card.dataset.card==='favorites';
  cardDialog.querySelector('[data-card-title]').textContent=card.querySelector('.dashboard-content h2')?.textContent?.trim()||'Kaartopties';
  cardDialog.querySelector('[data-card-columns-title]').textContent=isFavorites?'Favorieten naast elkaar':'Compacte dashboardkaarten naast elkaar';
  cardDialog.querySelector('[data-card-columns-hint]').textContent=isFavorites?'Indeling binnen deze favorietenkaart.':'Dashboardraster op dit toestel; brede kaarten blijven breed.';
  const selectedColumns=Number(isFavorites?settings.favoriteColumns:settings.dashboardColumns)||2;
  for(const button of cardDialog.querySelectorAll('[data-card-columns]')) button.setAttribute('aria-pressed',String(Number(button.dataset.cardColumns)===selectedColumns));
  const compact=matchMedia('(max-width:700px)').matches?card.dataset.mobileSpan==='1':card.dataset.span==='1';
  cardDialog.querySelector('[data-card-action="small"]').setAttribute('aria-pressed',String(compact));
  cardDialog.querySelector('[data-card-action="large"]').setAttribute('aria-pressed',String(!compact));
  cardDialog.querySelector('[data-card-action="retry"]').hidden=!dashboardDirty;
  cardDialog.querySelector('[data-card-action="up"]').disabled=i<=0;
  cardDialog.querySelector('[data-card-action="down"]').disabled=i>=cards.length-1;
  const order=cardDialog.querySelector('.card-favorite-order');
  order.replaceChildren();
  if(card.dataset.card==='favorites') {
    const list=document.createElement('div'); list.className='favorite-order';
    order.append(list); renderFavoriteOrder(list);
  }
  cardDialog.showModal();
}
function moveCardBy(card,delta) {
  const grid=$('dashboard');
  if(delta<0 && card.previousElementSibling) grid.insertBefore(card,card.previousElementSibling);
  else if(delta>0 && card.nextElementSibling) grid.insertBefore(card.nextElementSibling,card);
  else return;
  saveDashboardLayout();
}
cardDialog.addEventListener('close',()=>{
  dashboardMenuCard=null;
  renderDashboard(lastNodes);
});
cardDialog.addEventListener('click',e=>{
  if(e.target===cardDialog) { cardDialog.close(); return; }
  const b=e.target.closest('button'), card=dashboardMenuCard;
  if(!b || !card) return;
  if(b.dataset.cardColumns) {
    const columns=Number(b.dataset.cardColumns), key=card.dataset.card==='favorites'?'favoriteColumns':'dashboardColumns';
    if(![2,3,4].includes(columns)) return;
    const next={...(deviceAppearance||displayPreferences(gatewaySettings)),[key]:columns};
    if(!writePreference(appearanceKey,next)) { gatewayFeedback('Indeling niet opgeslagen op dit toestel',true); return; }
    deviceAppearance=next; settings={...settings,[key]:columns}; setAppearance(settings);
    gatewayFeedback(`${columns} naast elkaar opgeslagen op dit toestel`);
    cardDialog.close(); return;
  }
  if(b.dataset.favoriteMove) {
    const entries=favoriteEntries(lastNodes), ids=favoriteOrder.filter(id=>entries.has(id));
    const id=b.dataset.favoriteMove, index=ids.indexOf(id), target=ids[index+Number(b.dataset.direction)];
    if(index<0 || !target) return;
    const a=favoriteOrder.indexOf(id), z=favoriteOrder.indexOf(target);
    [favoriteOrder[a],favoriteOrder[z]]=[favoriteOrder[z],favoriteOrder[a]];
    renderFavoriteOrder(cardDialog.querySelector('.favorite-order'));
    saveDashboardLayout(); return;
  }
  const action=b.dataset.cardAction;
  if(!action) return;
  if(action==='retry') { saveDashboardLayout(); cardDialog.close(); return; }
  if(action==='up' || action==='down') moveCardBy(card,action==='up'?-1:1);
  if(action==='small' || action==='large') {
    const span=action==='small'?1:2;
    if(matchMedia('(max-width:700px)').matches) {
      const widths=mobileWidths(); widths[card.dataset.card]=span;
      const saved=writePreference(mobileWidthsKey,widths);
      gatewayFeedback(saved?'Kaartbreedte opgeslagen op dit toestel':'Dit toestel kan de kaartbreedte niet opslaan',!saved);
      if(saved) applyMobileWidths();
    } else { card.dataset.span=span; saveDashboardLayout(); }
  }
  cardDialog.close();
});
const dashboardGrid=$('dashboard');
dashboardGrid.addEventListener('click',e=>{
  if(e.detail!==0 && performance.now()<suppressDashboardClickUntil) { e.preventDefault(); e.stopImmediatePropagation(); return; }
  const b=e.target.closest('.card-menu-trigger');
  if(b) { e.preventDefault(); openCardOptions(b.closest('.dashboard-card')); }
},true);
function beginCardPress(card,id,x,y) {
  if(dashboardPress || dashboardMenuCard || !dashboardReady) return;
  const press={card,id,x,y,lastX:x,lastY:y,active:false,timer:0};
  dashboardPress=press;
  press.timer=setTimeout(()=>{
    if(dashboardPress!==press) return;
    press.active=true; press.card.classList.add('press-active');
    dashboardDrag={card,pointer:id,active:false,frame:0,lastX:x,lastY:y,
      order:dashboardCards().map(c=>c.dataset.card).join(',')};
    if(navigator.vibrate) navigator.vibrate(15);
  },500);
}
function moveCardPress(id,x,y,event) {
  const p=dashboardPress;
  if(!p || p.id!==id) return;
  p.lastX=x; p.lastY=y;
  const distance=Math.hypot(x-p.x,y-p.y);
  if(!p.active) { if(distance>10) finishCardPress(id,true); return; }
  if(event?.cancelable) event.preventDefault();
  const drag=dashboardDrag;
  if(!drag) return;
  drag.lastX=x; drag.lastY=y;
  if(!drag.active && distance>8) {
    drag.active=true; p.card.classList.add('dragging');
    const scroll=()=>{
      if(dashboardDrag!==drag) return;
      const top=document.querySelector('header').getBoundingClientRect().bottom+30;
      const delta=drag.lastY<top?-9:drag.lastY>innerHeight-45?9:0;
      if(delta) { window.scrollBy(0,delta); moveDashboardDrag(drag.lastX,drag.lastY); }
      drag.frame=requestAnimationFrame(scroll);
    };
    drag.frame=requestAnimationFrame(scroll);
  }
  if(drag.active) moveDashboardDrag(x,y);
}
function moveDashboardDrag(x,y) {
  const drag=dashboardDrag;
  if(!drag?.active) return;
  const target=document.elementFromPoint(x,y)?.closest('.dashboard-card');
  if(!target || target===drag.card || target.parentElement!==dashboardGrid) return;
  const a=drag.card.getBoundingClientRect(), b=target.getBoundingClientRect();
  const after=Math.abs(a.top-b.top)<20?x>b.left+b.width/2:y>b.top+b.height/2;
  dashboardGrid.insertBefore(drag.card,after?target.nextElementSibling:target);
}
function finishCardPress(id,cancel=false) {
  const p=dashboardPress;
  if(!p || p.id!==id) return;
  clearTimeout(p.timer); dashboardPress=null;
  const drag=dashboardDrag; dashboardDrag=null;
  if(drag) cancelAnimationFrame(drag.frame);
  p.card.classList.remove('press-active','dragging');
  if(!p.active) return;
  suppressDashboardClickUntil=performance.now()+700;
  if(cancel && drag?.active) {
    const cards=new Map(dashboardCards().map(c=>[c.dataset.card,c]));
    for(const key of drag.order.split(',')) if(cards.has(key)) dashboardGrid.append(cards.get(key));
  } else if(drag?.active) {
    if(drag.order!==dashboardCards().map(c=>c.dataset.card).join(',')) saveDashboardLayout();
  } else if(!cancel) openCardOptions(p.card);
  if(!dashboardMenuCard) renderDashboard(lastNodes);
}
function favoriteRows() { return Array.from(dashboardGrid.querySelectorAll('.favorite-list > .favorite-row')); }
function beginFavoritePress(row,id,x,y) {
  if(favoritePress || dashboardPress || dashboardMenuCard || !dashboardReady || favoriteRows().length<2) return;
  const press={row,id,x,y,lastX:x,lastY:y,active:false,moving:false,timer:0,frame:0,
    order:favoriteRows().map(r=>r.dataset.favorite)};
  favoritePress=press;
  press.timer=setTimeout(()=>{
    if(favoritePress!==press) return;
    press.active=true; row.classList.add('press-active');
    if(navigator.vibrate) navigator.vibrate(15);
  },500);
}
function moveFavoritePress(id,x,y,event) {
  const p=favoritePress;
  if(!p || p.id!==id) return;
  p.lastX=x; p.lastY=y;
  const distance=Math.hypot(x-p.x,y-p.y);
  if(!p.active) { if(distance>10) finishFavoritePress(id,true); return; }
  if(event?.cancelable) event.preventDefault();
  if(!p.moving && distance>8) {
    p.moving=true; p.row.classList.add('dragging');
    const scroll=()=>{
      if(favoritePress!==p) return;
      const top=document.querySelector('header').getBoundingClientRect().bottom+30;
      const delta=p.lastY<top?-9:p.lastY>innerHeight-45?9:0;
      if(delta) { window.scrollBy(0,delta); moveFavoriteRow(p.lastX,p.lastY); }
      p.frame=requestAnimationFrame(scroll);
    };
    p.frame=requestAnimationFrame(scroll);
  }
  if(p.moving) moveFavoriteRow(x,y);
}
function moveFavoriteRow(x,y) {
  const p=favoritePress;
  if(!p?.moving) return;
  const target=document.elementFromPoint(x,y)?.closest('.favorite-row');
  if(!target || target===p.row || target.parentElement!==p.row.parentElement) return;
  const a=p.row.getBoundingClientRect(), b=target.getBoundingClientRect();
  const after=Math.abs(a.top-b.top)<20?x>b.left+b.width/2:y>b.top+b.height/2;
  p.row.parentElement.insertBefore(p.row,after?target.nextElementSibling:target);
}
function finishFavoritePress(id,cancel=false) {
  const p=favoritePress;
  if(!p || p.id!==id) return;
  clearTimeout(p.timer); cancelAnimationFrame(p.frame); favoritePress=null;
  p.row.classList.remove('press-active','dragging');
  if(!p.active) return;
  suppressDashboardClickUntil=performance.now()+700;
  if(cancel && p.moving) {
    const rows=new Map(favoriteRows().map(r=>[r.dataset.favorite,r]));
    for(const key of p.order) if(rows.has(key)) p.row.parentElement.append(rows.get(key));
  } else if(p.moving) {
    const visible=favoriteRows().map(r=>r.dataset.favorite);
    if(visible.some((key,i)=>key!==p.order[i])) {
      const remaining=[...visible], shown=new Set(visible);
      favoriteOrder=favoriteOrder.map(key=>shown.has(key)?remaining.shift():key);
      saveDashboardLayout();
    }
  }
  renderDashboard(lastNodes);
}
dashboardGrid.addEventListener('touchstart',e=>{
  suppressDashboardClickUntil=0;
  const favorite=e.target.closest('.favorite-row');
  if(favorite && e.touches.length===1 && !e.target.closest('button,input,select,a')) {
    const t=e.changedTouches[0]; beginFavoritePress(favorite,t.identifier,t.clientX,t.clientY); return;
  }
  const card=e.target.closest('.dashboard-card');
  if(!card || favorite || e.touches.length!==1 || e.target.closest('button,input,select,.thermostat-dial')) return;
  const t=e.changedTouches[0]; beginCardPress(card,t.identifier,t.clientX,t.clientY);
},{passive:true});
document.addEventListener('touchmove',e=>{
  if(favoritePress) {
    const t=Array.from(e.changedTouches).find(t=>t.identifier===favoritePress.id);
    if(t) moveFavoritePress(t.identifier,t.clientX,t.clientY,e);
  }
  if(!dashboardPress) return;
  const t=Array.from(e.changedTouches).find(t=>t.identifier===dashboardPress.id);
  if(t) moveCardPress(t.identifier,t.clientX,t.clientY,e);
},{passive:false});
for(const type of ['touchend','touchcancel']) document.addEventListener(type,e=>{
  for(const t of e.changedTouches) {
    if(favoritePress?.id===t.identifier && favoritePress.active && e.cancelable) e.preventDefault();
    finishFavoritePress(t.identifier,type==='touchcancel');
    if(dashboardPress?.id===t.identifier && dashboardPress.active && e.cancelable) e.preventDefault();
    finishCardPress(t.identifier,type==='touchcancel');
  }
},{passive:false});
dashboardGrid.addEventListener('pointerdown',e=>{
  suppressDashboardClickUntil=0;
  if(e.pointerType==='touch' || e.button!==0 || e.target.closest('button,input,select,.thermostat-dial')) return;
  const favorite=e.target.closest('.favorite-row');
  if(favorite) { beginFavoritePress(favorite,'mouse-'+e.pointerId,e.clientX,e.clientY); return; }
  const card=e.target.closest('.dashboard-card');
  if(card) beginCardPress(card,'mouse-'+e.pointerId,e.clientX,e.clientY);
});
document.addEventListener('pointermove',e=>{if(e.pointerType!=='touch') { moveFavoritePress('mouse-'+e.pointerId,e.clientX,e.clientY,e); moveCardPress('mouse-'+e.pointerId,e.clientX,e.clientY,e); }});
document.addEventListener('pointerup',e=>{if(e.pointerType!=='touch') { finishFavoritePress('mouse-'+e.pointerId); finishCardPress('mouse-'+e.pointerId); }});
document.addEventListener('pointercancel',e=>{if(e.pointerType!=='touch') { finishFavoritePress('mouse-'+e.pointerId,true); finishCardPress('mouse-'+e.pointerId,true); }});
dashboardGrid.addEventListener('contextmenu',e=>{
  if(e.target.closest('.dashboard-card')) e.preventDefault();
});
window.addEventListener('blur',()=>{if(favoritePress) finishFavoritePress(favoritePress.id,true);if(dashboardPress) finishCardPress(dashboardPress.id,true);});

setInterval(()=>{if(!dashboardReady) loadDashboardLayout();},15000);

let lastNodeResponseAt=0,auxiliaryRefreshing=false;
let lastThermostatsAt=0,lastUpdateAt=0,lastSystemAt=0;
async function refreshAuxiliary(status) {
  if(auxiliaryRefreshing) return;
  auxiliaryRefreshing=true;
  const now=Date.now();
  try {
    if(location.hash==='#nodes' || status.pairSearchActive || pendingCount>0) {
      try {
        const pending=await request('/api/pending',undefined,7000);
        pendingCount=pending.length;renderPendingPanel();
        setHTML($('pending'),pending.map(n=>`<div class="item"><span>Node ${n.nodeId} · RSSI ${n.rssi} dBm</span><span class="controls"><button data-approve="${n.nodeId}">Accepteren</button><button data-reject="${n.nodeId}">Afwijzen</button></span></div>`).join('') || (status.pairSearchActive?'Wachten op pairingverzoeken…':'Geen openstaande pairingverzoeken'));
      } catch(_) {}
    }
    if(now-lastThermostatsAt>=30000) {
      try { applyThermostats(await request('/api/thermostats',undefined,7000));lastThermostatsAt=Date.now(); } catch(_) {}
    }
    if(location.hash==='#system') {
      try { $('logs').textContent=(await request('/api/logs',undefined,7000)).join('\n'); } catch(_) {}
    }
    if((location.hash==='#versions' || !latestSystemInfo) && now-lastSystemAt>=30000) {
      try { renderSystemInfo(await request('/api/system',undefined,7000));lastSystemAt=Date.now(); } catch(_) {}
    }
    if((location.hash==='#updates' || now-lastUpdateAt>=60000)) {
      try { renderUpdateStatus(await request('/api/update/status',undefined,7000));lastUpdateAt=Date.now(); } catch(_) {}
    }
  } finally { auxiliaryRefreshing=false; }
}
async function refresh(includeAuxiliary=true) {
  if(refreshing || acting) return;
  refreshing=true;
  try {
    const revision=pairSearch.revision,requestedAt=Date.now();
    const status=await request('/api/status',undefined,8000);
    if(revision===pairSearch.revision && !pairSearch.starting && !pairSearch.canceling) syncPairSearch(status,requestedAt);
    failures=0;
    $('connection').className='connection online';
    $('connection-label').textContent='Gateway bereikbaar';
    $('radio').textContent=status.radioReady?'RFM95 gereed':'Niet gereed';
    try {
      lastNodes=await request('/api/nodes',undefined,10000);
      lastNodeResponseAt=Date.now();
      watchCommands(lastNodes);renderNodes(lastNodes);renderDashboard(lastNodes);renderSystem(lastNodes);
      setNodesFresh(true);importLegacyDashboard();
    } catch(_) {
      if(Date.now()-lastNodeResponseAt>30000) setNodesFresh(false);
    }
    if(includeAuxiliary) refreshAuxiliary(status);
  } catch(error) {
    if(Date.now()-lastNodeResponseAt>30000) setNodesFresh(false);
    if(!lastNodeResponseAt && failures===0) $('connection-label').textContent='Gateway reageert langzaam';
    if(++failures>=2) {
      $('connection').className='connection offline';
      $('connection-label').textContent=error.name==='AbortError'?'Gateway reageert te langzaam':
        error.message?.startsWith('HTTP ')?'Gatewayfout '+error.message.slice(5):'Gateway niet bereikbaar';
      $('radio').textContent='Onbekend';
    }
  } finally { refreshing=false; }
}
// Houd bewerkingen per formulier bij, zodat verversen geen invoer overschrijft.
const saveStates = new WeakMap();
let saveQueue = Promise.resolve();
function saveStatus(group, message, kind='') {
  const label=group.querySelector(':scope > .save-status') || group.querySelector('.save-status');
  if(label) { label.textContent=message; label.dataset.kind=kind; }
}
function saveValues(group) {
  const id=group.dataset.id;
  switch(group.dataset.autosave) {
    case 'gateway':
      if(!$('setting-name').value.trim()) return null;
      return ['/api/settings',{gatewayName:$('setting-name').value.trim()}];
    case 'name':
      return ['/api/node/name',{nodeId:id,name:group.querySelector('.node-name').value.trim()}];
    case 'io':
      return ['/api/node/config',{nodeId:id,slot:group.dataset.slot,enabled:group.querySelector('.enabled').checked?'1':'0',name:group.querySelector('.io-name').value.trim()}];
    case 'aht':
      return ['/api/node/aht-interval',{nodeId:id,seconds:group.querySelector('.aht-interval').value}];
    case 'sensor':
      return ['/api/node/sensor-name',{nodeId:id,address:group.dataset.address,name:group.querySelector('.sensor-name').value.trim()}];
    case 'mode': {
      const duration=group.querySelector('.duration');
      if(!duration.validity.valid || !duration.value) return null;
      return ['/api/node/mode',{nodeId:id,index:group.dataset.index,mode:group.querySelector('.mode').value,duration:duration.value}];
    }
  }
  return null;
}
function queueSave(group, immediate=false) {
  let state=saveStates.get(group);
  if(!state) { state={revision:0,timer:null,failed:false}; saveStates.set(group,state); }
  state.failed=false;
  state.revision++;
  group.dataset.dirty='1';
  const input=group.querySelector('.node-name');
  if(input) input.dataset.dirty='1';
  clearTimeout(state.timer);
  saveStatus(group,'Wijziging in afwachting…','waiting');
  const revision=state.revision;
  const enqueue=()=>{
    state.timer=null;
    saveQueue=saveQueue.catch(()=>{}).then(async()=>{
      if(state.revision!==revision || !group.isConnected) return;
      const data=saveValues(group);
      if(!data) { saveStatus(group,'Controleer de ingevulde waarde.','error'); return; }
      saveStatus(group,'Opslaan…','waiting');
      try {
        if(group.dataset.autosave==='gateway') {
          // De bestaande API vraagt ook om de gedeelde standaardwaarden.
          const current=await request('/api/settings');
          if(state.revision!==revision) return;
          data[1]={...current,...data[1]};
        }
        const result=await request(data[0],data[1]);
        if(state.revision!==revision) return;
        delete group.dataset.dirty;
        if(input) delete input.dataset.dirty;
        if(group.dataset.autosave==='gateway') applyGatewaySettings(result,true);
        saveStatus(group,group.dataset.autosave==='io'?'Opgeslagen op gateway · controleer nodebevestiging':'Opgeslagen','success');
      } catch(error) {
        if(state.revision===revision) {
          state.failed=true;
          saveStatus(group,'Opslaan mislukt. Wijzig het veld of verlaat het om opnieuw te proberen.','error');
        }
      }
    });
  };
  if(immediate) enqueue(); else state.timer=setTimeout(enqueue,850);
}
document.addEventListener('submit', e=>{ if(e.target.matches('[data-autosave],#settings-form')) e.preventDefault(); });
function finishIoName(row,commit) {
  if(!row.dataset.editing) return;
  const input=row.querySelector('.io-name'), button=row.querySelector('.io-edit-name');
  if(!commit) input.value=input.dataset.original;
  const changed=commit && input.value.trim()!==input.dataset.original;
  delete row.dataset.editing;
  delete input.dataset.original;
  input.hidden=true; button.hidden=false;
  updateIoEditor(row);
  if(changed) queueSave(row,true);
}
$('node-list').addEventListener('click',e=>{
  if(e.target.closest('.io-item-summary button')) { e.preventDefault(); return; }
  const summary=e.target.closest('.io-item-summary');
  if(summary) {
    const current=summary.closest('.io-config-row');
    if(!current.open) {
      for(const row of current.closest('.node-card').querySelectorAll('.io-config-row[open]'))
        if(row!==current) row.open=false;
    }
  }
  const button=e.target.closest('.io-edit-name');
  if(!button) return;
  const row=button.closest('.io-fields'), input=row.querySelector('.io-name');
  row.dataset.editing='1'; input.dataset.original=input.value;
  button.hidden=true; input.hidden=false; input.focus(); input.select();
});
$('node-list').addEventListener('keydown',e=>{
  if(!e.target.matches('.io-name') || !['Enter','Escape'].includes(e.key)) return;
  e.preventDefault();
  const row=e.target.closest('.io-fields');
  finishIoName(row,e.key==='Enter');
  row.querySelector('.io-edit-name').focus();
});
$('node-list').addEventListener('focusout',e=>{
  if(e.target.matches('.io-name')) finishIoName(e.target.closest('.io-fields'),true);
});
document.addEventListener('input', e=>{
  const group=e.target.closest('[data-autosave]');
  const io=e.target.closest('.io-fields');
  if(e.target.matches('.io-name')) return;
  if(io) updateIoEditor(io);
  if(e.target===$('setting-transparency') || e.target===$('setting-button-transparency')) setAppearance(appearanceValues());
  if(group && !e.target.matches('select, input[type=checkbox]')) queueSave(group);
});
document.addEventListener('change', e=>{
  const group=e.target.closest('[data-autosave]');
  const io=e.target.closest('.io-fields');
  if(io) updateIoEditor(io);
  if(group?.dataset.autosave==='mode' && e.target.matches('.mode'))
    group.querySelector('.duration-label').hidden=e.target.value!=='momentary';
  if(e.target.closest('#device-appearance')) saveDeviceAppearance();
  if(group && e.target.matches('select, input[type=checkbox]')) queueSave(group,true);
});
$('reset-appearance').addEventListener('click',()=>{
  syncAppearanceFields({...appearanceDefaults,tempUnit:$('setting-unit').value});
  saveDeviceAppearance();
});
document.addEventListener('focusout', e=>{
  const group=e.target.closest('[data-autosave]');
  const state=group && saveStates.get(group);
  if(group && group.dataset.dirty && state && (state.failed || (state.timer!==null && e.target.matches('input:not([type=checkbox])')))) queueSave(group,true);
});
document.addEventListener('click',e=>{
  const button=e.target.closest('[data-climate-favorite]');
  if(!button || !nodesFresh || !dashboardReady || dashboardDirty || climateFavoriteBusy || dashboardEditing) return;
  const id=Number(button.dataset.climateFavorite), key='climate-'+id;
  if(!lastNodes.some(n=>n.nodeId===id)) return;
  const previous=dashboardLayout.map(c=>({...c}));
  climateFavoriteBusy=true;
  if(climateIsFavorite(id)) dashboardLayout=dashboardLayout.filter(c=>c.id!==key);
  else dashboardLayout.push({id:key,span:1});
  if(!storeDashboard()) {
    dashboardLayout=previous;
    notice('Dit toestel kan de klimaatfavoriet niet opslaan.',true);
  } else notice('Klimaatfavoriet bijgewerkt.');
  climateFavoriteBusy=false;
  renderNodes(lastNodes); renderDashboard(lastNodes);
});
document.addEventListener('click', async e => {
  const b = e.target.closest('button');
  if (!b || acting || !nodesFresh) return;
  const d = b.dataset;
  let path, values;
  if (d.favorite !== undefined) {
    if(dashboardReady && toggleDashboardFavorite(favoriteId(d.id,d.favorite))) renderNodes(lastNodes);
    return;
  }
  if (d.groupOutput !== undefined) { path='/api/automation/group/run'; values={id:d.groupOutput,on:d.state}; }
  else if (d.output !== undefined) { path='/api/node/output'; values={nodeId:d.id,index:d.index,state:d.output}; }
  else if (d.i2c !== undefined) { path='/api/node/i2c'; values={nodeId:d.id,enabled:d.i2c}; }
  else if (d.i2cScan !== undefined) { path='/api/node/i2c/scan'; values={nodeId:d.i2cScan}; }
  else if (d.approve !== undefined) { path='/api/pair/approve'; values={nodeId:d.approve}; }
  else if (d.reject !== undefined) { path='/api/pair/reject'; values={nodeId:d.reject}; }
  else if (d.remove !== undefined) {
    const node=lastNodes.find(n=>String(n.nodeId)===String(d.remove));
    if (!confirm(node?.revoked?'De node kon de ontkoppeling niet bevestigen. Deze oude registratie definitief verwijderen?':'Deze node ontkoppelen en verwijderen?')) return;
    path='/api/node/remove'; values={nodeId:d.remove};
  } else return;
  acting = true; b.disabled = true;
  try {
    const result=await request(path, values);
    if(d.groupOutput!==undefined) {
      const id=Number(d.groupOutput);
      const group=dashboardGroups.find(item=>Number(item.id)===id);
      const members=(group?.members||[]).filter(item=>item.slot>=4).map(item=>{
        const n=lastNodes.find(node=>Number(node.nodeId)===Number(item.node));
        return {node:Number(item.node),index:item.slot-4,previous:n?.outputSequence?.[item.slot-4]??0};
      });
      if(members.length) {
        groupPending.set(id,{members,started:Date.now()}); renderDashboard(lastNodes);
        gatewayFeedback('Groep schakelt…');
      } else gatewayFeedback('Groepsopdracht ingepland');
    }
    if(d.pulse==='1') updatePulseWindow(d.id,d.index,d.output==='1');
    if(d.output!==undefined) {
      const seq=Number(result.sequence);
      if(Number.isInteger(seq) && seq>0) {
        outputCommands.set(outputKey(d.id,d.index),{node:Number(d.id),index:Number(d.index),sequence:seq,started:Date.now(),status:'pending'});
        gatewayFeedback('Schakelt…');
      } else gatewayFeedback('Geen opdrachtbevestiging beschikbaar',true);
    }
    else if(d.groupOutput===undefined) notice(d.i2cScan!==undefined?'I²C-scan aangevraagd.':d.i2c !== undefined ? 'Opgeslagen. Wachten op bevestiging van de node.' : 'Opdracht verstuurd.');
  } catch (error) {
    if(d.output!==undefined || d.groupOutput!==undefined) gatewayFeedback('Schakelen mislukt · '+error.message,true);
    else notice('Actie mislukt · ' + error.message, true);
  }
  finally { acting = false; b.disabled = false; await refresh(); }
});
pairSearchButton.addEventListener('click',async()=>{
  if(pairSearchButton.disabled) return;
  pairSearch.starting=true;
  pairSearch.revision++;
  renderPairSearchState();
  try {
    const result=await request('/api/pair/search',{});
    pairSearch.active=true;
    pairSearch.endAt=Date.now()+(Number(result.seconds)||60)*1000;
  } catch(error) {
    notice('Zoeken kon niet starten · '+error.message,true);
  } finally {
    pairSearch.starting=false;
    pairSearch.revision++;
    renderPairSearchState();
    refresh();
  }
});
pairCancelButton.addEventListener('click',async()=>{
  if(!pairSearch.active || pairSearch.canceling) return;
  pairSearch.canceling=true;
  pairSearch.revision++;
  renderPairSearchState();
  try {
    await request('/api/pair/cancel',{});
    pairSearch.active=false;
    pairSearch.endAt=0;
    gatewayFeedback('Zoeken naar nodes geannuleerd');
  } catch(error) {
    notice('Zoeken annuleren mislukt · '+error.message,true);
  } finally {
    pairSearch.canceling=false;
    pairSearch.revision++;
    renderPairSearchState();
    refresh();
  }
});
document.addEventListener('visibilitychange',()=>{
  if(document.hidden) stopCameraStream();
  else if(location.hash==='#camera' && cameraStarted) loadCamera();
  if(!document.hidden && location.hash==='#nodes') {
    if(pairSearch.endAt) renderPairSearchState();
    refresh();
  }
});
async function startDashboard() {
  syncAppearanceFields(displayPreferences(deviceAppearance || gatewaySettings));
  if(deviceAppearance) applyDisplaySettings();
  await refresh(false);
  await loadSettings();
  await loadDashboardLayout();
  await loadBrowserAccess();
  cameraStarted=true;
  if(location.hash==='#camera') loadCamera();
  checkDailyReport();
}
startDashboard(); setInterval(refresh, 10000);
setInterval(()=>{if(cameraStarted && location.hash==='#camera' && !document.hidden)loadCamera();},5000);

function autoNode(id) { return lastNodes.find(n=>Number(n.nodeId)===Number(id)); }
function autoIoLabel(id,slot) {
  const n=autoNode(id), title=slot<4?'Input '+(slot+1):'Output '+(outputSlots.indexOf(slot)+1);
  return (n?(n.name||'Node '+id):'Node '+id)+' · '+title+(n?' · '+(n.names[slot]||pins[slot]):'');
}
function autoOutputLabel(id,index) { return autoIoLabel(id,index+4); }
function autoSourceLabel(r) {
  if(r.trigger===3) return 'Tijdschema';
  const n=autoNode(r.source), node=n?(n.name||'Node '+r.source):'Node '+r.source;
  return r.trigger===0?autoIoLabel(r.source,r.slot):node+' · '+(r.trigger===1?'Temperatuur':'Luchtvochtigheid');
}
function autoTargetLabel(r) {
  return r.groupTarget?(automationData.groups.find(g=>g.id===r.target)?.name||'Groep '+r.target):
    autoOutputLabel(r.target,r.output);
}
function autoButton(action,id,label,extra='') {
  return '<button type="button" data-auto-action="'+action+'" data-id="'+id+'" '+extra+'>'+label+'</button>';
}
function renderAutomation() {
  if(!automationData || automationEditing) return;
  const a=automationData;
  const signature=JSON.stringify([a,favoriteOrder.filter(id=>id.startsWith('group-')),lastNodes.map(n=>[n.nodeId,n.name,n.names,n.i2cAddresses])]);
  if(signature===automationSignature) return;
  automationSignature=signature;
  $('automation-groups').innerHTML=a.groups.map(g=>{
    const outputs=g.members.filter(m=>m.slot>=4).length;
    const favorite=favoriteOrder.includes('group-'+g.id);
    return '<article class="automation-card"><div class="automation-card-head"><strong>'+esc(g.name)+'</strong>'+
      '<button type="button" class="star '+(favorite?'selected':'')+'" data-auto-action="favorite-group" data-id="'+g.id+
      '" aria-pressed="'+favorite+'" aria-label="'+(favorite?'Verwijder groep uit favorieten':'Maak groep favoriet')+'">'+
      (favorite?'★':'☆')+'</button></div><ul>'+
      g.members.map(m=>'<li>'+esc(autoIoLabel(m.node,m.slot))+'</li>').join('')+'</ul><div class="automation-actions">'+
      autoButton('edit-group',g.id,'Bewerken')+autoButton('delete-group',g.id,'Verwijderen')+
      (outputs?autoButton('run-group',g.id,'Alles aan','data-on="1"')+autoButton('run-group',g.id,'Alles uit','data-on="0"'):'')+
      '</div></article>';
  }).join('')||'<p>Nog geen groepen gemaakt.</p>';
  $('automation-rules').innerHTML=a.rules.map(r=>{
    const condition=r.trigger===3?
      String(Math.floor(r.minute/60)).padStart(2,'0')+':'+String(r.minute%60).padStart(2,'0')+
        ' · '+['ma','di','wo','do','vr','za','zo'].filter((_,i)=>bit(r.days,i)).join(', '):
      autoSourceLabel(r)+(r.above?' ≥ ':' ≤ ')+r.threshold+([' ADC',' °C',' %'][r.trigger]||'')+
        (r.hold?' · '+r.hold+' s':'');
    const run=r.lastRun?new Date(r.lastRun*1000).toLocaleString('nl-NL'):'Nog niet uitgevoerd';
    const result=r.queueFull?'Wachtrij vol':r.pending?'Wacht op verzending':
      r.failed?'Verzonden '+r.sent+' · mislukt '+r.failed:r.runs?'Verzonden '+r.sent:'';
    return '<article class="automation-card"><div class="automation-card-head"><strong>'+esc(r.name)+'</strong>'+
      '<span class="auto-state">'+(r.enabled?'Ingeschakeld':'Uitgeschakeld')+'</span></div>'+
      '<p>'+esc(condition)+' → '+esc(autoTargetLabel(r))+' '+(r.on?'aan':'uit')+'</p>'+
      '<small>'+esc(run)+(result?' · '+esc(result):'')+'</small><div class="automation-actions">'+
      autoButton('toggle-rule',r.id,r.enabled?'Uitschakelen':'Inschakelen')+
      autoButton('edit-rule',r.id,'Bewerken')+autoButton('delete-rule',r.id,'Verwijderen')+
      '</div></article>';
  }).join('')||'<p>Nog geen automatiseringen gemaakt.</p>';
  const blocked=!a.storageOk;
  for(const b of $('automation-view').querySelectorAll('[data-auto-action="new-group"],[data-auto-action="new-rule"]')) b.disabled=blocked;
  if(blocked) $('automation-message').textContent='Opslag ongeldig. Controleer de gatewayopslag voordat je wijzigingen maakt.';
}
function applyDashboardGroups(groups) {
  if(!Array.isArray(groups)) return;
  dashboardGroups=groups;
  if(dashboardReady) {
    const current=new Set(groups.map(g=>'group-'+g.id));
    const available=favoriteOrder.filter(id=>!isGroupFavorite(id) || current.has(id));
    if(available.length!==favoriteOrder.length) {
      favoriteOrder=available;
      storeDashboard();
    }
  }
  renderDashboard(lastNodes);
}
async function loadFavoriteGroups() {
  try { const data=await request('/api/automation'); applyDashboardGroups(data.groups); }
  catch(_) { /* Bewaar de favorieten als de gateway tijdelijk onbereikbaar is. */ }
}
async function loadAutomation() {
  const id=++automationLoad;
  try {
    const data=await request('/api/automation');
    if(id!==automationLoad || !['#automation','#groups'].includes(location.hash)) return;
    automationData=data; applyDashboardGroups(data.groups); renderAutomation();
  } catch(_) {
    if(id===automationLoad && ['#automation','#groups'].includes(location.hash))
      $('automation-message').textContent='Automatiseringen niet bereikbaar. Controleer de gatewayfirmware en verbinding.';
  }
}
function autoEditor(html) {
  automationEditing=true;
  const el=$('automation-editor'); el.innerHTML=html; el.hidden=false;
  el.scrollIntoView({block:'nearest',behavior:'smooth'});
}
function closeAutoEditor() {
  automationEditing=false; $('automation-editor').hidden=true; $('automation-editor').innerHTML='';
  automationSignature=''; renderAutomation();
}
function groupEditor(g) {
  const selected=new Set((g?.members||[]).map(m=>m.node+':'+m.slot));
  const nodes=lastNodes.filter(n=>!n.revoked && n.paired!==false);
  const members=nodes.map(n=>'<fieldset><legend>'+esc(n.name||'Node '+n.nodeId)+'</legend>'+
    [0,1,2,3,...outputSlots].map(slot=>{
      const key=n.nodeId+':'+slot;
      return '<label class="auto-check"><input type="checkbox" name="member" value="'+key+'" '+
        (selected.has(key)?'checked':'')+'> '+esc(autoIoLabel(n.nodeId,slot))+'</label>';
    }).join('')+'</fieldset>').join('');
  autoEditor('<form id="auto-form" data-kind="group" data-id="'+(g?.id||0)+'"><h2>'+(g?'Groep bewerken':'Groep maken')+
    '</h2><label>Groepsnaam <input name="name" maxlength="24" required value="'+esc(g?.name||'')+'"></label>'+
    '<p>Selecteer de gewenste IO’s. Groepsbediening schakelt alleen outputs.</p>'+
    (members||'<p>Er zijn nog geen gekoppelde nodes.</p>')+
    '<div class="automation-actions"><button type="submit">Opslaan</button>'+
    autoButton('cancel',0,'Annuleren')+'</div><small class="auto-error" role="alert"></small></form>');
}
function option(value,label,selected) {
  return '<option value="'+esc(value)+'" '+(String(value)===String(selected)?'selected':'')+'>'+esc(label)+'</option>';
}
function sourceOptions(trigger,selected='') {
  return lastNodes.filter(n=>!n.revoked && n.paired!==false).map(n=>{
    if(trigger===0) return [0,1,2,3].map(slot=>option(n.nodeId+':'+slot,autoIoLabel(n.nodeId,slot),selected)).join('');
    if(!n.i2cEnabled || !((n.i2cAddresses||[]).includes(0x38) || n.temperatureC!=null)) return '';
    return option(n.nodeId,sensorChoiceLabel(n)+' · '+(trigger===1?'Temperatuur':'Luchtvochtigheid'),selected);
  }).join('');
}
function targetOptions(selected='') {
  const groups=(automationData?.groups||[]).filter(g=>g.members.some(m=>m.slot>=4))
    .map(g=>option('g:'+g.id,'Groep · '+g.name,selected)).join('');
  const outputs=lastNodes.filter(n=>!n.revoked && n.paired!==false).map(n=>outputSlots.map(slot=>
    option('o:'+n.nodeId+':'+(slot-4),autoIoLabel(n.nodeId,slot),selected)).join('')).join('');
  return groups+outputs;
}
function updateRuleFields(form,initial=false) {
  const trigger=Number(form.elements.trigger.value), schedule=trigger===3;
  form.querySelector('.auto-schedule').hidden=!schedule;
  form.querySelector('.auto-threshold').hidden=schedule;
  for(const field of form.querySelectorAll('.auto-threshold input,.auto-threshold select')) field.disabled=schedule;
  for(const field of form.querySelectorAll('.auto-schedule input')) field.disabled=!schedule;
  if(!schedule && !initial) {
    form.elements.source.innerHTML=sourceOptions(trigger);
    form.elements.threshold.value=[512,25,65][trigger];
    form.elements.hysteresis.value=[10,1,3][trigger];
  }
  form.elements.threshold.min=[0,-40,0,0][trigger];
  form.elements.threshold.max=[1023,85,100,100][trigger];
  form.elements.hysteresis.max=[1023,125,100,100][trigger];
  form.querySelector('.auto-unit').textContent=['ADC','°C','%',''][trigger];
}
function ruleEditor(r) {
  const trigger=r?.trigger??1, source=trigger===0?(r?.source+':'+r?.slot):String(r?.source||'');
  const target=r?(r.groupTarget?'g:'+r.target:'o:'+r.target+':'+r.output):'';
  const minute=r?.minute??480, days=r?.days??127;
  autoEditor('<form id="auto-form" data-kind="rule" data-id="'+(r?.id||0)+'"><h2>'+
    (r?'Automatisering bewerken':'Automatisering maken')+'</h2>'+
    '<label>Naam <input name="name" maxlength="24" required value="'+esc(r?.name||'')+'"></label>'+
    '<label>Wanneer <select name="trigger">'+['Analoge input','Temperatuur AHT10','Luchtvochtigheid AHT10','Tijdschema'].map((v,i)=>option(i,v,trigger)).join('')+'</select></label>'+
    '<div class="auto-threshold"><label>Bron <select name="source">'+sourceOptions(trigger===3?0:trigger,source)+'</select></label>'+
    '<label>Voorwaarde <select name="above">'+option(1,'Boven of gelijk aan',r?.above===false?0:1)+option(0,'Onder of gelijk aan',r?.above===false?0:1)+'</select></label>'+
    '<label>Drempel (<span class="auto-unit"></span>) <input name="threshold" type="number" step="any" required value="'+(r?.threshold??[512,25,65,0][trigger])+'"></label>'+
    '<label>Hysterese <input name="hysteresis" type="number" min="0" step="any" required value="'+(r?.hysteresis??[10,1,3,0][trigger])+'"></label>'+
    '<label>Minimale duur (seconden) <input name="hold" type="number" min="0" max="3600" required value="'+(r?.hold||0)+'"></label>'+
    '<small>De regel reageert na het overschrijden van de drempel. Hysterese bepaalt wanneer de regel opnieuw klaarstaat.</small></div>'+
    '<div class="auto-schedule"><label>Tijd <input name="time" type="time" required value="'+String(Math.floor(minute/60)).padStart(2,'0')+':'+String(minute%60).padStart(2,'0')+'"></label>'+
    '<fieldset><legend>Weekdagen</legend><div class="auto-days">'+['Ma','Di','Wo','Do','Vr','Za','Zo'].map((d,i)=>
      '<label class="auto-check"><input type="checkbox" name="day" value="'+(1<<i)+'" '+(bit(days,i)?'checked':'')+'> '+d+'</label>').join('')+'</div></fieldset></div>'+
    '<label>Schakel doel <select name="target" required>'+targetOptions(target)+'</select></label>'+
    '<label>Actie <select name="on">'+option(1,'Aan',r?.on===false?0:1)+option(0,'Uit',r?.on===false?0:1)+'</select></label>'+
    '<p>Na opslaan staat de automatisering uit. Schakel haar daarna in.</p>'+
    '<div class="automation-actions"><button type="submit">Opslaan</button>'+autoButton('cancel',0,'Annuleren')+
    '</div><small class="auto-error" role="alert"></small></form>');
  const form=$('auto-form'); updateRuleFields(form,true);
}
async function autoAction(action,id,on) {
  const a=automationData;
  if(action==='cancel') { closeAutoEditor(); return; }
  if(!a || !a.storageOk) return;
  const g=a.groups.find(x=>x.id===id), r=a.rules.find(x=>x.id===id);
  if(action==='favorite-group' && g) {
    if(!dashboardReady || dashboardDirty) return;
    if(toggleDashboardFavorite('group-'+id)) {
      automationSignature=''; renderAutomation();
      $('automation-message').textContent='Favorieten op dit toestel bijgewerkt.';
    }
    return;
  }
  if(action==='new-group') return groupEditor(null);
  if(action==='new-rule') return ruleEditor(null);
  if(action==='edit-group' && g) {
    if(a.rules.some(x=>x.enabled && x.groupTarget && x.target===id)) {
      $('automation-message').textContent='Schakel eerst de automatiseringen uit die deze groep gebruiken.'; return;
    }
    return groupEditor(g);
  }
  if(action==='edit-rule' && r) return ruleEditor(r);
  let path, values;
  if(action==='delete-group' && g && confirm('Groep '+g.name+' verwijderen?')) {
    path='/api/automation/group/delete'; values={id};
  } else if(action==='delete-rule' && r && confirm('Automatisering '+r.name+' verwijderen?')) {
    path='/api/automation/rule/delete'; values={id};
  } else if(action==='toggle-rule' && r) {
    if(!r.enabled && !confirm('Automatisering '+r.name+' inschakelen? Deze kan outputs schakelen.')) return;
    path='/api/automation/rule/enable'; values={id,enabled:r.enabled?0:1};
  } else if(action==='run-group' && g) {
    if(!confirm('Alle outputs in '+g.name+' '+(on?'aan':'uit')+' schakelen?')) return;
    path='/api/automation/group/run'; values={id,on:on?1:0};
  } else return;
  try {
    const result=await request(path,values);
    $('automation-message').textContent=action==='run-group'?result.queued+' schakelopdrachten in de wachtrij.':'Opgeslagen.';
    await loadAutomation();
  } catch(e) { $('automation-message').textContent='Mislukt · '+e.message; }
}
$('automation-view').addEventListener('click',e=>{
  const b=e.target.closest('[data-auto-action]');
  if(b) autoAction(b.dataset.autoAction,Number(b.dataset.id),Number(b.dataset.on));
});
$('automation-view').addEventListener('change',e=>{
  if(e.target.matches('#auto-form [name="trigger"]')) updateRuleFields($('auto-form'));
});
$('automation-view').addEventListener('submit',async e=>{
  if(e.target.id!=='auto-form') return;
  e.preventDefault();
  const form=e.target, f=new FormData(form), error=form.querySelector('.auto-error');
  const name=String(f.get('name')||'').trim();
  let path, values;
  if(form.dataset.kind==='group') {
    const members=f.getAll('member');
    if(!members.length || members.length>16) { error.textContent='Kies 1 tot 16 IO’s.'; return; }
    path='/api/automation/group'; values={id:form.dataset.id,name,members:members.join(',')};
  } else {
    const trigger=Number(f.get('trigger')), source=String(f.get('source')||'').split(':');
    const target=String(f.get('target')||'').split(':'), time=String(f.get('time')||'08:00').split(':').map(Number);
    if(!target[1] || (trigger!==3 && !source[0])) { error.textContent='Kies een geldige bron en een doel.'; return; }
    const days=f.getAll('day').reduce((a,v)=>a+Number(v),0);
    if(trigger===3 && !days) { error.textContent='Kies minstens één weekdag.'; return; }
    path='/api/automation/rule';
    values={id:form.dataset.id,name,trigger,source:trigger===3?0:source[0],slot:trigger===0?source[1]:0,
      above:f.get('above')||1,threshold:f.get('threshold')||0,hysteresis:f.get('hysteresis')||0,
      hold:f.get('hold')||0,minute:time[0]*60+time[1],days,groupTarget:target[0]==='g'?1:0,
      target:target[1],output:target[0]==='o'?target[2]:0,on:f.get('on')};
  }
  const submit=form.querySelector('[type=submit]'); submit.disabled=true;
  try {
    await request(path,values); closeAutoEditor();
    $('automation-message').textContent='Opgeslagen.'; await loadAutomation();
  } catch(e) { error.textContent='Opslaan mislukt · '+e.message; }
  finally { submit.disabled=false; }
});
setInterval(()=>{
  if(['#automation','#groups'].includes(location.hash) && !automationEditing) loadAutomation();
},10000);
setInterval(()=>{
  if(location.hash!=='#automation' && favoriteOrder.some(id=>id.startsWith('group-'))) loadFavoriteGroups();
},30000);

const thermostatStates=['Uitgeschakeld','Wacht op recente temperatuur','Uitgang offline of niet beschikbaar',
  'Wacht op minimale schakeltijd','Verwarmt','Koelt','Stand-by','Schakelt'];
const thermostatState=t=>thermostatStates[t.status]||'Onbekend';
const displayTemperature=c=>settings.tempUnit==='F'?c*9/5+32:c;
const celsiusTemperature=v=>settings.tempUnit==='F'?(v-32)*5/9:v;
const formatTemperature=c=>displayTemperature(c).toLocaleString('nl-NL',{minimumFractionDigits:1,maximumFractionDigits:1})+' °'+settings.tempUnit;
const halfTemperature=v=>Math.round(v*2)/2;
const dialMin=()=>displayTemperature(5), dialMax=()=>displayTemperature(35);
const dialClamp=v=>Math.max(dialMin(),Math.min(dialMax(),halfTemperature(v)));
const dialAngle=v=>-135+270*(v-dialMin())/(dialMax()-dialMin());
const dialPoint=(angle,r)=>({x:120+Math.sin(angle*Math.PI/180)*r,y:120-Math.cos(angle*Math.PI/180)*r});
const dialNumber=v=>v.toLocaleString('nl-NL',{minimumFractionDigits:1,maximumFractionDigits:1});
const dialStatus=t=>[4,5].includes(t.status)?thermostatState(t)+(t.woodActive?' · houtkachelstand':''):
  thermostatState(t)+' · '+(t.woodActive?'houtkachelstand':t.mode?'Koelen':'Verwarmen');
function measuredDialText(t,nodes) {
  const sensor=nodes.find(n=>Number(n.nodeId)===(t.woodActive?t.woodSensor:t.sensor));
  return sensor?.temperatureC==null?'Geen recente meting':
    'Huidige temp. '+dialNumber(halfTemperature(displayTemperature(sensor.temperatureC)))+' °'+settings.tempUnit+
    (t.woodActive?' · '+sensorTitle(sensor):'');
}
function compactMeasuredDialText(t,nodes) {
  return measuredDialText(t,nodes).replace('Huidige temp.','Nu').replace('Geen recente meting','Geen meting');
}
function thermostatToggleLabel(enabled) {
  return `<span class="wide-label">${enabled?'Uitschakelen':'Inschakelen'}</span><span class="compact-label">${enabled?'Uit':'Aan'}</span>`;
}
function dialTicks(value) {
  const angle=dialAngle(value);
  let html='';
  for(let i=0;i<=90;i++) {
    const a=-135+i*3, p=dialPoint(a,i%5===0?102:105), q=dialPoint(a,113);
    html+=`<line data-angle="${a}" class="${a<=angle?'active':''}" x1="${p.x}" y1="${p.y}" x2="${q.x}" y2="${q.y}"/>`;
  }
  const p=dialPoint(angle,108);
  return `<svg viewBox="0 0 240 240" aria-hidden="true">${html}<circle class="dial-thumb" cx="${p.x}" cy="${p.y}" r="4"/></svg>`;
}
function updateThermostatDial(dial,t,nodes,value) {
  const angle=dialAngle(value), point=dialPoint(angle,108);
  dial.querySelector('.dial-value').textContent=dialNumber(value);
  dial.querySelector('.dial-measured').textContent=measuredDialText(t,nodes);
  dial.querySelector('.dial-measured-compact').textContent=compactMeasuredDialText(t,nodes);
  dial.setAttribute('aria-valuenow',String(value));
  dial.setAttribute('aria-valuetext',dialNumber(value)+' graden '+settings.tempUnit);
  dial.setAttribute('aria-disabled',String(thermostatBusy.has(t.id)||t.woodActive));
  dial.tabIndex=t.woodActive?-1:0;
  for(const line of dial.querySelectorAll('line')) line.classList.toggle('active',Number(line.dataset.angle)<=angle);
  const thumb=dial.querySelector('.dial-thumb');
  thumb.setAttribute('cx',point.x); thumb.setAttribute('cy',point.y);
  const status=dial.closest('.dashboard-card')?.querySelector('[data-thermo-status]');
  if(status) status.textContent=dialStatus(t);
  const card=dial.closest('.dashboard-card');
  if(card) {
    for(const button of card.querySelectorAll('[data-thermo-step]')) button.disabled=thermostatBusy.has(t.id)||t.woodActive;
    for(const button of card.querySelectorAll('[data-thermo-toggle],[data-thermo-wood]')) button.disabled=thermostatBusy.has(t.id);
    const toggle=card.querySelector('[data-thermo-toggle]');
    if(toggle) toggle.innerHTML=thermostatToggleLabel(t.enabled);
  }
}
function thermostatCard(t,nodes) {
  const target=t.woodActive?displayTemperature(t.woodTarget10/10):
    thermostatPreviews.get(t.id)??displayTemperature(t.target10/10), busy=thermostatBusy.has(t.id);
  return `<h2>Thermostaat · ${esc(t.name)}</h2>
    ${t.woodSensor?`<div class="wood-control"><strong>Houtkachelstand${t.woodActive?' · actief':''}</strong>
      <div class="wood-options" role="group" aria-label="Houtkachelstand">
      ${[[1,'Auto'],[2,'Aan'],[0,'Uit']].map(([value,label])=>`<button type="button" data-thermo-wood="${value}" data-id="${t.id}"
        aria-pressed="${t.woodSelection===value}" ${busy?'disabled':''}>${label}</button>`).join('')}</div></div>`:''}
    <div class="thermostat-dial" data-id="${t.id}" role="slider" tabindex="${t.woodActive?'-1':'0'}" aria-label="Ingestelde temperatuur"
      aria-valuemin="${dialMin()}" aria-valuemax="${dialMax()}" aria-valuenow="${target}"
      aria-valuetext="${dialNumber(target)} graden ${settings.tempUnit}" aria-disabled="${busy||t.woodActive}">
      ${dialTicks(target)}<div class="dial-face"><div class="dial-setting"><strong class="dial-value">${dialNumber(target)}</strong>
      <span>°${settings.tempUnit}</span></div><small class="dial-measured wide-label">${measuredDialText(t,nodes)}</small><small class="dial-measured-compact compact-label">${compactMeasuredDialText(t,nodes)}</small></div>
    </div>
    <div class="thermostat-adjust">${t.woodActive?'<small>Vaste temperatuur · wijzigen bij thermostaat bewerken</small>':
      `<button type="button" data-thermo-step="-1" data-id="${t.id}" aria-label="Temperatuur lager" ${busy?'disabled':''}>−</button>
      <small><span class="wide-label">Insteltemperatuur</span><span class="compact-label">Instellen</span></small><button type="button" data-thermo-step="1" data-id="${t.id}" aria-label="Temperatuur hoger" ${busy?'disabled':''}>+</button>`}</div>
    <div class="thermostat-footer"><small data-thermo-status>${esc(dialStatus(t))}</small>
    <div class="thermostat-card-actions"><button type="button" data-thermo-history="${t.id}"><span class="wide-label">Geschiedenis</span><span class="compact-label">Historie</span></button>
    <button type="button" data-thermo-toggle="${t.id}" ${busy?'disabled':''}>${thermostatToggleLabel(t.enabled)}</button></div></div>`;
}
const thermostatHistoryDialog=document.createElement('dialog');
thermostatHistoryDialog.className='card-options-dialog thermostat-history-dialog';
document.body.append(thermostatHistoryDialog);
let thermostatHistoryRequest=0;
let thermostatHours=Number(readPreference('hermeshThermostatHours'))||1;
if(![1,4,12,24].includes(thermostatHours)) thermostatHours=1;
let thermostatHistoryData=null;
function closeThermostatHistory() {
  thermostatHistoryRequest++;
  if(thermostatHistoryDialog.open) thermostatHistoryDialog.close();
}
function drawThermostatHistory() {
  const data=thermostatHistoryData;
  const el=thermostatHistoryDialog.querySelector('.thermostat-history-chart');
  if(!data || !el) return;
  const end=data.now, start=end-thermostatHours*3600;
  const events=data.events.filter(e=>e.timestamp<=end);
  const visible=events.filter(e=>e.timestamp>=start);
  const previous=events.slice().reverse().find(e=>e.timestamp<start);
  const points=previous?[{timestamp:start,on:previous.on},...visible]:visible;
  if(!points.length) {
    el.innerHTML='<p>Geen bevestigde uitgangsstand in deze periode.</p>';
  } else {
    const width=Math.max(300,Math.round(el.clientWidth||500)), height=170, left=66, right=width-16;
    const x=t=>left+(t-start)/(end-start)*(right-left);
    const y=on=>on?23:113;
    const axis=[false,true].map(on=>`<line class="chart-grid" x1="${left}" y1="${y(on)}" x2="${right}" y2="${y(on)}"/>
      <text class="chart-label" x="${left-7}" y="${y(on)+4}" text-anchor="end">${on?'Aan (1)':'Uit (0)'}</text>`).join('');
    let labels='';
    const ticks=width<480?2:4;
    for(let i=0;i<=ticks;i++) {
      const stamp=start+(end-start)*i/ticks;
      const time=new Date(stamp*1000).toLocaleTimeString('nl-NL',{hour:'2-digit',minute:'2-digit'});
      const day=new Date(stamp*1000).toLocaleDateString('nl-NL',{day:'2-digit',month:'2-digit'});
      const anchor=i===0?'start':i===ticks?'end':'middle';
      labels+=`<text class="chart-label" x="${x(stamp)}" y="135" text-anchor="${anchor}">${time}
        ${thermostatHours>=12?`<tspan x="${x(stamp)}" dy="15">${day}</tspan>`:''}</text>`;
    }
    let path=`M ${x(points[0].timestamp)} ${y(points[0].on)}`;
    for(const point of points.slice(1)) path+=` H ${x(point.timestamp)} V ${y(point.on)}`;
    path+=` H ${right}`;
    el.innerHTML=`<svg viewBox="0 0 ${width} ${height}" role="img" aria-label="Uitgang aan of uit, afgelopen ${thermostatHours} uur">${axis}${labels}<path class="chart-line" d="${path}"/></svg>`;
  }
  const list=thermostatHistoryDialog.querySelector('.thermostat-history-list');
  list.innerHTML=visible.slice().reverse().map(event=>{
    const date=new Date(event.timestamp*1000);
    return `<li><time datetime="${date.toISOString()}">${esc(date.toLocaleString('nl-NL',{dateStyle:'short',timeStyle:'short'}))}</time>
      <strong class="${event.on?'history-on':'history-off'}">${event.on?'Aan (1)':'Uit (0)'}</strong></li>`;
  }).join('');
  thermostatHistoryDialog.querySelector('[data-thermo-history-status]').textContent=visible.length?
    `${visible.length} geregistreerde standen in deze periode`:'Geen nieuwe standen geregistreerd in deze periode';
  const modeList=thermostatHistoryDialog.querySelector('.thermostat-mode-history-list');
  if(modeList) modeList.innerHTML=(data.modeEvents||[]).filter(e=>e.timestamp>=start && e.timestamp<=end)
    .slice().reverse().map(event=>{
      const date=new Date(event.timestamp*1000);
      return `<li><time datetime="${date.toISOString()}">${esc(date.toLocaleString('nl-NL',{dateStyle:'short',timeStyle:'short'}))}</time>
        <strong>${event.active?'Houtkachelstand aan':'Houtkachelstand uit'}${event.automatic?' · automatisch':''}</strong></li>`;
    }).join('') || '<li>Geen omschakelingen in deze periode.</li>';
}
async function openThermostatHistory(id) {
  const t=thermostatData?.items.find(item=>item.id===id); if(!t) return;
  const requestId=++thermostatHistoryRequest;
  thermostatHistoryData=null;
  thermostatHistoryDialog.innerHTML=`<div class="card-options-head"><strong>Schakelgeschiedenis · ${esc(t.name)}</strong>
    <button type="button" data-thermo-history-close aria-label="Sluiten">×</button></div>
    <div class="history-range" aria-label="Periode">${[1,4,12,24].map(h=>
      `<button type="button" data-thermo-hours="${h}" aria-pressed="${h===thermostatHours}">${h} uur</button>`).join('')}</div>
    <p data-thermo-history-status role="status">Geschiedenis laden…</p>
    <div class="history-chart thermostat-history-chart"></div><ol class="thermostat-history-list"></ol>
    <h3>Houtkachelstand</h3><ol class="thermostat-history-list thermostat-mode-history-list"></ol>
    <small>Gebaseerd op maximaal 200 bevestigde schakelingen. Voor de eerste bekende stand blijft de grafiek leeg.</small>`;
  if(!thermostatHistoryDialog.open) thermostatHistoryDialog.showModal();
  try {
    const [data,modes]=await Promise.all([
      request('/api/thermostat/history?id='+encodeURIComponent(id)),
      request('/api/thermostat/modes?id='+encodeURIComponent(id))]);
    if(requestId!==thermostatHistoryRequest) return;
    const status=thermostatHistoryDialog.querySelector('[data-thermo-history-status]');
    if(!data.timeReady) { status.textContent='Gatewaytijd is nog niet beschikbaar; er kunnen nog geen tijdstippen worden getoond.'; return; }
    thermostatHistoryData={now:Number(data.now)||Math.floor(Date.now()/1000),events:(data.events||[])
      .filter(e=>Number.isInteger(e.timestamp) && e.timestamp>0 && typeof e.on==='boolean').sort((a,b)=>a.timestamp-b.timestamp),
      modeEvents:(modes.events||[]).filter(e=>Number.isInteger(e.timestamp) && e.timestamp>0 && typeof e.active==='boolean').sort((a,b)=>a.timestamp-b.timestamp)};
    drawThermostatHistory();
  } catch(error) {
    if(requestId===thermostatHistoryRequest)
      thermostatHistoryDialog.querySelector('[data-thermo-history-status]').textContent='Geschiedenis laden mislukt: '+error.message;
  }
}
thermostatHistoryDialog.addEventListener('click',event=>{
  if(event.target===thermostatHistoryDialog) closeThermostatHistory();
  const button=event.target.closest('[data-thermo-hours]');
  if(!button) return;
  thermostatHours=Number(button.dataset.thermoHours);
  writePreference('hermeshThermostatHours',thermostatHours);
  for(const item of thermostatHistoryDialog.querySelectorAll('[data-thermo-hours]'))
    item.setAttribute('aria-pressed',String(item===button));
  drawThermostatHistory();
});
function applyThermostats(data) {
  if(!data || !Array.isArray(data.items)) return;
  thermostatData=data; renderDashboard(lastNodes); renderThermostatList();
}
async function loadThermostats() {
  try { applyThermostats(await request('/api/thermostats')); } catch(_) {}
}
function renderThermostatList() {
  const list=$('thermostat-list'); if(!list) return;
  $('new-thermostat').disabled=!thermostatData?.storageOk || (thermostatData?.items.length||0)>=4;
  if(!thermostatData) { setHTML(list,'<p>Thermostaatgegevens niet beschikbaar.</p>'); return; }
  setHTML(list,thermostatData.items.map(t=>`<article class="automation-card"><div class="automation-card-head"><strong>${esc(t.name)}</strong>
    <span class="auto-state">${esc(thermostatState(t))}</span></div><p>${t.mode?'Koelen':'Verwarmen'} · ${formatTemperature(t.target10/10)}${t.woodSensor?` · Houtkachel: ${t.woodActive?'actief':t.woodSelection===1?'automatisch':t.woodSelection===2?'aan':'uit'}`:''}</p>
    <small>Sensor · ${esc(sensorTitle(autoNode(t.sensor)))} · Uitgang · ${esc(autoOutputLabel(t.outputNode,t.output))}</small>
    <div class="automation-actions"><button type="button" data-thermo-toggle="${t.id}">${t.enabled?'Uitschakelen':'Inschakelen'}</button>
    <button type="button" data-thermo-edit="${t.id}" ${t.enabled?'disabled':''}>Bewerken</button>
    <button type="button" data-thermo-delete="${t.id}" ${t.enabled?'disabled':''}>Verwijderen</button></div></article>`).join('') ||
    '<p>Nog geen thermostaten ingesteld.</p>');
}
async function thermostatEditor(t) {
  const load=++thermostatEditorLoad;
  let nodes, automation, thermostats;
  try {
    [nodes,automation,thermostats]=await Promise.all([
      request('/api/nodes'),request('/api/automation'),request('/api/thermostats')]);
    if(!Array.isArray(nodes) || !Array.isArray(automation.rules) || !Array.isArray(automation.groups) ||
       !Array.isArray(thermostats.items)) throw new Error('Ongeldige gatewaygegevens');
  } catch(e) { notice('Thermostaatgegevens ophalen mislukt · '+e.message,true); return; }
  if(load!==thermostatEditorLoad || location.hash!=='#automation') return;
  if(t) {
    t=thermostats.items.find(x=>x.id===t.id);
    if(!t || t.enabled) { notice('Schakel de thermostaat eerst uit.',true); return; }
  }
  const el=$('thermostat-editor'), sensors=nodes.filter(n=>n.paired&&!n.revoked&&n.i2cEnabled&&
    ((n.i2cAddresses||[]).includes(0x38)||n.temperatureC!=null));
  const selected=t?t.outputNode+':'+t.output:'';
  const reserved=new Set(thermostats.items.filter(x=>x.id!==t?.id).map(x=>x.outputNode+':'+x.output));
  for(const rule of automation.rules.filter(r=>r.enabled)) {
    if(!rule.groupTarget) reserved.add(rule.target+':'+rule.output);
    else for(const m of automation.groups.find(g=>g.id===rule.target)?.members||[])
      if(m.slot>=4) reserved.add(m.node+':'+(m.slot-4));
  }
  const outputs=[];
  for(const n of nodes.filter(n=>n.paired&&!n.revoked)) for(const slot of outputSlots) {
    const i=slot-4, id=n.nodeId+':'+i;
    if(!bit(n.ioEnabledMask,slot) || bit(n.momentaryMask||0,i) || (reserved.has(id) && id!==selected)) continue;
    const off=n.online && bit(n.outputKnownMask,i) && !bit(n.outputStateMask,i) && !bit(n.outputPendingMask,i);
    const unavailable=!!t && id!==selected && !off;
    const label=(n.name||'Node '+n.nodeId)+' · Output '+(outputSlots.indexOf(slot)+1)+' · '+(n.names?.[slot]||pins[slot]);
    outputs.push({id,label:label+(unavailable?' · moet online en uit zijn':''),unavailable});
  }
  if(t && !outputs.some(o=>o.id===selected))
    outputs.push({id:selected,label:'Huidige uitgang · '+selected,unavailable:false});
  const outputOptions=outputs.map(o=>o.unavailable?'<option disabled value="'+esc(o.id)+'">'+esc(o.label)+'</option>':
    option(o.id,o.label,selected)).join('');
  thermostatEditing=true; el.hidden=false;
  el.innerHTML=`<form id="thermostat-form" data-id="${t?.id||0}" data-wood-selection="${t?.woodSelection??1}"><h3>${t?'Thermostaat bewerken':'Thermostaat toevoegen'}</h3>
    <label>Naam <input name="name" required maxlength="24" value="${esc(t?.name||'')}"></label>
    <label>Temperatuursensor <select name="sensor" required>${sensors.map(n=>option(n.nodeId,sensorChoiceLabel(n),t?.sensor)).join('')}</select></label>
    <label>Uitgang <select name="output" required>${outputOptions}</select></label>
    ${t?'<small>Bij verplaatsen moeten de oude en nieuwe uitgang online en bevestigd uit zijn.</small>':''}
    <label>Modus <select name="mode">${option(0,'Verwarmen',t?.mode??0)}${option(1,'Koelen',t?.mode??0)}</select></label>
    <label>Insteltemperatuur (°C) <input name="target" type="number" min="5" max="35" step="0.1" required value="${(t?.target10??210)/10}"></label>
    <label>Schakelmarge (± °C) <input name="band" type="number" min="0.1" max="5" step="0.1" required value="${(t?.band10??3)/10}"></label>
    <label>Minimale uit-tijd (seconden) <input name="minOff" type="number" min="0" max="900" step="1" required value="${t?.minOff??180}"></label>
    <label>Minimale aan-tijd (seconden) <input name="minOn" type="number" min="0" max="900" step="1" required value="${t?.minOn??0}"></label>
    <fieldset class="wood-settings"><legend>Houtkachelstand</legend>
      <label class="wood-enable"><input name="woodEnabled" type="checkbox" ${t?.woodSensor?'checked':''}> Gebruik een tweede sensor wanneer de houtkachel aan is</label>
      <div data-wood-settings ${t?.woodSensor?'':'hidden'}>
        <label>Tweede temperatuursensor <select name="woodSensor">${sensors.map(n=>option(n.nodeId,sensorChoiceLabel(n),t?.woodSensor)).join('')}</select></label>
        <label>Vaste CV-temperatuur (°C) <input name="woodTarget" type="number" min="5" max="35" step="0.1" value="${(t?.woodTarget10??170)/10}"></label>
        <div class="wood-thresholds"><label>Automatisch aan vanaf (°C) <input name="woodOn" type="number" min="5" max="35" step="0.1" value="${(t?.woodOn10??250)/10}"></label>
        <label>Terug onder (°C) <input name="woodOff" type="number" min="5" max="35" step="0.1" value="${(t?.woodOff10??230)/10}"></label></div>
        <small>Na twee opeenvolgende verse metingen. De temperatuur voor de gewone stand blijft bewaard.</small>
      </div>
    </fieldset>
    <small>0 schakelt de minimale aan-tijd uit. Bij uitschakelen van de thermostaat of ontbrekende metingen gaat de uitgang direct uit. Bij radio-uitval kan de gateway de uitgang niet uitschakelen.</small>
    <div class="automation-actions"><button type="submit" ${!sensors.length||!outputs.length?'disabled':''}>Opslaan</button>
    <button type="button" data-thermo-cancel>Annuleren</button></div><small class="thermostat-error" role="alert"></small></form>`;
  if(t) { el.querySelector('[name=sensor]').value=String(t.sensor); el.querySelector('[name=output]').value=selected; }
  el.querySelector('[name=woodEnabled]').disabled=Number(el.querySelector('[name=mode]').value)!==0;
  el.scrollIntoView({block:'nearest',behavior:'smooth'});
}
function closeThermostatEditor() {
  thermostatEditing=false; $('thermostat-editor').hidden=true; $('thermostat-editor').innerHTML='';
}
document.addEventListener('change',e=>{
  const form=e.target.closest('#thermostat-form');
  if(!form || !['woodEnabled','mode'].includes(e.target.name)) return;
  const enabled=form.elements.woodEnabled, heating=Number(form.elements.mode.value)===0;
  enabled.disabled=!heating;
  if(!heating) enabled.checked=false;
  form.querySelector('[data-wood-settings]').hidden=!enabled.checked;
});
async function thermostatAction(id,route,values) {
  if(thermostatBusy.has(id)) return;
  thermostatBusy.add(id); renderDashboard(lastNodes); renderThermostatList();
  try {
    await request(route,{id,...values}); await loadThermostats();
    $('thermostat-message').textContent='Thermostaat bijgewerkt.';
  } catch(e) { notice('Thermostaat: '+e.message,true); $('thermostat-message').textContent=e.message; }
  finally { thermostatBusy.delete(id); renderDashboard(lastNodes); renderThermostatList(); }
}
function thermostatTarget(id,c) {
  const v=Math.round(c*10); if(v<50||v>350||!Number.isFinite(v)) { notice('Kies een temperatuur tussen 5 en 35 °C.',true); return; }
  return thermostatAction(id,'/api/thermostat/target',{target10:v});
}
function cancelThermostatStep(id) {
  if(!thermostatStepTimers.has(id)) return;
  clearTimeout(thermostatStepTimers.get(id)); thermostatStepTimers.delete(id);
}
function stepThermostat(id,t,direction) {
  if(thermostatBusy.has(id)||t.woodActive) return;
  const current=thermostatPreviews.get(id)??displayTemperature(t.target10/10);
  const next=dialClamp(direction>0?(Math.floor(current*2+0.001)+1)/2:(Math.ceil(current*2-0.001)-1)/2);
  thermostatPreviews.set(id,next);
  const dial=document.querySelector(`.thermostat-dial[data-id="${id}"]`);
  if(dial) updateThermostatDial(dial,t,lastNodes,next);
  cancelThermostatStep(id);
  thermostatStepTimers.set(id,setTimeout(()=>{
    thermostatStepTimers.delete(id); commitDial(id,next);
  },thermostatStepDelay));
}
document.addEventListener('click',async e=>{
  const b=e.target.closest('button'); if(!b) return;
  if(b.id==='new-thermostat') return thermostatEditor(null);
  if(b.hasAttribute('data-thermo-history-close')) return closeThermostatHistory();
  if(b.dataset.thermoHistory) return openThermostatHistory(Number(b.dataset.thermoHistory));
  if(b.hasAttribute('data-thermo-cancel')) return closeThermostatEditor();
  const id=Number(b.dataset.id||b.dataset.thermoToggle||b.dataset.thermoEdit||b.dataset.thermoDelete);
  const t=thermostatData?.items.find(x=>x.id===id); if(!t) return;
  if(b.dataset.thermoWood!==undefined) {
    cancelThermostatStep(id); thermostatPreviews.delete(id);
    return thermostatAction(id,'/api/thermostat/wood',{selection:Number(b.dataset.thermoWood)});
  }
  if(b.dataset.thermoStep) {
    return stepThermostat(id,t,Number(b.dataset.thermoStep));
  }
  if(b.dataset.thermoToggle) {
    if(thermostatStepTimers.has(id)) {
      const value=thermostatPreviews.get(id); cancelThermostatStep(id); await commitDial(id,value);
    }
    return thermostatAction(id,'/api/thermostat/enable',{enabled:t.enabled?0:1});
  }
  if(b.dataset.thermoEdit) return thermostatEditor(t);
  if(b.dataset.thermoDelete && confirm('Thermostaat verwijderen en de uitgang vrijgeven?')) {
    await thermostatAction(id,'/api/thermostat/delete',{});
    if(!thermostatData?.items.some(x=>x.id===id)) {
      dashboardLayout=dashboardLayout.filter(c=>c.id!=='thermostat-'+id);
      if(dashboardReady) storeDashboard();
    }
  }
});
function pointerDialPosition(dial,e) {
  const r=dial.getBoundingClientRect(), x=e.clientX-r.left-r.width/2, y=e.clientY-r.top-r.height/2;
  return {angle:Math.atan2(x,-y)*180/Math.PI, radius:Math.hypot(x,y)/(r.width/2)};
}
async function commitDial(id,value) {
  const t=thermostatData?.items.find(x=>x.id===id);
  if(!t || thermostatBusy.has(id)||t.woodActive) return;
  value=dialClamp(value);
  thermostatPreviews.set(id,value);
  try {
    if(Math.round(celsiusTemperature(value)*10)!==t.target10) await thermostatTarget(id,celsiusTemperature(value));
  } finally {
    thermostatPreviews.delete(id); renderDashboard(lastNodes);
  }
}
document.addEventListener('pointerdown',e=>{
  const dial=e.target.closest('.thermostat-dial');
  if(!dial || e.button!==0) return;
  const id=Number(dial.dataset.id), t=thermostatData?.items.find(x=>x.id===id);
  if(!t || thermostatBusy.has(id) || thermostatDrags.has(id)||t.woodActive) return;
  const p=pointerDialPosition(dial,e);
  if(p.radius<0.2) { dial.focus(); return; }
  const initial=thermostatPreviews.get(id)??displayTemperature(t.target10/10);
  const hadPendingStep=thermostatStepTimers.has(id);
  cancelThermostatStep(id);
  e.preventDefault(); dial.focus();
  thermostatDrags.set(id,{pointer:e.pointerId,dial,start:p.angle,last:p.angle,delta:0,moved:false,hadPendingStep,
    radius:p.radius,value:initial});
  dial.setPointerCapture(e.pointerId);
});
document.addEventListener('pointermove',e=>{
  const dial=e.target.closest('.thermostat-dial'); if(!dial) return;
  const id=Number(dial.dataset.id), drag=thermostatDrags.get(id);
  if(!drag || drag.pointer!==e.pointerId) return;
  const t=thermostatData?.items.find(x=>x.id===id); if(!t) return;
  const p=pointerDialPosition(dial,e);
  if(p.radius<0.15) return;
  let delta=p.angle-drag.last;
  if(delta>180) delta-=360;
  if(delta< -180) delta+=360;
  drag.last=p.angle; drag.delta+=delta;
  if(Math.abs(drag.delta)>3) drag.moved=true;
  if(!drag.moved) return;
  const value=dialClamp(drag.value+drag.delta/270*(dialMax()-dialMin()));
  thermostatPreviews.set(id,value); updateThermostatDial(dial,t,lastNodes,value);
});
function finishDial(e,cancel=false) {
  const entry=[...thermostatDrags].find(([,d])=>d.pointer===e.pointerId);
  if(!entry) return;
  const [id,drag]=entry, t=thermostatData?.items.find(x=>x.id===id);
  thermostatDrags.delete(id);
  let value=thermostatPreviews.get(id);
  if(!cancel && !drag.moved && drag.radius>=0.75 && Math.abs(drag.start)<=135)
    value=dialClamp(dialMin()+(drag.start+135)/270*(dialMax()-dialMin()));
  if(value===undefined && drag.hadPendingStep) value=drag.value;
  thermostatPreviews.delete(id);
  if((!cancel || drag.hadPendingStep) && value!==undefined) { commitDial(id,value); return; }
  thermostatPreviews.delete(id);
  if(t) updateThermostatDial(drag.dial,t,lastNodes,displayTemperature(t.target10/10));
}
document.addEventListener('pointerup',e=>finishDial(e));
document.addEventListener('pointercancel',e=>finishDial(e,true));
document.addEventListener('lostpointercapture',e=>finishDial(e,true));
document.addEventListener('keydown',e=>{
  const dial=e.target.closest('.thermostat-dial'); if(!dial) return;
  const id=Number(dial.dataset.id), t=thermostatData?.items.find(x=>x.id===id);
  if(!t || thermostatBusy.has(id)||t.woodActive) return;
  const current=thermostatPreviews.get(id)??displayTemperature(t.target10/10);
  const higher=(Math.floor(current*2+0.001)+1)/2, lower=(Math.ceil(current*2-0.001)-1)/2;
  const values={ArrowUp:higher,ArrowRight:higher,ArrowDown:lower,ArrowLeft:lower,
    Home:dialMin(),End:dialMax(),PageUp:current+2,PageDown:current-2};
  if(!(e.key in values)) return;
  e.preventDefault(); cancelThermostatStep(id); commitDial(id,values[e.key]);
});
const signalGame=$('signal-game'), signalCells=[];
let signalScore=0,signalTarget=-1,signalEnd=0,signalTimer=0,gearTaps=0,lastGearTap=0;
for(let i=0;i<9;i++) {
  const cell=document.createElement('button');cell.type='button';cell.setAttribute('aria-label','Signaal '+(i+1));
  cell.addEventListener('click',()=>{
    if(Date.now()>=signalEnd || i!==signalTarget) return;
    signalScore++;$('signal-game-score').textContent=signalScore;
    signalTarget=(signalTarget+1+Math.floor(Math.random()*8))%9;
    signalCells.forEach((c,n)=>c.classList.toggle('active',n===signalTarget));
  });
  $('signal-game-grid').append(cell);signalCells.push(cell);
}
function stopSignalGame() {
  clearInterval(signalTimer);signalTimer=0;signalTarget=-1;
  signalCells.forEach(cell=>cell.classList.remove('active'));
  if(signalScore>Number(localStorage.getItem('hermeshSignalBest')||0)) localStorage.setItem('hermeshSignalBest',String(signalScore));
  $('signal-game-best').textContent=localStorage.getItem('hermeshSignalBest')||'0';
}
function startSignalGame() {
  stopSignalGame();signalScore=0;signalEnd=Date.now()+20000;
  $('signal-game-score').textContent='0';$('signal-game-time').textContent='20';
  signalTarget=Math.floor(Math.random()*9);signalCells[signalTarget].classList.add('active');
  signalTimer=setInterval(()=>{
    const remaining=Math.max(0,Math.ceil((signalEnd-Date.now())/1000));
    $('signal-game-time').textContent=remaining;
    if(remaining===0) stopSignalGame();
  },200);
}
let numberGameTimer=0,numberGameStart=0,numberGameNext=1,numberGameActive=false;
function numberGameSeconds(milliseconds) {return (milliseconds/1000).toFixed(1).replace('.',',');}
function showNumberGameBest() {
  const best=Number(localStorage.getItem('hermeshNumberBestMs')||0);
  $('number-game-best').textContent=best?`${numberGameSeconds(best)}s`:'—';
}
function stopNumberGame() {clearInterval(numberGameTimer);numberGameTimer=0;numberGameActive=false;}
function startNumberGame() {
  stopNumberGame();numberGameStart=Date.now();numberGameNext=1;numberGameActive=true;
  $('number-game-time').textContent='0,0';$('number-game-next').textContent='1';
  $('number-game-result').textContent='';showNumberGameBest();
  const numbers=Array.from({length:16},(_,i)=>i+1);
  for(let i=numbers.length-1;i>0;i--) {
    const j=Math.floor(Math.random()*(i+1));[numbers[i],numbers[j]]=[numbers[j],numbers[i]];
  }
  const grid=$('number-game-grid');grid.replaceChildren();
  for(const number of numbers) {
    const cell=document.createElement('button');cell.type='button';cell.textContent=String(number);
    cell.setAttribute('aria-label',`Cijfer ${number}`);
    cell.addEventListener('click',()=>{
      if(!numberGameActive || number!==numberGameNext) return;
      cell.disabled=true;cell.classList.add('found');numberGameNext++;
      if(numberGameNext>16) {
        const elapsed=Date.now()-numberGameStart;
        $('number-game-time').textContent=numberGameSeconds(elapsed);
        stopNumberGame();$('number-game-next').textContent='Klaar';
        const best=Number(localStorage.getItem('hermeshNumberBestMs')||0);
        if(!best || elapsed<best) {localStorage.setItem('hermeshNumberBestMs',String(elapsed));showNumberGameBest();$('number-game-result').textContent='Nieuw record!';}
        else $('number-game-result').textContent='Goed gedaan!';
      } else $('number-game-next').textContent=String(numberGameNext);
    });
    grid.append(cell);
  }
  numberGameTimer=setInterval(()=>{
    const elapsed=Date.now()-numberGameStart;
    $('number-game-time').textContent=numberGameSeconds(Math.min(60000,elapsed));
    if(elapsed>=60000) {stopNumberGame();$('number-game-result').textContent='Tijd voorbij. Probeer opnieuw.';}
  },100);
}
const raceTrack=$('race-game-track'),racePlayer=$('race-game-player');
let raceRunning=false,raceFrame=0,raceLast=0,raceSpawn=0,raceDistance=0,raceLane=1,raceCars=[];
function raceBest() {return Number(readPreference('hermeshRaceBestV1'))||0;}
function stopRaceGame() {
  raceRunning=false;cancelAnimationFrame(raceFrame);raceFrame=0;
  raceTrack.classList.remove('running');
}
function finishRaceGame() {
  stopRaceGame();
  const distance=Math.floor(raceDistance),best=raceBest();
  if(distance>best) {
    writePreference('hermeshRaceBestV1',distance);
    $('race-game-best').textContent=String(distance);
    $('race-game-result').textContent=`Botsing na ${distance} meter · nieuw record!`;
  } else $('race-game-result').textContent=`Botsing na ${distance} meter. Tik op Opnieuw rijden.`;
}
function raceStep(now) {
  if(!raceRunning) return;
  const dt=raceLast?Math.min((now-raceLast)/1000,.05):0;
  raceLast=now;
  if(!document.hidden) {
    const speed=150+Math.min(150,raceDistance*.22);
    raceDistance+=dt*speed/10;
    $('race-game-distance').textContent=String(Math.floor(raceDistance));
    raceSpawn-=dt;
    if(raceSpawn<=0) {
      const lane=Math.floor(Math.random()*3),car=document.createElement('div');
      car.className='race-game-car';car.style.left=`${(lane+.5)*100/3}%`;
      car.style.top='-56px';car.setAttribute('aria-hidden','true');raceTrack.append(car);
      raceCars.push({lane,y:-56,element:car});
      raceSpawn=Math.max(.5,1.05-raceDistance/600);
    }
    const playerTop=raceTrack.clientHeight-66;
    for(let i=raceCars.length-1;i>=0;i--) {
      const car=raceCars[i];car.y+=dt*speed;car.element.style.top=`${car.y}px`;
      if(car.lane===raceLane && car.y+48>playerTop && car.y<playerTop+48) {
        finishRaceGame();return;
      }
      if(car.y>raceTrack.clientHeight) {car.element.remove();raceCars.splice(i,1);}
    }
  }
  raceFrame=requestAnimationFrame(raceStep);
}
function startRaceGame() {
  stopRaceGame();raceCars.forEach(car=>car.element.remove());raceCars=[];
  raceLane=1;raceDistance=0;raceSpawn=.5;raceLast=0;
  racePlayer.style.left='50%';
  $('race-game-distance').textContent='0';$('race-game-best').textContent=String(raceBest());
  $('race-game-result').textContent='Tik links of rechts, veeg over de baan of gebruik de pijltjestoetsen.';
  raceRunning=true;raceTrack.classList.add('running');raceFrame=requestAnimationFrame(raceStep);
}
function steerRace(direction) {
  if(!raceRunning) return;
  raceLane=Math.max(0,Math.min(2,raceLane+direction));
  racePlayer.style.left=`${(raceLane+.5)*100/3}%`;
}
let racePointerX=null;
raceTrack.addEventListener('pointerdown',event=>{racePointerX=event.clientX;});
raceTrack.addEventListener('pointerup',event=>{
  if(racePointerX===null) return;
  const dx=event.clientX-racePointerX;
  const direction=Math.abs(dx)>25?Math.sign(dx):event.clientX<raceTrack.getBoundingClientRect().left+raceTrack.clientWidth/2?-1:1;
  racePointerX=null;steerRace(direction);event.preventDefault();
});
raceTrack.addEventListener('pointercancel',()=>{racePointerX=null;});
document.addEventListener('keydown',event=>{
  if(!signalGame.open || $('race-game-mode').hidden || !['ArrowLeft','ArrowRight'].includes(event.key)) return;
  event.preventDefault();steerRace(event.key==='ArrowLeft'?-1:1);
});
function chooseHiddenGame(game) {
  const number=game==='number',race=game==='race';
  stopSignalGame();stopNumberGame();stopRaceGame();
  $('signal-game-mode').hidden=number||race;$('number-game-mode').hidden=!number;$('race-game-mode').hidden=!race;
  $('signal-game-choice').setAttribute('aria-pressed',String(!number&&!race));
  $('number-game-choice').setAttribute('aria-pressed',String(number));
  $('race-game-choice').setAttribute('aria-pressed',String(race));
  if(race) startRaceGame();else if(number) startNumberGame();else startSignalGame();
}
document.querySelector('.settings-link').addEventListener('click',event=>{
  const now=Date.now();gearTaps=now-lastGearTap<1400?gearTaps+1:1;lastGearTap=now;
  if(gearTaps===10) {event.preventDefault();gearTaps=0;signalGame.showModal();document.documentElement.classList.add('signal-game-open');chooseHiddenGame('signal');}
});
$('signal-game-start').addEventListener('click',startSignalGame);
$('number-game-start').addEventListener('click',startNumberGame);
$('race-game-start').addEventListener('click',startRaceGame);
$('race-game-left').addEventListener('click',()=>steerRace(-1));
$('race-game-right').addEventListener('click',()=>steerRace(1));
$('signal-game-choice').addEventListener('click',()=>chooseHiddenGame('signal'));
$('number-game-choice').addEventListener('click',()=>chooseHiddenGame('number'));
$('race-game-choice').addEventListener('click',()=>chooseHiddenGame('race'));
$('signal-game-close').addEventListener('click',()=>signalGame.close());
signalGame.addEventListener('close',()=>{document.documentElement.classList.remove('signal-game-open');stopSignalGame();stopNumberGame();stopRaceGame();});
document.addEventListener('submit',async e=>{
  if(e.target.id!=='thermostat-form') return;
  e.preventDefault(); const f=e.target, data=new FormData(f), id=Number(f.dataset.id);
  const output=String(data.get('output')||'');
  const [outputNode,index]=output.split(':');
  const submit=f.querySelector('[type=submit]'); submit.disabled=true;
  try {
    const woodEnabled=!!data.get('woodEnabled');
    if(woodEnabled && data.get('woodSensor')===data.get('sensor')) throw new Error('Kies voor de houtkachelstand een andere node met temperatuursensor.');
    if(woodEnabled && Number(data.get('woodOff'))>=Number(data.get('woodOn'))) throw new Error('De terugschakeltemperatuur moet lager zijn dan de inschakeltemperatuur.');
    await request('/api/thermostat',{id,name:data.get('name'),sensor:data.get('sensor'),outputNode,output:index,
      mode:data.get('mode'),target10:Math.round(Number(data.get('target'))*10),band10:Math.round(Number(data.get('band'))*10),minOff:data.get('minOff'),minOn:data.get('minOn'),
      woodSensor:woodEnabled?data.get('woodSensor'):0,woodTarget10:Math.round(Number(data.get('woodTarget'))*10),
      woodOn10:Math.round(Number(data.get('woodOn'))*10),woodOff10:Math.round(Number(data.get('woodOff'))*10),
      woodSelection:woodEnabled?Number(f.dataset.woodSelection):0});
    closeThermostatEditor(); await loadThermostats(); $('thermostat-message').textContent='Opgeslagen. Schakel de thermostaat in wanneer je klaar bent.';
  } catch(err) { f.querySelector('.thermostat-error').textContent=err.message; }
  finally { submit.disabled=false; }
});
