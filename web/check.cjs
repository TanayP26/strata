const assert=require('node:assert/strict');
require('../_site/engine.js')().then(m=>{
 const cmd=(...args)=>JSON.parse(m.UTF8ToString(m._command(...args)));
 assert.equal(cmd(0).orders.length,36);
 assert.equal(cmd(1,0,10001,999,2).expired,999);
 assert.equal(cmd(4,1,10001,50,0,4).orders.filter(x=>x[2]===10001)[2][0],4);
 assert.equal(cmd(2,0,0,1).trades[0][0],5);
 assert(!cmd(3,0,0,0,0,4).orders.some(x=>x[0]===4));
 assert.equal(cmd(1,1,9999,999,1).expired>0,true);
 const r=JSON.parse(m.UTF8ToString(m._study(4,0,1000,3,2,42)));
 assert(Math.abs(r.exact[0]-.483158201414)<1e-9);
 assert.equal(r.counts.reduce((a,b)=>a+b),10000);
}).catch(e=>{console.error(e);process.exitCode=1});
