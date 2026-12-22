// Optional end-to-end check against a running "make simulator" instance.
// Use a fresh, isolated browser context with synthetic feed responses.
const assert=require('node:assert/strict');
const {chromium}=require('playwright-core');

async function run(browser){
    const page=await browser.newPage({viewport:{width:1080,height:940}});
    const errors=[];
    const tiles=await page.evaluate(()=>['#cccccc','rgba(45,180,255,0.65)'].map(color=>{
        const tile=document.createElement('canvas');
        tile.width=tile.height=256;
        const ctx=tile.getContext('2d');
        ctx.fillStyle=color;ctx.fillRect(0,0,256,256);
        return tile.toDataURL().split(',')[1];
    }));
    let lookups=0,stationQueries=0,inspected=false;
    page.on('pageerror',err=>errors.push(err.message));
    await page.route('**/local-airports',route=>route.fulfill({json:[]}));
    await page.route('**/feed?*',async route=>{
        const url=new URL(route.request().url()).searchParams.get('url');
        let data=[];
        const now=Math.floor(Date.now()/1000);
        if(url.includes('tile.openstreetmap.org')||url.includes('tilecache.rainviewer.com'))
            return route.fulfill({body:Buffer.from(tiles[url.includes('rainviewer')?1:0],'base64'),contentType:'image/png'});
        if(url.includes('api.rainviewer.com'))data={radar:{past:[{time:now,path:'/v2/radar/sample'}]}};
        if(url.includes('TEST101')||url.includes('/aircraft/'))lookups++;
        if(url.includes('/stationinfo?')){
            stationQueries++;
            data=[{icaoId:'KEWR',iataId:'EWR',lat:40.69,lon:-74.1745,siteType:['METAR','TAF']},
                  {icaoId:'TEST',lat:40.74,lon:-73.44,siteType:['METAR']}];
        }
        if(url.includes('/metar?ids=KEWR'))inspected=true;
        if(url.includes('/airport?'))data=[{icaoId:'KJFK',runways:[
            {id:'04L/22R',alignment:31},{id:'13R/31L',alignment:121}]}];
        if(url.includes('/taf?'))data=[{icaoId:'KJFK',issueTime:'2026-01-01T10:00',validTimeTo:now+3600,
            rawTAF:'TAF KJFK 011000Z 0112/0218 25015KT P6SM SCT030 TEMPO 0115/0118 3SM RA BKN015'}];
        if(url.includes('nominatim.')){
            data=[{type:'aerodrome',name:'Example airport',lat:'52.31',lon:'4.7683',
                   namedetails:{icao:'EHAM',iata:'AMS'}}];
        }
        if(url.startsWith('https://opendata.adsb.fi/'))data={now:Date.now()/1000,ac:[
            {flight:'TEST101',hex:'abcdef',lat:40.6413,lon:-73.7781,t:'A320',track:55,gs:190,alt_baro:8000}
        ]};
        if(url.endsWith('/TEST101.json'))data={callsign:'TEST101',_airports:[
            {name:'Kennedy',location:'New York',icao:'KJFK',iata:'JFK',lat:40.64,lon:-73.78},
            {name:'Logan',location:'Boston',icao:'KBOS',iata:'BOS',lat:42.36,lon:-71.01}
        ]};
        if(url.includes('/metar?'))data=[{icaoId:'KJFK',obsTime:now,fltCat:'MVFR',wdir:250,wspd:12,
            temp:14,dewp:11,altim:1014,visib:4,cover:'BKN',clouds:[{cover:'BKN',base:2200}],
            rawOb:'KJFK 011200Z 25012KT 4SM BKN022 14/11 A2994'}];
        await route.fulfill({status:200,body:JSON.stringify(data),contentType:'application/json'});
    });
    await page.goto('http://127.0.0.1:8765/');
    const canvas=page.locator('canvas');
    const status=page.locator('#state');
    async function expect(name){
        try{
            await page.waitForFunction(value=>document.querySelector('#state').textContent===value,name,{timeout:8000});
        }catch{
            throw new Error('Expected '+name+', got '+await status.textContent()+' / '+errors.join(' '));
        }
    }
    async function touch(x,y,screen){
        const box=await canvas.boundingBox();
        await page.mouse.click(box.x+(x+.5)*box.width/240,box.y+(y+.5)*box.height/320);
        await expect(screen);
    }
    await expect('Radar');
    await page.waitForFunction(()=>{
        const pixels=document.querySelector('canvas').getContext('2d').getImageData(115,127,11,11).data;
        return pixels.some((channel,i)=>i%4===1&&channel>=230&&pixels[i-1]<120);
    },null,{timeout:5000});
    const radarEcho=async visible=>page.waitForFunction(value=>{
        const p=document.querySelector('canvas').getContext('2d').getImageData(21,143,1,1).data;
        return value?p[2]>120:p[2]>=32&&p[2]<80;
    },visible,{timeout:8000});
    await radarEcho(true);
    // The marker is part of the firmware framebuffer, not a browser overlay.
    await page.waitForFunction(()=>{
        const pixels=document.querySelector('canvas').getContext('2d').getImageData(39,111,18,18).data;
        return pixels.some((channel,i)=>i%4===0&&channel>145&&channel<170&&pixels[i+1]<130&&pixels[i+2]>235);
    },null,{timeout:8500});
    const position=await page.locator('#position').textContent();
    const airport=page.waitForRequest(req=>decodeURIComponent(req.url()).includes('airport?ids=KEWR'),{timeout:8000});
    await Promise.all([airport,touch(48,120,'Weather')]);
    assert.ok(inspected);
    assert.match(await page.locator('#position').textContent(),/^KEWR /);
    await page.keyboard.press('Escape');
    await expect('Radar');
    assert.equal(await page.locator('#position').textContent(),position);
    assert.equal(stationQueries,1);
    await touch(120,132,'Radar');
    await page.waitForTimeout(200);
    assert.equal(await status.textContent(),'Radar');
    assert.equal(lookups,0);
    await touch(46,241,'Aircraft');
    // Let the mock lookup return before pressing the airport row.
    await page.waitForFunction(()=>{
        const pixels=document.querySelector('canvas').getContext('2d').getImageData(115,233,10,2).data;
        return pixels.some((channel,i)=>i%4===1&&channel>=230&&pixels[i-1]<120);
    },null,{timeout:5000});
    await touch(105,230,'Route');
    await page.keyboard.press('Escape');
    await expect('Aircraft');
    await touch(190,18,'Radar');
    await touch(117,244,'Aircraft');
    await touch(195,16,'Radar');
    await touch(192,24,'Radar');await radarEcho(false);
    await touch(192,24,'Radar');await radarEcho(true);
    await touch(120,290,'Weather');
    await touch(49,106,'Weather');
    await page.waitForFunction(()=>{
        const p=document.querySelector('canvas').getContext('2d').getImageData(76,130,3,3).data;
        return p[2]>220&&p[1]>170&&p[0]<130;
    },null,{timeout:5000});
    await touch(185,65,'Weather');
    await touch(185,241,'Weather');
    await touch(45,291,'Radar');
    await touch(200,290,'Settings');
    await touch(172,21,'Updates');
    await touch(93,291,'Update settings');
    await touch(194,70,'Update settings');
    await touch(120,126,'Edit update setting');
    await touch(32,22,'Update settings');
    await touch(203,20,'Updates');
    await touch(182,20,'Settings');
    await touch(99,60,'Locations');
    await touch(120,289,'Map center');
    await touch(51,123,'Find city');
    await page.keyboard.type('Amsterdam');
    await page.keyboard.press('Escape');
    await expect('Map center');
    await touch(175,125,'Find airport');
    await touch(18,92,'Find airport');
    await touch(22,169,'Find airport');
    await touch(22,205,'Find airport');
    await touch(175,292,'Results');
    await touch(101,86,'Map center');
    await touch(109,186,'Coordinates');
    await page.keyboard.type('52.31');
    await page.keyboard.press('Tab');
    await page.keyboard.type('4.77');
    await page.keyboard.press('Enter');
    await expect('Map center');
    await touch(115,224,'Weather station');
    await page.keyboard.type('eham');
    await page.keyboard.press('Enter');
    await expect('Map center');
    await touch(174,292,'Choose slot');
    await touch(183,76,'Replace preset');
    await touch(58,282,'Choose slot');
    await touch(192,17,'Map center');
    await touch(199,21,'Locations');
    await touch(198,24,'Settings');
    await touch(115,292,'Weather');
    await touch(42,22,'Locations');
    await touch(190,22,'Weather');
    await page.keyboard.press('m');
    await expect('Radar');
    await page.locator('[data-size="1"]').click();
    await touch(30,18,'Locations');
    await touch(120,290,'Map center');
    await touch(42,282,'Radar');
    assert.equal(await page.evaluate(()=>localStorage.getItem('gigi.board.simota')),null);
    assert.deepEqual(errors,[]);
    console.log('Browser firmware passed touch, keyboard, search, preview, OTA isolation and return paths');
}
(async()=>{
    const browser=await chromium.launch({channel:'chrome',headless:true});
    try{await run(browser);}finally{await browser.close();}
})().catch(err=>{console.error(err.message);process.exitCode=1;});
