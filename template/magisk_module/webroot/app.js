(function(){
'use strict';
const $=id=>document.getElementById(id);
const state={manager:'',targets:[],apps:[],logs:[],live:false,page:0,pageSize:100,timer:null};
const esc=s=>String(s==null?'':s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
function detect(){if(window.ksu&&typeof window.ksu.exec==='function')return'KernelSU';if(window.apatch&&typeof window.apatch.exec==='function')return'APatch';return''}
async function shell(command){
 const manager=detect();if(!manager)throw new Error('API de shell não encontrada. Abra esta página pela WebUI do KernelSU/APatch.');
 const api=manager==='KernelSU'?window.ksu:window.apatch;
 const result=await api.exec(command);
 if(typeof result==='string')return result;
 if(result&&typeof result.stdout==='string')return result.stdout+(result.stderr?'\n'+result.stderr:'');
 if(result&&typeof result.output==='string')return result.output;
 return JSON.stringify(result||{});
}
function quoteArg(s){return "'"+String(s).replace(/'/g,"'\\''")+"'"}
function cli(args){return shell('/system/bin/sh /data/adb/modules/zygisk_il2cppdumper/bin/il2cppdumper '+args)}
function normalizeLog(o,line){
 const priority=String(o.level||o.priority||'INFO').toUpperCase();
 const levels={V:'DEBUG',VERBOSE:'DEBUG',D:'DEBUG',DEBUG:'DEBUG',I:'INFO',INFO:'INFO',W:'WARN',WARN:'WARN',E:'ERROR',ERROR:'ERROR',F:'ERROR',FATAL:'ERROR',ASSERT:'ERROR'};
 return{raw:line,timestamp:o.timestamp||o.time||'',level:levels[priority]||priority,source:o.source||'module',package:o.package||o.packageName||'',pid:o.pid==null?'':o.pid,tid:o.tid==null?'':o.tid,component:o.component||o.tag||o.logger||'Zygisk-Il2CppDumper',message:o.message==null?(o.msg==null?line:o.msg):o.message};
}
function parseLines(raw){return raw.split(/\r?\n/).filter(Boolean).map(line=>{try{return normalizeLog(JSON.parse(line),line)}catch(e){return normalizeLog({},line)}})}
async function runDiagnostics(){
 const host=$('diagnosticResults');
 host.innerHTML='<div class="muted">Executando verificações…</div>';
 try{
  const raw=await cli('diagnose');
  const rows=raw.split(/\r?\n/).filter(Boolean).slice(1).map(line=>line.split('\t'));
  host.innerHTML=rows.map(r=>{
   const status=r[1]||'INFO',cls=status==='OK'?'ok':status==='FAIL'?'fail':status==='WARN'?'warn':'info';
   return '<div class="diagrow"><span class="diagstatus '+cls+'">'+esc(status)+'</span><b>'+esc(r[0])+'</b><span>'+esc(r.slice(2).join(' '))+'</span></div>';
  }).join('')||'<div class="empty">Nenhum resultado retornado.</div>';
 }catch(e){host.innerHTML='<div class="notice">'+esc(e.message)+'</div>'}
}
function renderLogStats(raw){
 const rows=raw.split(/\r?\n/).filter(Boolean).map(line=>line.split('\t'));
 const total=rows.find(x=>x[0]==='total');
 const groups={level:[],source:[],package:[]};
 rows.forEach(x=>{if(groups[x[0]])groups[x[0]].push({name:x[1],count:Number(x[2]||0)})});
 const section=(title,items)=>'<div class="statgroup"><h3>'+title+'</h3>'+(items.length?items.sort((a,b)=>b.count-a.count).map(x=>'<div class="statrow"><span>'+esc(x.name)+'</span><b>'+x.count+'</b></div>').join(''):'<div class="muted">Sem dados</div>')+'</div>';
 $('logStats').innerHTML='<div class="stats-total"><strong>'+esc(total?total[1]:'0')+'</strong><span>registros em todo o histórico</span></div>'+section('Por nível',groups.level)+section('Por origem',groups.source)+section('Por aplicativo',groups.package);
}
async function refreshLogStats(){try{renderLogStats(await cli('logs stats'))}catch(e){$('logStats').innerHTML='<div class="notice">Não foi possível calcular estatísticas: '+esc(e.message)+'</div>'}}
function showLogs(){
 const rows=state.logs;
 const start=state.page*state.pageSize,part=rows.slice(start,start+state.pageSize);
 $('logInfo').textContent=rows.length+' registro(s) nesta página · página '+(state.page+1);$('prevLogs').disabled=state.page===0;$('nextLogs').disabled=rows.length<state.pageSize;
 $('logList').innerHTML=part.length?part.map(l=>'<div class="log"><span class="time">'+esc(l.timestamp)+'</span><span class="level '+esc(l.level.toUpperCase())+'">'+esc(l.level)+'</span><span><span class="meta">'+esc(l.component)+' · PID '+esc(l.pid)+' TID '+esc(l.tid)+'</span><br>'+esc(l.message)+'</span></div>').join(''):'<div class="empty">Nenhum registro corresponde aos filtros.</div>';
}
async function refreshLogs(reset){try{if(reset)state.page=0;const level=$('logLevel').value,query=$('logSearch').value,packageName=$('logPackage').value.trim(),pid=$('logPid').value.trim(),source=$('logSource').value,period=$('logPeriod').value;let args='logs --limit '+state.pageSize+' --offset '+(state.page*state.pageSize)+' --period '+quoteArg(period==='0'?'all':period+'d');if(level)args+=' --level '+quoteArg(level);if(query)args+=' --search '+quoteArg(query);if(packageName)args+=' --package '+quoteArg(packageName);if(pid)args+=' --pid '+quoteArg(pid);if(source)args+=' --source '+quoteArg(source);const raw=await cli(args);state.logs=parseLines(raw);showLogs();$('logCount').textContent=state.logs.length===state.pageSize?'100+':'≤100'}catch(e){$('logList').innerHTML='<div class="notice">'+esc(e.message)+'</div>'}}
async function refreshTargets(){try{const raw=await cli('target list');state.targets=raw.split(/\r?\n/).map(x=>x.trim()).filter(x=>x&&!x.startsWith('#'));$('targetCount').textContent=state.targets.length;$('overview').textContent=state.targets.length?state.targets.join(', '):'Nenhum aplicativo selecionado. O módulo não atuará em aplicativos até que um alvo seja adicionado.'}catch(e){$('overview').textContent=e.message}}
async function loadApps(){try{const raw=await cli('apps');state.apps=raw.split(/\r?\n/).map(x=>x.trim()).filter(x=>x.startsWith('package:')).map(x=>x.replace(/^package:/,''));renderApps()}catch(e){$('appsList').innerHTML='<div class="notice">'+esc(e.message)+'</div>'}}
function renderApps(){const q=$('appSearch').value.toLowerCase();const items=state.apps.filter(x=>x.toLowerCase().includes(q));$('appsList').innerHTML=items.length?items.map(pkg=>{const enabled=state.targets.includes(pkg);return'<div class="rowitem"><span class="pkg">'+esc(pkg)+'</span><span><span class="pill '+(enabled?'':'off')+'">'+(enabled?'Ativo':'Inativo')+'</span> <button class="ghost" data-pkg="'+esc(pkg)+'" data-action="'+(enabled?'remove':'add')+'">'+(enabled?'Desativar':'Ativar')+'</button></span></div>'}).join(''):'<div class="empty">Nenhum aplicativo encontrado.</div>'}
async function mutate(pkg,action){try{await cli('target '+action+' '+pkg);await refreshTargets();renderApps()}catch(e){alert(e.message)}}
document.querySelectorAll('.tab').forEach(b=>b.addEventListener('click',()=>{document.querySelectorAll('.tab').forEach(x=>x.classList.toggle('active',x===b));['dashboard','apps','logs','diagnostics'].forEach(id=>$(id).classList.toggle('hidden',id!==b.dataset.tab));if(b.dataset.tab==='logs'){refreshLogs();refreshLogStats()}if(b.dataset.tab==='diagnostics')runDiagnostics()}));
$('refreshAll').onclick=async()=>{await refreshTargets();await refreshLogs();await refreshLogStats()};
$('runDiagnostics').onclick=runDiagnostics;
$('exportDiagnosticReport').onclick=async()=>{const b=$('exportDiagnosticReport');b.disabled=true;try{const raw=await cli('report');download('il2cppdumper-diagnostic-report.txt','text/plain;charset=utf-8',raw)}catch(e){alert('Falha ao exportar relatório: '+e.message)}finally{b.disabled=false}};
$('loadApps').onclick=loadApps;$('appSearch').oninput=renderApps;
$('appsList').addEventListener('click',e=>{const b=e.target.closest('button[data-pkg]');if(b)mutate(b.dataset.pkg,b.dataset.action)});
$('addPackage').onclick=async()=>{const pkg=$('newPackage').value.trim();if(!/^[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)+$/.test(pkg)){alert('Package name inválido.');return}await mutate(pkg,'add');$('newPackage').value=''};
$('refreshLogs').onclick=()=>{refreshLogs(false);refreshLogStats()};$('prevLogs').onclick=()=>{if(state.page>0){state.page--;refreshLogs(false)}};$('nextLogs').onclick=()=>{state.page++;refreshLogs(false)};['logSearch','logPackage','logPid','logSource','logLevel','logPeriod'].forEach(id=>$(id).addEventListener('input',()=>refreshLogs(true)));
$('clearLogs').onclick=async()=>{if(confirm('Apagar o histórico persistente de logs?')){try{await cli('logs clear');await refreshLogs();await refreshLogStats()}catch(e){alert(e.message)}}};
function download(name,type,data){const a=document.createElement('a'),url=URL.createObjectURL(new Blob([data],{type}));a.href=url;a.download=name;a.click();URL.revokeObjectURL(url)}
$('exportTxt').onclick=async()=>{try{const raw=await cli('logs export');download('il2cppdumper-logs.jsonl','application/x-ndjson',raw)}catch(e){alert(e.message)}};
$('exportJson').onclick=async()=>{try{const raw=await cli('logs export');const records=parseLines(raw).map(x=>({timestamp:x.timestamp,level:x.level,source:x.source,package:x.package||null,pid:x.pid,tid:x.tid,component:x.component,message:x.message}));download('il2cppdumper-logs.json','application/json',JSON.stringify(records,null,2))}catch(e){alert(e.message)}};
$('liveToggle').onclick=()=>{state.live=!state.live;$('liveToggle').textContent='Acompanhamento: '+(state.live?'ligado':'desligado');if(state.timer)clearInterval(state.timer);if(state.live)state.timer=setInterval(refreshLogs,3000)};
state.manager=detect();$('manager').textContent=state.manager||'Não detectado';$('connection').innerHTML=state.manager?'<b>Conectado · '+esc(state.manager)+'</b>':'API do gerenciador não detectada';
refreshTargets();refreshLogs(true);refreshLogStats();
})();