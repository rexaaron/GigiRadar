const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const page=fs.readFileSync('src/ota_page.h','utf8');
const els=Object.fromEntries([...page.matchAll(/\bid="([^"]+)"/g)].map(m=>[m[1],{value:'',checked:false,reset(){}}]));
const buttons=[els.check,els.install,els.upload];
let saved={source:'manual',address:'',minutes:0,automatic:false},path;
const env={
 document:{getElementById:id=>els[id],querySelectorAll:s=>buttons},setTimeout,clearTimeout,confirm:()=>true,
 fetch:async (url,options)=>{
   path=url;
   assert.equal(options.headers['X-Gigi-Code'],'12345678');
   if(url==='/settings')saved=JSON.parse(options.body);
   return {ok:true,json:async()=>({...saved,status:'Ready',build:3,slot:'app1',busy:false})};
 }
};
vm.createContext(env);
vm.runInContext(page.split('<script>')[1].split('</script>')[0],env);
const tick=()=>new Promise(r=>setImmediate(r));
(async()=>{
 els.code.value='12345678';
 els.pair.onsubmit({preventDefault(){}});
 await tick();
 assert(els.pair.hidden&&els.remote.hidden&&!els.controls.hidden);
 els.source.value='github';els.source.onchange();els.address.value='pilot/flight';els.minutes.value='10';els.config.oninput();
 assert(!els.auto.disabled&&els.commands.hidden);els.auto.checked=true;
 els.config.onsubmit({preventDefault(){}});await tick();
 assert.deepEqual(saved,{source:'github',address:'pilot/flight',minutes:10,automatic:true});
 assert(!els.commands.hidden);
 els.check.onclick();await tick();assert.equal(path,'/check');
 els.install.onclick();await tick();assert.equal(path,'/install');
 els.minutes.value='0';els.config.oninput();assert(els.auto.disabled&&!els.auto.checked);
 console.log('Offline web controls passed pairing, source, save, schedule, check and install events')
})().catch(err=>{console.error(err);process.exit(1)});
