// Exercise the real WASM build with an isolated browser and no upstream requests.
const {chromium}=require('playwright-core');
const assert=require('node:assert/strict');
const {randomUUID}=require('node:crypto');

async function run(browser){
    const page=await browser.newPage({viewport:{width:1080,height:940}});
    const secret=randomUUID(),token=randomUUID(),calls=[],errors=[];
    const canvas=page.locator('canvas');
    const waitFor=async fn=>{
        for(let i=0;i<120&&!fn();i++)await page.waitForTimeout(100);
        if(!fn())console.error(calls.map(x=>new URL(x).hostname),errors);
        assert.ok(fn(),'Expected request did not arrive');
    };
    const screen=async name=>page.waitForFunction(value=>document.querySelector('#state').textContent===value,name,{timeout:8500});
    const tap=async(x,y,name)=>{
        const b=await canvas.boundingBox();
        await page.mouse.click(b.x+(x+.5)*b.width/240,b.y+(y+.5)*b.height/320);
        if(name)await screen(name);
    };
    page.on('pageerror',()=>errors.push('Page error'));
    page.on('console',m=>{if(m.text().includes(secret)||m.text().includes(token))errors.push('Credential logged');});
    let mode=0,active=0,peak=0;
    const starts=new Map();
    const count=part=>calls.filter(v=>v.includes(part)).length;
    let purges=0;
    await page.route('**/purge',r=>{purges++;return r.fulfill({status:204});});
    await page.route('**/local-airports',r=>r.fulfill({json:[]}));
    const respond=async r=>{
        const req=r.request(),url=new URL(req.url()).searchParams.get('url');
        const host=new URL(url).hostname;
        if(!starts.has(host))starts.set(host,Date.now());
        if(url.includes(secret)||url.includes(token))errors.push('Credential leaked into URL');
        calls.push(url);
        const body=JSON.parse(req.postData()||'{}');
        const now=Math.floor(Date.now()/1000);
        const reject=(status=429)=>r.fulfill({status,headers:status===429?{'Retry-After':'600'}:{},body:''});
        if(url.includes('opendata.adsb.fi'))return reject();
        if(url.includes('auth.opensky')){
            if(req.method()!=='POST'||!body.form.includes(secret))errors.push('Missing OAuth form');
            return r.fulfill({json:{access_token:token,expires_in:1800}});
        }
        if(url.includes('/states/all')){
            if(!mode)return reject(503);
            if(body.key!=='Bearer '+token)errors.push('Missing bearer');
            return r.fulfill({json:{time:now,states:[['abcdef','TEST112 ','XX',now,now,-73.7781,40.6413,2900,false,120,54]]}});
        }
        if(url.includes('api.adsb.lol'))return r.fulfill({json:{now,ac:[{hex:'abcdef',flight:'TEST101',lat:40.6413,lon:-73.7781}]}});
        if(url.includes('maps.geoapify.com')||url.includes('stadiamaps.com')||url.includes('thunderforest.com')){
            if(req.method()!=='POST'||body.key!==secret)errors.push('Map key missing');
            return reject();
        }
        if(body.key||body.form)errors.push('Credential leaked to unrelated service');
        if(url.includes('/routes/TEST101'))return r.fulfill({json:{callsign:'TEST101',
            origin:{icao:'EGLL',latitude:51,longitude:0},destination:{icao:'EHAM',latitude:52,longitude:5}}});
        if(url.includes('/callsign/TEST101'))return r.fulfill({json:{response:{flightroute:{
            callsign:'TEST101',origin:{icao_code:'KJFK',latitude:40.64,longitude:-73.78},
            destination:{icao_code:'KBOS',latitude:42.36,longitude:-71.01}}}}});
        if(url.includes('/v0/aircraft/'))return r.fulfill({json:{response:{aircraft:{mode_s:'ABCDEF',registration:'EXAMPLE',type:'A320'}}}});
        if(url.includes('/metar?'))return r.fulfill({json:[{icaoId:'KJFK',obsTime:now,fltCat:'VFR'}]});
        if(url.includes('open-meteo'))return r.fulfill({json:{current:{time:'2026-01-01T11:00',relative_humidity_2m:67}}});
        await r.fulfill({json:[]});
    };
    await page.route('**/feed?*',async r=>{
        ++active;peak=Math.max(peak,active);
        try{
            if(!mode)await page.waitForTimeout(70);
            await respond(r);
        }finally{--active;}
    });
    await page.goto('http://127.0.0.1:8765/');
    await screen('Radar');
    await waitFor(()=>count('api.adsb.lol')&&count('open-meteo'));
    assert.equal(peak,1);
    const first=starts.get('opendata.adsb.fi');
    assert.ok(starts.get('tile.openstreetmap.org')-first>=250);
    assert.ok(starts.get('aviationweather.gov')-first>=750);
    const order=calls.filter(v=>/adsb\.fi|states\/all|api\.adsb\.lol/.test(v));
    assert.equal(order.length,3);assert.ok(order[0].includes('adsb.fi')&&order[1].includes('opensky'));
    await page.waitForTimeout(200);
    await tap(120,242,'Aircraft');await waitFor(()=>count('/v0/aircraft/'));
    await page.waitForTimeout(150);await tap(120,237,'Route');
    await waitFor(()=>count('/states/all')>=2);
    await screen('Route');
    await tap(187,21,'Aircraft');await tap(187,21,'Radar');
    assert.equal(count('/callsign/TEST101'),1);
    const enter=async x=>{
        await tap(x,193,'Provider credential');
        await page.keyboard.type(secret);
        await page.keyboard.press('Enter');await screen('Provider status');
    };
    const back=async name=>tap(196,20,name);
    await tap(204,297,'Settings');await tap(90,245,'Data Providers');
    await tap(89,65,'Configure service');await tap(135,292,'Provider status');
    await tap(130,296);await enter(55);await enter(175);
    await back('Configure service');await back('Data Providers');
    await tap(171,295);await tap(90,125,'Configure service');
    await tap(122,291,'Provider status');
    for(let i=0;i<3;i++){await enter(95);await tap(119,293);}
    await back('Configure service');await back('Data Providers');
    await tap(46,292);await tap(46,292);
    await waitFor(()=>purges===1);
    await back('Settings');
    mode=1;
    await page.waitForTimeout(4200);
    await tap(23,290,'Radar');
    await waitFor(()=>count('thunderforest')&&count('auth.opensky')>=1);
    assert.equal(count('opendata.adsb.fi'),1);
    assert.equal(count('auth.opensky'),1);
    await page.waitForTimeout(400);await tap(120,240,'Aircraft');
    await waitFor(()=>count('/routes/TEST112'));
    await back('Radar');
    await page.reload();await screen('Radar');
    await waitFor(()=>count('auth.opensky')>=2&&count('geoapify')>=2);
    console.log("Peak simultaneous startup requests",peak,"map delay",starts.get("tile.openstreetmap.org")-first,"weather delay",starts.get("aviationweather.gov")-first);
    assert.deepEqual(errors,[]);
    console.log('WASM provider failover, 429, route rejection, key isolation, OAuth and saved settings passed');
}
(async()=>{
    const browser=await chromium.launch({channel:'chrome',headless:true});
    try{await run(browser);}finally{await browser.close();}
})().catch(err=>{console.error(err.message,err.stack.split('\n').slice(-3));process.exitCode=1;});
