'use strict';
const $=id=>document.getElementById(id);
const price=t=>(t/100).toFixed(2),pct=p=>(100*p).toFixed(2)+'%';
let engine,side=0,levels=[],fills=[],selection='',seed=42;
function openTab(){
 const id=['book','lab','perf'].includes(location.hash.slice(1))?location.hash.slice(1):'book';
 document.querySelectorAll('nav button').forEach(b=>{
   b.classList.toggle('active',b.dataset.tab===id);
   $(b.dataset.tab).hidden=b.dataset.tab!==id;
 });
 window.scrollTo(0,0);
}
document.querySelectorAll('nav button').forEach(b=>b.onclick=()=>{location.hash=b.dataset.tab});
window.onhashchange=openTab;
openTab();
function pick(s){
 side=s;
 $('buy').className=s?'':'buy'; $('sell').className=s?'sell':'';
 $('submit').className=s?'primary sell':'primary';
 $('submit').textContent='Place '+(s?'sell':'buy')+' order';
 const opposite=levels.find(l=>l.s!==side);
 if(opposite)$('price').value=price(opposite.p);
}
$('buy').onclick=()=>pick(0);$('sell').onclick=()=>pick(1);
$('kind').onchange=()=>{
 const market=$('kind').selectedIndex===1;
 $('price').disabled=$('tif').disabled=market;
 $('tif').selectedIndex=market?1:0;
};
$('ticket').onsubmit=e=>{
 e.preventDefault();
 act($('kind').selectedIndex?2:1,side,Math.round(100*Number($('price').value)),Number($('qty').value),$('tif').selectedIndex);
};
$('reset').onclick=()=>{
 if(!engine)return;
 $('ticket').reset();$('kind').onchange();act(0);pick(0);
};
function act(op,s=0,p=0,q=0,t=0,id=0){
 const r=JSON.parse(engine.UTF8ToString(engine._command(op,s,p,q,t,id)));
 if(r.error){$('receipt').textContent=r.error;return}
 if(!op){selection='1:10001';fills=[]}
 const byPrice=new Map();
 for(const [i,d,x,v] of r.orders){
   const key=d+':'+x;
   if(!byPrice.has(key))byPrice.set(key,{key,s:d,p:x,total:0,orders:[]});
   const l=byPrice.get(key);l.total+=v;l.orders.push({id:i,q:v});
 }
 levels=[...byPrice.values()];
 const trades=r.trades.map(([maker,taker,x,v])=>({maker,taker,x,v,s}));
 fills=trades.reverse().concat(fills);
 if(r.resting)selection=s+':'+p;
 if(!byPrice.has(selection))selection=levels.find(l=>l.s!==s)?.key||levels[0]?.key||'';
 $('receipt').textContent=!op?'Try the default buy. It fills 40 units across three orders at $100.01.':op===3?'Cancelled #'+id+'. Queue updated.':
  (op===4?'Amended #':'Order #')+r.id+' · '+r.filled+' filled · '+r.resting+' resting · '+r.expired+' expired'+
  (r.filled?'\nAverage $'+price(trades.reduce((v,a)=>v+a.x*a.v,0)/r.filled)+' · '+trades.length+' fill(s)':'')+
  (r.expired&&t===2?'\nInsufficient eligible volume. Book unchanged.':'');
 render();
}
function render(){
 const bids=levels.filter(l=>!l.s),asks=levels.filter(l=>l.s);
 const b=bids[0]?.p,a=asks[0]?.p;
 $('bid').textContent=b?price(b):'—';$('ask').textContent=a?price(a):'—';
 $('spread').textContent=a&&b?price(a-b):'—';$('last').textContent=fills.length?price(fills[0].x):'—';
 $('mid').textContent=a&&b?'Midpoint  $'+((a+b)/200).toFixed(3):'No two-sided quote';
 const top=Math.max(1,...levels.map(l=>l.total));
 for(const [name,ls] of [['asks',asks],['bids',bids]]){
  $(name).innerHTML=ls.map(l=>'<button class="level" data-key="'+l.key+'" style="--shade:'+(l.s?'#ff827e22':'#52e1b222')+';--size:'+100*l.total/top+'%"><span class="'+(l.s?'red':'green')+'">'+price(l.p)+'</span><span>'+l.total+'</span><span>'+l.orders.length+'</span></button>').join('')||'<div class="empty">No '+name+'</div>';
 }
 $('level').innerHTML=levels.map(l=>'<option value="'+l.key+'">'+(l.s?'Ask':'Bid')+' · $'+price(l.p)+' ('+l.orders.length+')</option>').join('');
 $('level').value=selection;
 document.querySelectorAll('[data-key]').forEach(btn=>btn.onclick=()=>{
   $('level').value=btn.dataset.key;queue();$('price').value=price(+selection.split(':')[1]);
   $('fifo').parentElement.scrollIntoView({block:'nearest'});
 });
 queue();depth(bids,asks);
 $('fills').textContent=fills.length+' fills';
 $('tape').innerHTML=fills.slice(0,100).map(l=>'<tr><td>#'+l.maker+'</td><td>#'+l.taker+'</td><td class="'+(l.s?'red':'green')+'">'+price(l.x)+'</td><td>'+l.v+'</td></tr>').join('')||'<tr><td colspan="4" class="empty">Submit a crossing order to see fills.</td></tr>';
}
$('level').onchange=queue;
function queue(){
 selection=$('level').value;
 document.querySelectorAll('[data-key]').forEach(el=>el.classList.toggle('selected',el.dataset.key===selection));
 const l=levels.find(l=>l.key===selection);
 $('fifo').innerHTML='';
 if(!l){$('fifo').textContent='No open orders. Place a resting limit order.';return}
 l.orders.forEach((o,i)=>{
  const f=document.createElement('form');
  f.innerHTML='<strong>#'+o.id+'</strong> &nbsp; <small>'+(i?'Position '+(i+1):'First in line')+'</small><div class="twocol"><label>Price ($)<input name="px" required type="number" min=".01" step=".01" max="99999.99" value="'+price(l.p)+'"></label><label>Size<input name="sz" required type="number" min="1" max="1000000" value="'+o.q+'"></label></div><div class="twocol"><button>Amend</button><button type="button" class="red">Cancel</button></div>';
  f.onsubmit=e=>{e.preventDefault();act(4,l.s,Math.round(+f.elements.px.value*100),+f.elements.sz.value,0,o.id)};
  f.querySelector('.red').onclick=()=>act(3,l.s,0,0,0,o.id);
  $('fifo').append(f);
 });
}
function depth(bids,asks){
 const sum=ls=>ls.reduce((n,l)=>n+l.total,0);
 $('volume').textContent=sum(levels)+' units';
 if(!levels.length){$('chart').textContent='Book empty';return}
 const lo=Math.min(...levels.map(l=>l.p)),hi=Math.max(...levels.map(l=>l.p));
 const x=p=>hi===lo?215:18+394*(p-lo)/(hi-lo),max=Math.max(sum(bids),sum(asks));
 let svg='<svg viewBox="0 0 430 185" preserveAspectRatio="none" role="img" aria-label="Cumulative units available by price">';
 for(let y=15;y<=155;y+=35)svg+='<path d="M0 '+y+'H430" stroke="#273440" stroke-dasharray="3 4"/>';
 for(const ls of [bids,asks]){
  if(!ls.length)continue;
  const color=ls===asks?'#ff827e':'#52e1b2',end=ls===asks?430:0;
  let path='M'+x(ls[0].p)+' 155',n=0,tips='';
  for(const l of ls){
   n+=l.total;const y=155-136*n/max;
   path+=' H'+x(l.p)+' V'+y;
   tips+='<circle cx="'+x(l.p)+'" cy="'+y+'" r="4" fill="'+color+'"><title>$'+price(l.p)+' · '+n+' cumulative units</title></circle>';
  }
  svg+='<path d="'+path+' H'+end+' V155 Z" fill="'+color+'" opacity=".16"/><path d="'+path+' H'+end+'" fill="none" stroke="'+color+'" stroke-width="2"/>'+tips;
 }
 const ticks=lo===hi?[lo]:hi-lo<3?[lo,hi]:[lo,Math.round((lo+hi)/2),hi];
 $('chart').innerHTML=svg+ticks.map(p=>'<text x="'+Math.max(25,Math.min(405,x(p)))+'" y="178" fill="#a7b6c5" font-family="monospace" font-size="12" text-anchor="middle">'+price(p)+'</text>').join('')+'</svg>';
}
function bars(rows,max,key1,key2){
 return '<div class="key"><span>■ '+key1+'</span><span class="green">■ '+key2+'</span></div>'+rows.map(([label,a,b,txt])=>'<div class="pair"><em>'+label+'</em><div><i style="width:'+100*a/max+'%"></i><i style="width:'+100*b/max+'%"></i></div><b>'+txt+'</b></div>').join('');
}
const sliders=[...document.querySelectorAll('input[type=range]')];
let pending;
function adjust(){
 for(const s of sliders)s.previousElementSibling.value=s.value;
 clearTimeout(pending);
 if(engine)pending=setTimeout(study,160);
}
$('regime').onchange=()=>{
 const busy=$('regime').selectedIndex;
 $('hit').value=busy?12:3;$('join').value=busy?4:2;adjust();
};
sliders.forEach(el=>el.oninput=adjust);
$('params').onsubmit=e=>{e.preventDefault();clearTimeout(pending);seed++;study()};
function study(){
 const r=JSON.parse(engine.UTF8ToString(engine._study(+$('ahead').value,$('regime').selectedIndex,1000*$('time').value,+$('hit').value,+$('join').value,seed)));
 if(r.error){$('prob').textContent=r.error;$('convergence').textContent='';return}
 const mc=r.counts.map(v=>v/10000),gap=Math.abs(r.exact[0]-mc[0]);
 $('prob').innerHTML='<div class="big">'+pct(r.exact[0])+'</div>Model fill probability · '+(gap*100).toFixed(3)+' percentage point gap'+
 bars(['Fill','Ask gone','Timeout'].map((k,i)=>[k,r.exact[i],mc[i],pct(r.exact[i])+' / '+pct(mc[i])]),1,'Markov model','Simulation')+
 '<small>10,000 paths · seed '+seed+'</small>';
 const ref=r.caps.at(-1)[1],first=r.caps.find(v=>Math.abs(v[1]-ref)*10000<=.1);
 $('convergence').innerHTML='<p>Smallest tested cap within 0.1 basis points of the reference for these inputs: <strong>'+first[0]+'</strong></p><table><thead><tr><th>Cap</th><th>Fill</th><th>Gap (bp)</th></tr></thead><tbody>'+
 r.caps.map(([c,f])=>'<tr><td>'+c+'</td><td>'+pct(f)+'</td><td class="'+(Math.abs(ref-f)<.00001?'green':'')+'">'+(c===64?'Reference':(Math.abs(ref-f)*10000).toFixed(5))+'</td></tr>').join('')+'</tbody></table>';
}
async function csv(name){
 const res=await fetch(name+'.csv');if(!res.ok)throw Error(name);
 const [keys,...lines]=(await res.text()).trim().split(/\r?\n/).map(s=>s.split(','));
 return lines.map(row=>Object.fromEntries(keys.map((k,i)=>[k,row[i]])));
}
function median(a){a.sort((x,y)=>x-y);return (a[a.length/2]+a[a.length/2-1])/2}
function chart(id,rows,k1,k2,summary,unit){
 const max=Math.max(...rows.flatMap(r=>r.slice(1)));
 $(id).innerHTML='<div class="big">'+summary+'</div>'+unit+
 bars(rows.map(([s,a,b])=>[s,a,b,a.toFixed(2)+' / '+b.toFixed(2)]),max,k1,k2);
}
Promise.all(['amend_windows','amend','mixed'].map(csv)).then(([win,linux,mixed])=>{
 const update=()=>{
  const data=$('platform').selectedIndex?linux:win;
  chart('amends',data.map(r=>[r.seed,+r.cancel_submit_ns,+r.amend_ns]),'Cancel + submit','In-place',median(data.map(r=>+r.ratio)).toFixed(2)+'×','Median paired speedup · ns/op by seed');
  const key=$('metric').value,high=key==='commands_per_second';
  const rows=mixed.filter(r=>r.allocator==='default').map(r=>{
   const pool=mixed.find(v=>v.seed===r.seed&&v.allocator==='pool'),d=high?1e6:1;
   return [r.seed,r[key]/d,pool[key]/d];
  });
  chart('allocator',rows,'Default','Pool',median(rows.map(r=>r[2])).toFixed(2)+(high?' M/s':' ns'),'Pool median · '+(high?'higher':'lower')+' is better');
 };
 $('platform').onchange=$('metric').onchange=update;update();
}).catch(()=>{$('allocator').textContent=$('amends').textContent='CSV unavailable. Open Raw data above.'});
adjust();
(async()=>{
 try{
  engine=await Strata();
  $('reset').click();study();$('submit').disabled=$('run').disabled=false;
  $('status').textContent='● C++ / WebAssembly · Local simulation';$('status').className='green';
 }catch(err){
  console.error(err);$('status').textContent=$('receipt').textContent='Engine unavailable. Reload this page to retry.';
 }
})();
